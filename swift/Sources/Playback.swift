internal import CAC4

extension Decoder {
    /// Native column identities. A lone height pair on an immersive carrier
    /// may occupy the front or back slots. Inspect activeColumnMask too.
    public enum Speaker: UInt32, Sendable {
        case unknown = 0, left, right, center, lfe, sideLeft, sideRight, backLeft, backRight
        case topFrontLeft, topFrontRight, topSideLeft, topSideRight, topBackLeft, topBackRight
        case wideLeft, wideRight, lfe2, screenLeft, screenRight, topCenter
        case topFrontCenter, topBackCenter, bottomFrontLeft, bottomFrontRight, bottomFrontCenter, backCenter
    }

    public struct Playback: Sendable {
        public enum Stereo: UInt32, Sendable { case signalled = 0, leftRight, matrix, weightedMatrix }
        public enum Dynamics: Sendable { case speakers, headphones }
        public var stereo: Stereo?
        public var dynamics: Dynamics?
        public var objectTarget: UInt32?
        public var targetDB: Double?
        public var realTimeLoudness = false
        public var enhancementDB = 0.0
        public var dialogueDB = 0.0
        public var associatedDB = 0.0
        /// At most eight additional exact snapshots, learned on first playback.
        public var seekPoints: UInt32 = 0

        public init() {}
        internal func configuration(byID: Bool) -> VAC4Playback {
            var p = VAC4Playback()
            if byID { p.flags |= UInt32(VAC4_BY_ID) }
            if let stereo { p.flags |= UInt32(VAC4_STEREO); p.stereo_method = stereo.rawValue }
            if let dynamics {
                p.flags |= UInt32(VAC4_DYNAMICS)
                if dynamics == .headphones { p.flags |= UInt32(VAC4_HEADPHONES) }
            }
            if let targetDB { p.flags |= UInt32(VAC4_LEVEL); p.target_db = targetDB }
            if let objectTarget { p.flags |= UInt32(VAC4_OBJECT_TARGET); p.object_target = objectTarget }
            if realTimeLoudness { p.flags |= UInt32(VAC4_REAL_TIME) }
            p.enhancement_db = enhancementDB
            p.dialogue_db = dialogueDB
            p.associated_db = associatedDB
            p.seek_points = seekPoints
            return p
        }
    }

    public struct Progress: Sendable {
        public let position, unitsDecoded, cacheHits: UInt64
        public let pointsSaved: UInt32
        public let approximate: Bool
    }
}
