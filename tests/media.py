"""Opt in with AC4_TEST_DIR. Inputs stay local. No output audio is written."""
from pathlib import Path
import json
import subprocess
import sys

tool, directory = sys.argv[1:]
root = Path(directory).resolve(strict=True)
transport = {".ts", ".m2ts", ".mts", ".trp"}
paths = sorted(p for p in root.rglob("*") if p.is_file() and not p.is_symlink()
               and p.suffix.lower() in {".ac4", ".mp4", ".m4a", *transport})
if not paths:
    raise SystemExit("No AC-4 inputs found in AC4_TEST_DIR")

def invoke(*args):
    return subprocess.run([tool, *args], timeout=300, capture_output=True, check=True).stdout

for path in paths:
    flags = ["--edges"] if path.suffix.lower() in transport else []
    info = json.loads(invoke("info", path, "--json", *flags))
    if flags:
        assert info["candidate_pids"]
        for pid in info["candidate_pids"]:
            stream = json.loads(invoke("info", path, "--json", "--pid", str(pid), *flags))
            assert stream["frames"] > 0
    else:
        assert info["frames"] > 0
print(len(paths), "local inputs inspected")

# Optional per-presentation verification for streams requiring explicit choices.
cases = root / "verify.json"
if cases.is_file():
    for case in json.loads(cases.read_text()):
        path = (root / case["file"]).resolve(strict=True)
        assert path.is_relative_to(root)
        args = case.get("options", [])
        assert isinstance(args, list) and all(isinstance(x, str) for x in args)
        assert b"concealed=0" in invoke("verify", path, *args)
