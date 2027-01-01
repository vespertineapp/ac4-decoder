internal import CAC4
public import Foundation

public struct DecoderError: Error, CustomStringConvertible, Sendable {
    public let code: Int
    public let description: String

    internal init(_ status: VAC4Status) {
        code = Int(status.rawValue)
        description = String(cString: vac4_status_message(status))
    }
}

/// A single worker owns each decoder. Use CAC4 directly on a realtime thread.
public final class Decoder {
    public enum Layout: UInt32, Sendable {
        case native = 0, surround = 6, sevenOneFour = 12, nineOneSix = 16
    }

    public struct Options: OptionSet, Sendable {
        public let rawValue: UInt32
        public init(rawValue: UInt32) { self.rawValue = rawValue }
        public static let repairSync = Options(rawValue: UInt32(VAC4_REPAIR_SYNC))
        public static let stereoDescription = Options(rawValue: UInt32(VAC4_DSI_STEREO))
        public static let linearPower = Options(rawValue: UInt32(VAC4_LINEAR_POWER))
        public static let defaultPan = Options(rawValue: UInt32(VAC4_DEFAULT_PAN))
    }

    public struct ApproximateSeek: Sendable {
        public let approximate: Bool
        public let settlingFrames: UInt32
    }

    private let handle: OpaquePointer
    private let source: Source?
    public let speakers: [Speaker]
    public let frames: UInt64
    public let sampleRate: Int
    public let channels: Int
    /// Zero-based indices to route. Keep `channels` as the interleaved PCM stride.
    public let activeColumns: [Int]
    /// Bit i marks native column i for routing from the first frame.
    public let activeColumnMask: UInt32

    public convenience init(data: Data, tables: URL, presentation: UInt32 = 0,
                layout: Layout = .native, options: Options = [], maxPCMBytes: UInt64 = 0) throws {
        guard tables.isFileURL else { throw DecoderError(VAC4_INVALID) }
        var config = VAC4Options(presentation_index: presentation, render_channels: layout.rawValue,
                                 flags: options.rawValue, max_pcm_bytes: maxPCMBytes)
        var decoder: OpaquePointer?
        let status = data.withUnsafeBytes { raw in
            tables.withUnsafeFileSystemRepresentation { path in
                vac4_open(raw.bindMemory(to: UInt8.self).baseAddress, raw.count, path, &config, &decoder)
            }
        }
        guard status == VAC4_OK, let decoder else { throw DecoderError(status) }
        try self.init(handle: decoder, source: nil)
    }

    public enum Selection: Sendable { case index(UInt32), id(UInt32) }

    public convenience init(source: Source, tables: URL, selection: Selection = .index(0),
                            layout: Layout = .native, options: Options = [], playback: Playback = .init(),
                            maxPCMBytes: UInt64 = 0) throws {
        guard tables.isFileURL else { throw DecoderError(VAC4_INVALID) }
        let pick: UInt32, byID: Bool
        switch selection {
        case .index(let index): pick = index; byID = false
        case .id(let id): pick = id; byID = true
        }
        var config = VAC4Options(presentation_index: pick, render_channels: layout.rawValue,
                                 flags: options.rawValue, max_pcm_bytes: maxPCMBytes)
        var profile = playback.configuration(byID: byID)
        var decoder: OpaquePointer?
        let status = source.withReader { reader in
            tables.withUnsafeFileSystemRepresentation { path in
                vac4_open_playback(&reader, source.kind, path, &config, &profile, &decoder)
            }
        }
        guard status == VAC4_OK, let decoder else { throw DecoderError(status) }
        try self.init(handle: decoder, source: source)
    }

    private init(handle decoder: OpaquePointer, source: Source?) throws {
        self.source = source
        var info = VAC4Info()
        let result = vac4_describe(decoder, &info)
        guard result == VAC4_OK else {
            vac4_close(decoder)
            throw DecoderError(result)
        }
        handle = decoder
        frames = info.frames
        sampleRate = Int(info.sample_rate)
        channels = Int(info.channels)
        speakers = (0..<info.channels).map { Speaker(rawValue: vac4_speaker(decoder, $0).rawValue) ?? .unknown }
        activeColumnMask = vac4_active_columns(decoder)
        activeColumns = Self.activeIndices(mask: activeColumnMask, channels: channels)
    }

    deinit { withExtendedLifetime(source) { stageweft_close(handle) } }

    public var progress: Progress {
        var p = VAC4Progress()
        vac4_progress(handle, &p)
        return Progress(position: p.position, unitsDecoded: p.units_decoded, cacheHits: p.cache_hits,
                        pointsSaved: p.points_saved, approximate: p.approximate != 0)
    }

    /// Prime the next window without advancing. Returns false at EOF.
    @discardableResult public func prepare(frames: UInt32) throws -> Bool {
        let status = vac4_prepare(handle, frames)
        if status == VAC4_END { return false }
        guard status == VAC4_OK else { throw DecoderError(status) }
        return true
    }

    /// Returns nil on underrun, zero at EOF. Both cases clear the buffer.
    public func readReady(into buffer: UnsafeMutableBufferPointer<Float>) throws -> Int? {
        var got = 0
        let status = vac4_read_ready(handle, buffer.baseAddress, buffer.count, &got)
        if status == VAC4_NOT_READY { return nil }
        guard status == VAC4_OK || status == VAC4_END else { throw DecoderError(status) }
        return got
    }

    static func activeIndices(mask: UInt32, channels: Int) -> [Int] {
        (0..<channels).filter { mask & (1 << $0) != 0 }
    }

    /// Fills interleaved floats and returns the number of sample frames. Zero means EOF.
    public func read(into buffer: inout [Float]) throws -> Int {
        try buffer.withUnsafeMutableBufferPointer { try read(into: $0) }
    }

    /// Worker read into a caller-owned span. Reuses any prepared samples
    /// before refilling the cache, including across unequal block sizes.
    public func read(into buffer: UnsafeMutableBufferPointer<Float>) throws -> Int {
        var read = 0
        let result = vac4_decode_block(handle, buffer.baseAddress, buffer.count, &read)
        guard result == VAC4_OK || result == VAC4_END else { throw DecoderError(result) }
        return read
    }

    /// Select exact replay. The next read may need to reconstruct considerable history.
    public func seek(to frame: UInt64) throws {
        let status = stageweft_seek(handle, frame)
        guard status == VAC4_OK else { throw DecoderError(status) }
    }

    /// Primes an approximate traversal. Returns nil at EOF.
    public func seekFast(to frame: UInt64, preroll: UInt32? = nil) throws -> ApproximateSeek? {
        var result = VAC4SeekResult()
        let status = vac4_seek_fast(handle, frame, preroll ?? UInt32(VAC4_DEFAULT_PREROLL), &result)
        if status == VAC4_END { return nil }
        guard status == VAC4_OK else { throw DecoderError(status) }
        return ApproximateSeek(approximate: result.approximate != 0, settlingFrames: result.settling_frames)
    }
}
