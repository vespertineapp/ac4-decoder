"""Generate sync streams and compare two release libac4.a builds. Run at repo root."""
import argparse
import hashlib
import math
import os
from pathlib import Path
import statistics
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "spectral-tests"))
from channels import fixture
from rates import bits, octets
from seek import mono, wrap


def surround(seq, i):
    # channels.movie_frame at 25 fps, one frame-rate factor bit, sparse I-frames.
    sync = str(int(i % 50 == 0))
    audio = octets(fixture(4, 1, i % 12)[0])
    meta = octets(bits(96, 7) + "000" + bits(2, 7) + "0000")
    payload = struct.pack(">H", len(audio)*2) + audio + meta
    header = "00" + bits(seq, 10) + "01" + bits(2, 4) + sync + "10"
    presentation = "100000" + "0"*11 + "1110" + "000" + sync + "0000"
    return wrap(octets(header + presentation + "011" + bits(len(payload), 11)) + payload)


def generate(path, count, writer):
    with path.open("xb") as output:
        for i in range(count):
            output.write(writer(i % 1020 + 1, i))
    print(path.name, count, "units", hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)


def build(directory, label, archive):
    exe = directory / label
    subprocess.run([os.environ.get("CXX", "c++"), "-O2", "-std=c++20", "-Iinclude",
                    "tools/cold_seek.cpp", archive, "-o", exe], check=True)
    return exe


def measure(exe, path, cuts, verbose):
    pcm = path.with_suffix("." + exe.name)
    result = subprocess.run([exe, path, pcm, str(cuts)], check=True, text=True, stdout=subprocess.PIPE)
    rows = [line.split() for line in result.stdout.splitlines()]
    if verbose:
        print("build mode position ms reads units settling")
        for row in rows:
            print(exe.name, *row)
    for mode in ("exact", "fast"):
        selected = [row for row in rows if row[0] == mode]
        times = sorted(float(row[2]) for row in selected)
        if len(times) != cuts:
            raise ValueError("missing cuts")
        reads = [int(row[3]) for row in selected]
        print(f"{exe.name:6} {mode:5} median {statistics.median(times):.3f} ms  "
              f"p95 {times[math.ceil(.95*cuts)-1]:.3f} ms  worst {max(times):.3f} ms  "
              f"reads {min(reads)}..{max(reads)}", flush=True)
    return pcm.read_bytes(), [(mode, pos, reads, units, settling)
                              for mode, pos, _, reads, units, settling in rows]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("--cuts", type=int, default=20)
    parser.add_argument("--verbose", action="store_true", help="print each timed cut")
    inputs = parser.add_mutually_exclusive_group()
    inputs.add_argument("--short", action="store_true", help="smoke test with 120 units per stream")
    inputs.add_argument("--hours", action="store_true", help="three hours at 25 fps with controlled splices")
    args = parser.parse_args()
    if not 1 <= args.cuts <= (24 if args.short else 100):
        parser.error("invalid cut count")
    streams = [("mono-2997", 17982, lambda seq, i: mono(seq, 3)), ("surround-25", 4500, surround)]
    if args.hours:
        # Same counter resets as long_stream.py, without trailing fill.
        streams = [("spliced-25", 270000, lambda seq, i: mono(i % 1000, 2))]
    with TemporaryDirectory(dir=".", prefix="build-seek-") as tmp:
        work = Path(tmp).resolve()
        before, after = [build(work, label, getattr(args, label)) for label in ("before", "after")]
        for name, count, writer in streams:
            path = work / (name + ".ac4")
            generate(path, 120 if args.short else count, writer)
            old, schedule = measure(before, path, args.cuts, args.verbose)
            new, check = measure(after, path, args.cuts, args.verbose)
            if old != new or schedule != check:
                raise ValueError("PCM or replay schedule changed")
            print("Matched exact and preview bytes, positions, reads, unit and settling counts.",
                  "Each exact cut also matched continuous playback.", flush=True)


if __name__ == "__main__":
    main()
