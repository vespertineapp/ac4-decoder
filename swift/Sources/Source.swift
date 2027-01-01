internal import CAC4
public import Foundation

extension Decoder {
    /// A stable, seekable byte source for a single serialized worker.
    public final class Source {
        public enum Container: Sendable { case sync, mp4 }
        public let size: UInt64
        public let container: Container
        internal var kind: VAC4Input { container == .mp4 ? VAC4_MP4 : VAC4_STREAM }
        private let readAt: (UInt64, UnsafeMutableRawBufferPointer) -> Int
        private let cancelled: () -> Bool
        private var cache: [UInt8]
        private var start: UInt64 = 0
        private var valid = 0

        /// Return the number of bytes copied. Short reads are retried until
        /// complete. Zero or a negative result fails the operation. A nonzero
        /// readAhead coalesces small requests, up to one MiB of private storage.
        public init(size: UInt64, container: Container, readAhead: Int = 0,
                    cancelled: @escaping () -> Bool = { false },
                    readAt: @escaping (UInt64, UnsafeMutableRawBufferPointer) -> Int) throws {
            guard size > 0, (0...1_048_576).contains(readAhead) else { throw DecoderError(VAC4_INVALID) }
            self.size = size
            self.container = container
            self.readAt = readAt
            self.cancelled = cancelled
            cache = [UInt8](repeating: 0, count: readAhead)
        }

        public convenience init(file: URL, container: Container, readAhead: Int = 65_536) throws {
            guard file.isFileURL else { throw DecoderError(VAC4_INVALID) }
            let fileHandle = try FileHandle(forReadingFrom: file)
            try self.init(size: fileHandle.seekToEnd(), container: container, readAhead: readAhead) { offset, buffer in
                do {
                    try fileHandle.seek(toOffset: offset)
                    guard let data = try fileHandle.read(upToCount: buffer.count) else { return 0 }
                    return data.copyBytes(to: buffer)
                } catch { return -1 }
            }
        }

        private func fill(_ offset: UInt64, _ buffer: UnsafeMutableRawBufferPointer) -> Bool {
            var done = 0
            while done < buffer.count {
                if cancelled() { return false }
                let remaining = UnsafeMutableRawBufferPointer(rebasing: buffer[done...])
                let n = readAt(offset + UInt64(done), remaining)
                guard n > 0, n <= remaining.count else { return false }
                done += n
            }
            return true
        }

        private func read(_ offset: UInt64, _ output: UnsafeMutableRawBufferPointer) -> Int {
            guard !cancelled(), offset <= size, UInt64(output.count) <= size - offset else { return 0 }
            if output.count >= cache.count { return fill(offset, output) ? output.count : 0 }
            if offset < start || offset - start > UInt64(valid) || output.count > valid - Int(offset - start) {
                valid = 0
                let n = Int(min(UInt64(cache.count), size - offset))
                guard cache.withUnsafeMutableBytes({ bytes in
                    fill(offset, UnsafeMutableRawBufferPointer(rebasing: bytes[..<n]))
                }) else { return 0 }
                start = offset
                valid = n
            }
            let delta = Int(offset - start)
            cache.withUnsafeBytes { bytes in
                output.copyMemory(from: UnsafeRawBufferPointer(rebasing: bytes[delta..<(delta + output.count)]))
            }
            return output.count
        }

        internal func withReader<Result>(_ work: (inout VAC4Reader) -> Result) -> Result {
            var reader = VAC4Reader()
            reader.size = size
            reader.context = Unmanaged.passUnretained(self).toOpaque()
            reader.read_at = { context, offset, destination, count in
                guard let context, let destination else { return 0 }
                let source = Unmanaged<Source>.fromOpaque(context).takeUnretainedValue()
                return source.read(offset, UnsafeMutableRawBufferPointer(start: destination, count: count))
            }
            return withExtendedLifetime(self) { work(&reader) }
        }
    }

    public struct Presentation: Sendable, Equatable {
        public let index: UInt32
        public let id: UInt32?
        public let version: UInt32
        public let language: String?
        public let enabled, multiPID, preVirtualized, alternative: Bool
        public let hasChannels, directObjects, ajoc, associatedAudio, highSampleFrequency: Bool
        public let languageFragment: Bool
        public let groups, objects: Int

        internal init(_ item: VAC4Track) {
            func has(_ flag: Int) -> Bool { (item.flags & UInt32(flag)) != 0 }
            index = item.index
            id = has(VAC4_HAS_ID) ? item.id : nil
            version = item.version
            let tag = withUnsafeBytes(of: item.language) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
            language = tag.isEmpty ? nil : tag
            enabled = has(VAC4_ENABLED)
            multiPID = has(VAC4_MULTIPID)
            preVirtualized = has(VAC4_PREVIRTUALIZED)
            alternative = has(VAC4_ALTERNATIVE)
            hasChannels = has(VAC4_CHANNELS)
            directObjects = has(VAC4_DIRECT)
            ajoc = has(VAC4_AJOC)
            associatedAudio = has(VAC4_ASSOCIATED)
            highSampleFrequency = has(VAC4_HSF)
            languageFragment = has(VAC4_LANGUAGE_FRAGMENT)
            groups = Int(item.groups)
            objects = Int(item.objects)
        }
    }

    /// First TOC only. No codebooks or decoding required.
    public static func presentations(in source: Source) throws -> [Presentation] {
        var items = [VAC4Track](repeating: VAC4Track(), count: 512)
        var count = 0
        let result = source.withReader { reader in
            items.withUnsafeMutableBufferPointer {
                vac4_catalogue(&reader, source.kind, $0.baseAddress, $0.count, &count)
            }
        }
        guard result == VAC4_OK else { throw DecoderError(result) }
        return items.prefix(count).map(Presentation.init)
    }
}
