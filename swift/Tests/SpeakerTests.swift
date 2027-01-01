import XCTest
#if canImport(Stageweft)
import CAC4
@testable import Stageweft
#else
@testable import VespertineAC4
#endif

/// Exercise the bridge on every PR, including builds without the synthesis tables.
final class SpeakerTests: XCTestCase {
    #if canImport(Stageweft)
    func testSpeakerNames() {
        let positions: [(VAC4Speaker, Decoder.Speaker)] = [
            (VAC4_LEFT, .left), (VAC4_RIGHT, .right), (VAC4_CENTER, .center),
            (VAC4_LFE, .lfe), (VAC4_LFE2, .lfe2),
            (VAC4_SIDE_LEFT, .sideLeft), (VAC4_SIDE_RIGHT, .sideRight),
            (VAC4_BACK_LEFT, .backLeft), (VAC4_BACK_RIGHT, .backRight), (VAC4_BACK_CENTER, .backCenter),
            (VAC4_TOP_FRONT_LEFT, .topFrontLeft), (VAC4_TOP_FRONT_RIGHT, .topFrontRight),
            (VAC4_TOP_SIDE_LEFT, .topSideLeft), (VAC4_TOP_SIDE_RIGHT, .topSideRight),
            (VAC4_TOP_BACK_LEFT, .topBackLeft), (VAC4_TOP_BACK_RIGHT, .topBackRight),
            (VAC4_WIDE_LEFT, .wideLeft), (VAC4_WIDE_RIGHT, .wideRight),
            (VAC4_SCREEN_LEFT, .screenLeft), (VAC4_SCREEN_RIGHT, .screenRight),
            (VAC4_TOP_CENTER, .topCenter), (VAC4_TOP_FRONT_CENTER, .topFrontCenter),
            (VAC4_TOP_BACK_CENTER, .topBackCenter), (VAC4_BOTTOM_FRONT_CENTER, .bottomFrontCenter),
            (VAC4_BOTTOM_FRONT_LEFT, .bottomFrontLeft), (VAC4_BOTTOM_FRONT_RIGHT, .bottomFrontRight),
            (VAC4_UNKNOWN, .unknown), (VAC4Speaker(rawValue: 0xffff), .unknown)
        ]
        for (native, expected) in positions {
            XCTAssertEqual(Decoder.Speaker(rawValue: native.rawValue) ?? .unknown, expected, "C speaker \(native.rawValue)")
        }
    }

    #endif

    func testActiveIndicesPreserveThePCMStride() {
        XCTAssertEqual(Decoder.activeIndices(mask: 0, channels: 6), [])
        XCTAssertEqual(Decoder.activeIndices(mask: 0xe7f, channels: 12), [0, 1, 2, 3, 4, 5, 6, 9, 10, 11])
        XCTAssertEqual(Decoder.activeIndices(mask: 0x8080_0003, channels: 24), [0, 1, 23])
        XCTAssertEqual(Decoder.activeIndices(mask: .max, channels: 24), Array(0..<24))
    }
}
