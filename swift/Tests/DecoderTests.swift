import Foundation
import XCTest
import VespertineAC4

final class DecoderTests: XCTestCase {
    func testEmptyInput() {
        XCTAssertThrowsError(try Decoder(data: Data(), tables: URL(fileURLWithPath: "."))) {
            XCTAssertEqual(($0 as? DecoderError)?.code, 2)
        }
    }

    func testMissingTables() {
        XCTAssertThrowsError(try Decoder(data: Data([0xac, 0x40]),
                                         tables: URL(fileURLWithPath: "missing-directory"))) {
            XCTAssertEqual(($0 as? DecoderError)?.code, 5)
        }
    }

    #if canImport(Stageweft)
    func testRenderedSpeakerOrder() throws {
        let env = ProcessInfo.processInfo.environment
        guard let path = env["AC4_FIXTURES"] ?? env["STAGEWEFT_FIXTURES"] else {
            throw XCTSkip("Set AC4_FIXTURES or STAGEWEFT_FIXTURES to the corresponding .build directory.")
        }
        let dir = URL(fileURLWithPath: path)
        let fixture = env["AC4_FIXTURES"] == nil ? "direct" : "object-options-0"
        let data = try Data(contentsOf: dir.appendingPathComponent(fixture))
        let surround: [Decoder.Speaker] = [.left, .right, .center, .lfe, .sideLeft, .sideRight]
        let base = surround + [.backLeft, .backRight]
        let layouts: [(Decoder.Layout, [Decoder.Speaker])] = [
            (.surround, surround),
            (.sevenOneFour, base + [.topFrontLeft, .topFrontRight, .topBackLeft, .topBackRight]),
            (.nineOneSix, base + [.wideLeft, .wideRight, .topFrontLeft, .topFrontRight,
                                   .topSideLeft, .topSideRight, .topBackLeft, .topBackRight])
        ]
        for (layout, expected) in layouts {
            let decoder = try Decoder(data: data, tables: dir, layout: layout)
            XCTAssertEqual(decoder.speakers, expected)
            XCTAssertEqual(decoder.activeColumns, Array(expected.indices))
            XCTAssertEqual(decoder.channels, expected.count)
        }
    }

    #endif

    func testNativePresenceFlags() throws {
        guard let path = ProcessInfo.processInfo.environment["AC4_FIXTURES"] else {
            throw XCTSkip("Set AC4_FIXTURES to the CTest .build directory.")
        }
        let dir = URL(fileURLWithPath: path)
        for flags in 0..<16 {
            let data = try Data(contentsOf: dir.appendingPathComponent("carrier-\(flags)"))
            let decoder = try Decoder(data: data, tables: dir)
            let mode = flags == 7 ? 12 : 11 + flags % 4
            var active = Array(0..<mode)
            if flags & 8 == 0 { active.removeAll { $0 == 7 || $0 == 8 } }
            if flags & 4 == 0 { active.removeAll { $0 == 2 } }
            if flags & 2 == 0 { active.removeAll { $0 == 9 || $0 == 10 } }
            if flags & 1 == 0 { active.removeAll { $0 == 5 || $0 == 6 } }
            XCTAssertEqual(decoder.channels, mode, "carrier-\(flags)")
            #if canImport(Stageweft)
            var order: [Decoder.Speaker] = mode >= 13 ? [.screenLeft, .screenRight] : [.left, .right]
            order += [.center, .sideLeft, .sideRight, .topFrontLeft, .topFrontRight,
                      .backLeft, .backRight, .topBackLeft, .topBackRight]
            if mode >= 13 { order += [.left, .right] }
            if mode.isMultiple(of: 2) { order.append(.lfe) }
            XCTAssertEqual(decoder.speakers, order, "carrier-\(flags)")
            #endif
            XCTAssertEqual(decoder.activeColumns, active, "carrier-\(flags)")
            XCTAssertEqual(decoder.activeColumnMask, active.reduce(UInt32(0)) { $0 | (1 << $1) })
        }
    }

    func testGeneratedSeek() throws {
        guard let path = ProcessInfo.processInfo.environment["AC4_FIXTURES"] else {
            throw XCTSkip("Set AC4_FIXTURES to the CTest .build directory.")
        }
        let dir = URL(fileURLWithPath: path)
        let data = try Data(contentsOf: dir.appendingPathComponent("seek-13"))
        let decoder = try Decoder(data: data, tables: dir)
        XCTAssertEqual(decoder.channels, 1)
        XCTAssertEqual(decoder.activeColumnMask, 1)
        #if canImport(Stageweft)
        XCTAssertEqual(decoder.speakers, [.center])
        #endif
        XCTAssertEqual(decoder.activeColumns, [0])
        let carrier = try Decoder(data: Data(contentsOf: dir.appendingPathComponent("carrier-7")), tables: dir)
        XCTAssertEqual(carrier.channels, 12)
        XCTAssertEqual(carrier.activeColumnMask, 0xe7f)
        #if canImport(Stageweft)
        XCTAssertEqual(carrier.speakers, [.left, .right, .center, .sideLeft, .sideRight, .topFrontLeft,
                                          .topFrontRight, .backLeft, .backRight, .topBackLeft, .topBackRight, .lfe])
        #endif
        XCTAssertEqual(carrier.activeColumns, [0, 1, 2, 3, 4, 5, 6, 9, 10, 11])
        XCTAssertEqual(decoder.sampleRate, 48000)
        var full = [Float](repeating: 0, count: Int(decoder.frames))
        XCTAssertEqual(try decoder.read(into: &full), 86016)
        XCTAssertEqual(try decoder.read(into: &full), 0)
        try decoder.seek(to: 0)
        _ = try decoder.read(into: &full)
        let result = try XCTUnwrap(decoder.seekFast(to: 50000, preroll: 6))
        XCTAssertTrue(result.approximate)
        XCTAssertEqual(result.settlingFrames, 6)
        try decoder.seek(to: 50000)
        var part = [Float](repeating: 0, count: 128)
        XCTAssertEqual(try decoder.read(into: &part), 128)
        XCTAssertEqual(part, Array(full[50000..<50128]))
        XCTAssertNil(try decoder.seekFast(to: decoder.frames))
    }
}
