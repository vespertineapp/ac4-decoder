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

        # Independently calculated long-division CRCs. Programme 42 has
        # two private PES PIDs with different language descriptors.
        def packet(pid, body):
            assert len(body) <= 182
            return (bytes([0x47, 0x40 | (pid >> 8), pid & 255, 0x30, 183 - len(body), 0])
                    + bytes([255]) * (182 - len(body)) + body)

        def pes(audio):
            return bytes.fromhex("000001bd") + (3 + len(audio)).to_bytes(2, "big") + bytes.fromhex("840000") + audio

        pat = packet(0, bytes.fromhex("00 00b00d0001c10000002ae100 df405f2c"))
        pmt = packet(256, bytes.fromhex(
            "00 02b02d002ac10000e200f000 06e200f00a7f0215000a04656e6700"
            "06e201f00c050441432d340a0466726103 df856540"))
        en = packet(512, pes(frame))
        fr = packet(513, pes(frame * 2))
        ts = path.with_suffix(".m2ts")
        # An M2TS timestamp can begin with 0xac, as can the raw sync word.
        ts.write_bytes(b"".join(b"\xac\x40\x00\x00" + x for x in (pat, pmt, en, fr)))
        scan = json.loads(run("info", ts, "--json"))
        assert scan["candidate_pids"] == [512, 513] and scan["packet_size"] == 192
        assert scan["pat_complete"] and scan["psi_errors"] == 0 and not scan["mapping_changed"]
        assert scan["services"][0]["ac4_descriptor"] and scan["services"][1]["ac4_registration"]
        assert scan["services"][1]["languages"] == [{"code": "fra", "audio_type": 3}]
        assert "Programme 42" in run("info", ts)
        report = json.loads(run("info", ts, "--program", "42", "--language", "FRA", "--json"))
        assert report["pid"] == 513 and report["packet_size"] == 192 and report["frames"] == 2
        assert report["service"] == scan["services"][1]
        assert "Several" in run("info", ts, "--program", "42", status=1)
        run("info", ts, "--program", "42", "--language", "jpn", status=1)
        run("info", ts, "--program", "42", "--pid", "512", status=2)
        run("info", ts, "--language", "eng", status=2)
        run("info", ts, "--program", "42", "--language", "e\x1bg", status=2)
        run("info", ts, "--program", "0", status=2)
        run("info", ts, "--program", "65536", status=2)
        run("info", ts, "--pid", "0", status=2)
        run("verify", ts, "--program", "42", "--language", "eng", "--tables", folder, status=1)
        extracted = ts.with_suffix(".ac4.raw")
        run("extract", ts, extracted, "--program", "42", "--language", "eng")
        assert extracted.read_bytes() == frame
        # An interior gap on the selected PID survives edge trimming. The
        # independent French PID must still be readable.
        ts.write_bytes(pat + pmt + en + fr + en[:3] + bytes([en[3] | 2]) + en[4:])
        for selection in [("--pid", "512"), ("--program", "42", "--language", "eng")]:
            error = run("info", ts, *selection, "--edges", status=1)
            assert "PID 512" in error and "continuity" in error and "--pid" not in error, error
        assert json.loads(run("info", ts, "--pid", "513", "--json"))["frames"] == 2
        ts.write_bytes(pat + pmt[:-1] + bytes([pmt[-1] ^ 1]) + en)
        damaged = json.loads(run("info", ts, "--json"))
        assert damaged["psi_errors"] == 1 and damaged["candidate_pids"] == [512] and not damaged["services"]
        run("info", ts, "--program", "42", status=1)
        assert json.loads(run("info", ts, "--pid", "512", "--json"))["frames"] == 1
        dependent = frame[:6] + b"\x41" + frame[7:]
        ts.write_bytes(b"\x00" * 19 + pat + pmt + packet(512, pes(dependent + frame)) + b"\x00" * 11)
        report = json.loads(run("info", ts, "--program", "42", "--edges", "--json"))
        assert report["head_bytes"] == 19 and report["tail_bytes"] == 11
        assert report["skipped_frames"] == 1 and report["frames"] == 1 and report["pes_packets"] == 1
