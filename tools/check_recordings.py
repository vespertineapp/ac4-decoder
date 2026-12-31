"""Replay the measured selections from matching local inputs, without playback."""
from argparse import ArgumentParser
from array import array
from concurrent.futures import ThreadPoolExecutor
import csv
import hashlib
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory

def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as source:
        for block in iter(lambda: source.read(1048576), b''):
            h.update(block)
    return h.hexdigest()

def native(path, width, count, objects):
    # Map native decoder columns to WAVEFORMATEXTENSIBLE columns.
    if width == 2:
        order = [0, 1]
    elif width == 6:
        order = [0, 1, 2, 4, 5, 3]
    elif width == 12 and objects:
        order = [0, 1, 2, 3, 6, 7, 4, 5, 8, 9, 10, 11]
    elif width == 12:
        order = [0, 1, 2, 6, 7, 8, 9, 4, 5, 10, 11, 3]
    else:
        raise ValueError("Unexpected channel count")
    with path.open('rb') as source:
        header = source.read(80)
        if (header[:4] != b'RIFF' or header[72:76] != b'data'
                or struct.unpack_from('<HI', header, 22) != (width, 48000)
                or struct.unpack_from('<I', header, 44)[0] != 3
                or struct.unpack_from('<I', header, 76)[0] != count * width * 4
                or path.stat().st_size != 80 + count * width * 4):
            raise ValueError("Unexpected WAV header or duration")
        for chunk in iter(lambda: source.read(width * 4 * 32768), b''):
            data = array('I', chunk)
            output = array('I', data)
            for i, column in enumerate(order):
                output[i::width] = data[column::width]
            yield output.tobytes()

def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--ac4", type=Path, default=Path("build/ac4"))
    parser.add_argument("--tables", type=Path, default=Path(".build"))
    parser.add_argument("-j", type=int, choices=range(1, 5), default=1)
    args = parser.parse_args()
    if not args.directory.is_dir():
        parser.error("Provide a directory of local test recordings.")
    media = {digest(p):p for p in args.directory.rglob('*')
             if not p.is_symlink() and p.is_file() and p.suffix.lower() in {'.ac4','.ts','.mp4'}
             and p.stat().st_size <= 256 * 1024**2}
    index = Path(__file__).resolve().parents[1] / 'evidence' / 'selections.tsv'
    with index.open() as source:
        rows = list(csv.DictReader(source, delimiter='\t'))

    def check(row):
        src = media.get(row['source_sha256'])
        if not src:
            return 'missing'
        opts = row['options'].split() if row['options'] != '-' else []
        if '--dsi-from' in opts:
            i = opts.index('--dsi-from') + 1
            matches = [v for k,v in media.items() if k.startswith(opts[i])]
            if len(matches) != 1:
                return 'missing'
            opts[i] = str(matches[0])
        objects = '--layout' in opts
        with TemporaryDirectory() as tmp:
            path = Path(tmp) / 'out.wav'
            subprocess.run([args.ac4, 'render' if objects else 'decode', src, path,
                            '--tables', args.tables, *opts], stdout=subprocess.DEVNULL,
                           check=True, timeout=300)
            h = hashlib.sha256()
            for chunk in native(path, int(row['channels']), int(row['samples']), objects):
                h.update(chunk)
            return 'match' if h.hexdigest() == row['pcm_sha256'] else 'different'

    with ThreadPoolExecutor(max_workers=args.j) as pool:
        results = []
        for row, result in zip(rows, pool.map(check, rows)):
            print(row['selection'], result, flush=True)
            results.append(result)
    print(results.count('match'), 'matching selections,', results.count('missing'), 'missing')
    return int('different' in results or 'match' not in results)

if __name__ == '__main__':
    raise SystemExit(main())
