"""Three-hour spliced and continuous mono. Explicit sizing permits trailing fill."""
from pathlib import Path
import sys
from seek import mono

if __name__ == '__main__':
    continuous = sys.argv[1:] == ['--continuous']
    if sys.argv[1:] and not continuous:
        raise SystemExit('usage: long_stream.py [--continuous]')
    name = 'three-hours-continuous.ac4' if continuous else 'three-hours.ac4'
    frames = (10800 * 30000 + 1000) // 1001 if continuous else 270000
    with (Path('.build') / name).open('xb') as out:
        for i in range(frames):
            # Continuous counters wrap to 1. Counter zero is a hard reset.
            frame = mono(i % 1020 + 1, 3) if continuous else mono(i % 1000, 2)
            assert len(frame) < 1024
            out.write(frame[:2] + (1020).to_bytes(2, 'big') + frame[4:])
            out.write(bytes(1024-len(frame)))
