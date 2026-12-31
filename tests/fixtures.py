"""Write the synthetic signals used by the spectral and player checks."""
from pathlib import Path
import subprocess
import sys

generators = Path(__file__).resolve().parents[1] / "spectral-tests"
for fixture in """
hsf high_clock range channels cores aspx
coupling joint playback fast_controls objects ajoc
coded_objects layers target_programs object_mix bed_program multiplex
scene programs mix_program legacy_mix selector hybrid
seek fractions speech
""".split():
    subprocess.run([sys.executable, "-B", generators / (fixture + ".py")], check=True)
