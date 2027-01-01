"""Measure CLI playback controls and file access with the matching tables and test signals."""
import json
import math
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
from smoke import run

tables = Path(".build")


def measure(source, channels, *options):
    # Let control queues and filter histories fill before measuring gain.
    with TemporaryDirectory(dir=".") as temp:
        path = Path(temp) / "segment.wav"
        action = "render" if "--layout" in options else "decode"
        run(action, tables / source, path, "--tables", tables, "--start", "6144", "--count", "4096", *options)
        data = path.read_bytes()
    assert struct.unpack_from("<HI", data, 22) == (channels, 48000)
    pcm = struct.unpack(f"<{4096 * channels}f", data[80:])
    assert all(math.isfinite(x) for x in pcm) and any(pcm)
    return pcm


def scaled(actual, original, gain):
    assert len(actual) == len(original)
    peak = max(map(abs, original))
    error = max(abs(x - gain * y) for x, y in zip(actual, original))
    assert error <= peak * 1e-6, (error, peak, gain)


def sparse_files_available():
    with TemporaryDirectory(dir=".") as temp:
        probe = Path(temp) / "probe"
        with probe.open("wb") as f:
            f.seek(1 << 20)
            f.write(b"\0")
        return probe.stat().st_blocks * 512 < 1 << 20


def large_sync(mono):
    # Plain content between ID3 tags remains seekable, without reading
    # the tag bodies. Sixteen maximum-sized tags cross the 256 MiB limit.
    with TemporaryDirectory(dir=".") as temp:
        large = Path(temp) / "long.ac4"
        original = tables / "mono-13"
        raw = original.read_bytes()
        with large.open("wb") as f:
            for _ in range(16):
                f.write(b"ID3\x04\0\0\x08\0\0\0")
                f.seek(1 << 24, 1)
            f.write(raw)
        assert large.stat().st_size > 256 << 20
        assert run("info", large, "--json") == run("info", original, "--json")
        assert run("verify", large, "--tables", tables) == run("verify", original, "--tables", tables)
        assert measure(large.resolve(), 1) == mono


def movie_outputs(gap, mono):
    # One chunk, with both its co64 offset and the trailing moov beyond the hole.
    def words(*values):
        return struct.pack(f">{len(values)}I", *values)

    def box(name, *parts):
        body = b"".join(parts)
        return words(8 + len(body)) + name.encode() + body

    raw = (tables / "mono-13").read_bytes()
    size = int.from_bytes(raw[2:4], "big")
    frames = list(struct.iter_unpack(f">HH{size}s", raw))
    assert all(sync == 0xac40 and n == size for sync, n, _ in frames)
    n = len(frames)
    audio = b"".join(unit for _, _, unit in frames)
    head = box("ftyp", b"isom", words(0), b"isom")
    config = box("dac4", bytes.fromhex("203a") + bytes(10))  # v1, legacy bitstream, 48 kHz, rate 13
    entry = box("ac-4", words(0, 1, 0, 0, 0x20010, 0, 48000 << 16), config)
    offset = len(head) + 16 + gap
    stbl = box("stbl", box("stsd", words(0, 1), entry), box("stsz", words(0, size, n)),
               box("stsc", words(0, 1, 1, n, 1)), box("co64", words(0, 1), struct.pack(">Q", offset)),
               box("stts", words(0, 1, n, 2048)))
    refs = box("dref", words(0, 1), box("url ", words(1)))
    media = box("mdia", box("mdhd", words(0, 0, 0, 48000, n * 2048, 0)),
                box("hdlr", words(0, 0), b"soun", bytes(16)),
                box("minf", box("smhd", words(0, 0)), box("dinf", refs), stbl))
    edit = box("edts", box("elst", words(0, 1, 20000, 73, 65536)))
    movie = box("moov", box("mvhd", words(0, 0, 0, 48000, 20000, 0)), box("trak", edit, media))
    with TemporaryDirectory(dir=".") as temp:
        path = Path(temp) / "mono.mp4"
        with path.open("wb") as f:
            f.write(head + struct.pack(">I4sQ", 1, b"mdat", 16 + gap + len(audio)))
            f.seek(offset)
            f.write(audio + movie)
        info = run("info", path, "--json")
        parsed = json.loads(info)
        assert parsed["frames"] == n and parsed["edited_base_samples"] == 20000
        verified = run("verify", path, "--tables", tables)
        assert "samples=20000 " in verified and "checks=3" in verified
        decoded, rendered = path.with_suffix(".mono.wav"), path.with_suffix(".stereo.wav")
        # The 73-sample edit puts this seek at sample 6144 of the original.
        options = ("--tables", tables, "--start", "6071", "--count", "4096")
        run("decode", path, decoded, *options)
        run("render", path, rendered, *options, "--layout", "stereo")
        wave = decoded.read_bytes()
        assert wave[80:] == struct.pack("<4096f", *mono)
        return info, verified, wave, rendered.read_bytes()


mono = measure("mono-13", 1)
small = movie_outputs(0, mono)
if sparse_files_available():
    assert small == movie_outputs(1 << 32, mono)
    large_sync(mono)
else:
    print("Sparse file extension unavailable. Retaining virtual-reader large file coverage.")
scaled(measure("mono-13", 1, "--target-db", "-27.5"), mono, 2 ** (-3.5 / 6))
# No compressor or real-time gain is signalled here.
assert measure("mono-13", 1, "--realtime", "--drc", "--headphones") == mono
fold = measure("mono-13", 2, "--layout", "stereo", "--target-db", "-30")
assert fold[::2] == fold[1::2]
scaled(fold[::2], mono, math.sqrt(.5) * .5)
stereo = [measure("dual", 2, "--id", "2", "--layout", "stereo", "--stereo-method", method)
          for method in ["signalled", "left-right", "matrix", "weighted-matrix"]]
assert stereo[0] == stereo[1] and len(set(stereo)) == 3
assert measure("associated", 6, "--associated-db", "-20") != measure("associated", 6)
assert measure("dialogue", 6, "--dialogue-db", "-12") != measure("dialogue", 6)

plain = measure("enhance", 1)
scaled(measure("enhance", 1, "--realtime"), plain, 10 ** (-6 / 20))
boost = measure("enhance", 1, "--enhance-db", "6")
assert boost != plain and boost == measure("enhance", 1, "--enhance-db", "12")

# Mode 2 applies to speakers, mode 3 to headphones. A -10 dB target
# activates both ranges. Only the selected profile can halve amplitude.
for name in ["drc-2", "drc-3"]:
    speakers = measure(name, 6, "--drc", "--target-db", "-10")
    headphones = measure(name, 6, "--drc", "--headphones", "--target-db", "-10")
    scaled(speakers, headphones, .5 if name == "drc-2" else 2)

scene = ("--layout", "7.1.4", "--id", "1")
scaled(measure("direct", 12, *scene, "--target-db", "-30"), measure("direct", 12, *scene), .5)
report = run("verify", tables / "mono-13", "--tables", tables, "--seek-points", "6")
fields = dict(x.split("=") for x in report.split())
assert fields["checks"] == "3" and fields["points_saved"] == "6" and int(fields["cache_hits"]) > 0
for options in [
    ["--target-db", "-64.01"], ["--target-db", "nan"], ["--target-db", "0x1"],
    ["--target-db", "-1.0.0"], ["--associated-db", ".01"], ["--dialogue-db", "-97"],
    ["--enhance-db", "12.1"], ["--enhance-db", "-1"], ["--seek-points", "9"],
    ["--headphones"], ["--drc", "--layout", "5.1"], ["--stereo-method", "signalled"],
    ["--layout", "stereo", "--stereo-method", "unknown"],
    ["--layout", "7.1.4", "--group", "0", "--dialogue-db", "+3"],
]:
    run("verify", tables / "mono-13", *options, status=2)
