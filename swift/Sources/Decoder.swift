internal import CAC4
public import Foundation

public struct DecoderError: Error, CustomStringConvertible, Sendable {
    public let code: Int
    public let description: String

    fileprivate init(_ status: VAC4Status) {
        code = Int(status.rawValue)
        description = String(cString: vac4_status_message(status))
    }
}

/// A single worker owns each decoder. Use CAC4 for offset callbacks or prepared transfers.
public final class Decoder {
    public enum Layout: UInt32, Sendable {
        case native = 0, surround = 6, sevenOneFour = 12, nineOneSix = 16
    }

    /// Position of one interleaved PCM column. The native and rendered orders differ,
    /// even when both outputs have the same number of channels.
    public enum Speaker: Hashable, Sendable {
        case unknown, left, right, center, lfe, lfe2
        case sideLeft, sideRight, backLeft, backRight, backCenter
        case topFrontLeft, topFrontRight, topSideLeft, topSideRight, topBackLeft, topBackRight
        case wideLeft, wideRight, screenLeft, screenRight, topCenter, topFrontCenter, topBackCenter
        case bottomFrontLeft, bottomFrontRight, bottomFrontCenter

        init(_ speaker: VAC4Speaker) {
            switch speaker {
            case VAC4_LEFT: self = .left
            case VAC4_RIGHT: self = .right
            case VAC4_CENTER: self = .center
            case VAC4_LFE: self = .lfe
            case VAC4_LFE2: self = .lfe2
            case VAC4_SIDE_LEFT: self = .sideLeft
            case VAC4_SIDE_RIGHT: self = .sideRight
            case VAC4_BACK_LEFT: self = .backLeft
            case VAC4_BACK_RIGHT: self = .backRight
            case VAC4_BACK_CENTER: self = .backCenter
            case VAC4_TOP_FRONT_LEFT: self = .topFrontLeft
            case VAC4_TOP_FRONT_RIGHT: self = .topFrontRight
            case VAC4_TOP_SIDE_LEFT: self = .topSideLeft
            case VAC4_TOP_SIDE_RIGHT: self = .topSideRight
            case VAC4_TOP_BACK_LEFT: self = .topBackLeft
            case VAC4_TOP_BACK_RIGHT: self = .topBackRight
            case VAC4_WIDE_LEFT: self = .wideLeft
            case VAC4_WIDE_RIGHT: self = .wideRight
            case VAC4_SCREEN_LEFT: self = .screenLeft
            case VAC4_SCREEN_RIGHT: self = .screenRight
            case VAC4_TOP_CENTER: self = .topCenter
            case VAC4_TOP_FRONT_CENTER: self = .topFrontCenter
            case VAC4_TOP_BACK_CENTER: self = .topBackCenter
            case VAC4_BOTTOM_FRONT_LEFT: self = .bottomFrontLeft
            case VAC4_BOTTOM_FRONT_RIGHT: self = .bottomFrontRight
            case VAC4_BOTTOM_FRONT_CENTER: self = .bottomFrontCenter
            default: self = .unknown
            }
        }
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
    public let frames: UInt64
    public let sampleRate: Int
    public let channels: Int
    /// One entry per column including silent slots. The stride stays `channels`.
    public let speakers: [Speaker]
    /// Zero-based indices into `speakers` and each PCM frame, in native order.
    public let activeColumns: [Int]
    /// Bit i marks native column i for routing from the first frame.
    public let activeColumnMask: UInt32

    public init(data: Data, tables: URL, presentation: UInt32 = 0,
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
        let mask = vac4_active_columns(decoder)
        activeColumnMask = mask
        speakers = (0..<info.channels).map { Speaker(vac4_speaker(decoder, $0)) }
        activeColumns = Self.activeIndices(mask: mask, channels: channels)
    }

    static func activeIndices(mask: UInt32, channels: Int) -> [Int] {
        (0..<channels).filter { mask & (1 << $0) != 0 }
    }

    deinit { vac4_close(handle) }

    /// Fills interleaved floats and returns the number of sample frames. Zero means EOF.
    public func read(into buffer: inout [Float]) throws -> Int {
        var read = 0
        let result = buffer.withUnsafeMutableBufferPointer {
            vac4_decode_block(handle, $0.baseAddress, $0.count, &read)
        }
        guard result == VAC4_OK || result == VAC4_END else { throw DecoderError(result) }
        return read
    }

    /// Select exact replay. The next read may need to reconstruct considerable history.
    public func seek(to frame: UInt64) throws {
        let status = vac4_seek(handle, frame)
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
