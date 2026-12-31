"""Media-free CLI coverage, including truncated input and JSON output."""
from pathlib import Path
import json
import subprocess
import sys
from tempfile import TemporaryDirectory

def run(*args, status=0):
    p = subprocess.run([sys.argv[1], *args], text=True, capture_output=True, timeout=25)
    assert p.returncode == status and 'Sanitizer' not in p.stderr, (args, p.stdout, p.stderr)
    return p.stdout if not status else p.stderr

if __name__ == '__main__':
    assert 'ac4 info' in run('--help')
    assert '0.1.0' in run('--version')
    with TemporaryDirectory(dir='.') as folder:
        path = Path(folder) / 'test.ac4'
        frame = bytes.fromhex('ac40 0005 0007 6100 01')
        path.write_bytes(frame * 2)
        report = json.loads(run('info', path, '--json'))
        assert report['frames'] == 2 and report['coded_samples'] == 4096
        assert report['presentations'] == [] and report['base_hz'] == 48000
        assert '2 frames' in run('info', path)
        assert 'tables' in run('verify', path, '--tables', folder, status=1)
        run('decode', path, 'example.wav', '--start', '-1', status=2)
        run('render', path, 'example.wav', '--layout', 'stereo', '--fade', 'linear-power', status=2)
        run('info', path, '--json', '--json', status=2)
        for i in range(len(frame)):
            path.write_bytes(frame[:i])
            run('info', path, '--json', status=1)
        path.write_bytes(frame + frame[:-1])
        run('info', path, status=1)
