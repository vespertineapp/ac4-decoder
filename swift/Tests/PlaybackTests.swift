import Foundation
import Stageweft
import XCTest

/// Keep each set of test signals with the tables used to encode them.
final class PlaybackTests: XCTestCase {
    private func fixtures() throws -> URL {
        guard let path = ProcessInfo.processInfo.environment["STAGEWEFT_FIXTURES"] else {
            throw XCTSkip("Set STAGEWEFT_FIXTURES to the CTest offline-player/.build or etsi-player/.build directory.")
        }
        return URL(fileURLWithPath: path, isDirectory: true)
    }

    private func decode(_ decoder: Decoder) throws -> [Float] {
        var pcm = [Float](repeating: 0, count: Int(decoder.frames) * decoder.channels)
        XCTAssertEqual(try decoder.read(into: &pcm), Int(decoder.frames))
        XCTAssertTrue(pcm.allSatisfy(\.isFinite))
        XCTAssertTrue(pcm.contains { $0 != 0 })
        XCTAssertEqual(decoder.progress.position, decoder.frames)
        return pcm
    }

    private func ready(_ decoder: Decoder, _ samples: inout [Float]) throws -> Int? {
        try samples.withUnsafeMutableBufferPointer { try decoder.readReady(into: $0) }
    }

    private enum Status: Int { case invalid = 2, range = 3, limit = 4, io = 14 }

    private func failure<T>(_ code: Status, _ call: @autoclosure () throws -> T,
                            file: StaticString = #filePath, line: UInt = #line) {
        XCTAssertThrowsError(try call(), file: file, line: line) {
            XCTAssertEqual(($0 as? DecoderError)?.code, code.rawValue, file: file, line: line)
        }
    }

    func testSourceBoundsAndBrokenCallbacks() throws {
        failure(.invalid, try Decoder.Source(size: 0, container: .sync) { _, _ in 0 })
        for capacity in [-1, 1_048_577] {
            failure(.invalid, try Decoder.Source(size: 8, container: .sync, readAhead: capacity) { _, _ in 0 })
        }
        for returned in [-1, 0, 5] {
            let bad = try Decoder.Source(size: 8, container: .sync) { _, _ in returned }
            failure(.io, try Decoder.presentations(in: bad))
        }
    }

    func testShortReadsCancellationAndReadAhead() throws {
        let dir = try fixtures()
        let bytes = try Data(contentsOf: dir.appendingPathComponent("mono-13"))
        var offsets: [UInt64] = []
        var cancelAt = 2
        let source = try Decoder.Source(size: UInt64(bytes.count), container: .sync, readAhead: 1024,
                                        cancelled: { offsets.count >= cancelAt }) { offset, buffer in
            offsets.append(offset)
            let start = Int(offset)
            let end = start + min(7, buffer.count)
            return bytes.copyBytes(to: buffer, from: start..<end)
        }
        // Interrupt a short-read loop. The next request must refill the entire window.
        failure(.io, try Decoder.presentations(in: source))
        XCTAssertEqual(offsets, [0, 7])
        cancelAt = .max
        let tracks = try Decoder.presentations(in: source)
        XCTAssertEqual(tracks.count, 1)
        XCTAssertEqual(Array(offsets.dropFirst(2)), stride(from: 0, to: bytes.count, by: 7).map(UInt64.init))
        let calls = offsets.count
        cancelAt = calls
        failure(.io, try Decoder.presentations(in: source)) // Cancellation also applies to cache hits.
        cancelAt = .max
        let decoder = try Decoder(source: source, tables: dir)
        let expected = try decode(Decoder(data: bytes, tables: dir))
        XCTAssertTrue(try decode(decoder) == expected)
        XCTAssertEqual(offsets.count, calls)
    }

    func testCancelledRefillIsRetryable() throws {
        let dir = try fixtures()
        let bytes = try Data(contentsOf: dir.appendingPathComponent("mono-3"))
        var calls = 0
        var cancelAt = Int.max
        let source = try Decoder.Source(size: UInt64(bytes.count), container: .sync,
                                        cancelled: { calls >= cancelAt }) { offset, buffer in
            calls += 1
            let start = Int(offset)
            return bytes.copyBytes(to: buffer, from: start..<(start + buffer.count))
        }
        let decoder = try Decoder(source: source, tables: dir)
        cancelAt = calls + 1
        var block = [Float](repeating: 1, count: 8192)
        failure(.io, try decoder.read(into: &block))
        XCTAssertEqual(decoder.progress.position, 0)
        XCTAssertTrue(block.allSatisfy { $0 == 0 })
        XCTAssertNil(try ready(decoder, &block))
        cancelAt = .max
        let expected = try decode(Decoder(data: bytes, tables: dir))
        XCTAssertTrue(try decode(decoder) == expected)
    }

    func testPresentationIDFollowsChangingTOCOrder() throws {
        let dir = try fixtures()
        let dual = try Decoder.Source(file: dir.appendingPathComponent("dual"), container: .sync)
        let swap = try Decoder.Source(file: dir.appendingPathComponent("swap"), container: .sync)
        let tracks = try Decoder.presentations(in: swap)
        XCTAssertEqual(tracks, try Decoder.presentations(in: dual))
        XCTAssertEqual(tracks.map(\.index), [0, 1])
        XCTAssertEqual(tracks.map(\.id), [1, 2])
        XCTAssertEqual(tracks.map(\.preVirtualized), [true, false])
        XCTAssertTrue(tracks.allSatisfy { $0.enabled && $0.hasChannels && $0.groups == 1 })
        for track in tracks {
            let stable = try Decoder(source: dual, tables: dir, selection: .index(track.index))
            let reordered = try Decoder(source: swap, tables: dir, selection: .id(XCTUnwrap(track.id)))
            XCTAssertEqual(reordered.channels, track.index == 0 ? 2 : 6)
            let expected = try decode(stable)
            XCTAssertTrue(try decode(reordered) == expected)
        }
        failure(.range, try Decoder(source: swap, tables: dir, selection: .id(99)))
        failure(.limit, try Decoder(source: dual, tables: dir, maxPCMBytes: 1))
    }

    func testExactSeekPreviewAndPreparedTransfers() throws {
        let dir = try fixtures()
        var playback = Decoder.Playback()
        playback.seekPoints = 6
        let decoder = try Decoder(source: .init(file: dir.appendingPathComponent("mono-13"), container: .sync),
                                  tables: dir, playback: playback)
        XCTAssertEqual(decoder.speakers, [.center])
        XCTAssertEqual(decoder.progress.unitsDecoded, 0)
        var block = [Float](repeating: 1, count: 512)
        XCTAssertNil(try ready(decoder, &block))
        XCTAssertTrue(block.allSatisfy { $0 == 0 })
        XCTAssertEqual(decoder.progress.position, 0)
        XCTAssertTrue(try XCTUnwrap(decoder.seekFast(to: 50_000, preroll: 4)).approximate)
        XCTAssertTrue(decoder.progress.approximate)
        XCTAssertEqual(decoder.progress.pointsSaved, 0)
        try decoder.seek(to: 0)
        XCTAssertFalse(decoder.progress.approximate)
        let expected = try decode(decoder)
        XCTAssertEqual(decoder.progress.pointsSaved, 6)

        // The third saved state includes unit 17 and its exact PCM.
        let start = 17 * 2048 + 37
        let units = decoder.progress.unitsDecoded
        try decoder.seek(to: UInt64(start))
        failure(.invalid, try decoder.prepare(frames: 0))
        XCTAssertTrue(try decoder.prepare(frames: 512))
        XCTAssertEqual(decoder.progress.cacheHits, 1)
        XCTAssertEqual(decoder.progress.unitsDecoded, units)
        var tooLarge = [Float](repeating: 1, count: 513)
        XCTAssertNil(try ready(decoder, &tooLarge))
        XCTAssertTrue(tooLarge.allSatisfy { $0 == 0 })
        XCTAssertEqual(decoder.progress.position, UInt64(start))
        XCTAssertEqual(try ready(decoder, &block), 512)
        XCTAssertEqual(block, Array(expected[start..<(start + 512)]))

        try decoder.seek(to: decoder.frames - 13)
        failure(.range, try decoder.seek(to: decoder.frames + 1))
        XCTAssertTrue(try decoder.prepare(frames: 512))
        XCTAssertEqual(try ready(decoder, &block), 13)
        XCTAssertEqual(block.prefix(13), expected.suffix(13))
        XCTAssertTrue(block.dropFirst(13).allSatisfy { $0 == 0 })
        XCTAssertFalse(try decoder.prepare(frames: 512))
        XCTAssertEqual(try ready(decoder, &block), 0)
        XCTAssertTrue(block.allSatisfy { $0 == 0 })
        XCTAssertNil(try decoder.seekFast(to: decoder.frames))
    }

    func testPlaybackControlsAndObjectSpeakers() throws {
        let dir = try fixtures()
        let mono = try Decoder.Source(file: dir.appendingPathComponent("mono-13"), container: .sync)
        var playback = Decoder.Playback()
        playback.targetDB = .nan
        failure(.invalid, try Decoder(source: mono, tables: dir, playback: playback))
        playback.targetDB = -30
        playback.stereo = .signalled
        let stereo = try Decoder(source: mono, tables: dir, playback: playback)
        XCTAssertEqual(stereo.speakers, [.left, .right])
        XCTAssertEqual(stereo.activeColumnMask, 3)
        let dry = try decode(Decoder(source: mono, tables: dir))
        let folded = try decode(stereo)
        guard folded.count == 2 * dry.count else { return XCTFail("Expected two columns") }
        // The encoded programme level is -24 dB. Apply -6 dB and equal-power mono fold.
        XCTAssertTrue(dry.indices.allSatisfy {
            folded[2 * $0] == folded[2 * $0 + 1] &&
            abs(Double(folded[2 * $0]) - Double(dry[$0]) * sqrt(0.5) * 0.5) < 1e-10
        })

        let mix = try Decoder.Source(file: dir.appendingPathComponent("associated"), container: .sync)
        let presentation = try XCTUnwrap(Decoder.presentations(in: mix).first)
        XCTAssertTrue(presentation.associatedAudio)
        XCTAssertNil(presentation.id)
        var balance = Decoder.Playback()
        balance.associatedDB = -20
        let original = try decode(Decoder(source: mix, tables: dir))
        XCTAssertTrue(try decode(Decoder(source: mix, tables: dir, playback: balance)) != original)

        let objects = try Decoder.Source(file: dir.appendingPathComponent("direct"), container: .sync)
        let tracks = try Decoder.presentations(in: objects)
        XCTAssertEqual(tracks.map(\.objects), [2, 3])
        XCTAssertTrue(try XCTUnwrap(tracks.first).directObjects)
        XCTAssertTrue(try XCTUnwrap(tracks.first).ajoc)
        let render = try Decoder(source: objects, tables: dir, selection: .id(1),
                                 layout: .sevenOneFour, options: [.linearPower])
        XCTAssertEqual(render.speakers.count, 12)
        XCTAssertEqual(render.speakers.dropFirst(3).first, .lfe)
        XCTAssertEqual(render.activeColumnMask, 0xfff)
        _ = try decode(render)
    }
}
