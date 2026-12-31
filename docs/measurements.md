# What the comparisons show

Three questions need three different controls. Exact replay is checked
against continuous decoding. An approximate cut is compared with the same
samples reached from the beginning. A cross-decoder comparison requires
a known speaker order, clock and level.

The reference is an existing decoder, used only as a black box. The
measurements use its output. No reference code, media or PCM is included.
All results are numerical. There has been no listening test.

## Exact output and coverage

[selections.tsv](../evidence/selections.tsv) identifies 50 source files
by SHA-256 and 73 selections by source, PID, presentation and options.
There are 47 MP4, 2 elementary and 24 transport selections. Of the 73,
68 use the channel path and five use a 7.1.4 object render. The same
programme can occur in multiple containers or languages.

All 316,633,045 sample frames, or 1,632,737,486 interleaved float values,
matched the continuous baseline byte for byte in exact mode. The comparison
covers 6,530,949,944 bytes. Independently, each traversal checked finite
samples, zero concealment, three repeated reads of 4,139 frames and EOF.
The 219 windows start at zero, one third of the possible start range and
the last valid start. The result establishes a regression baseline on
arm64 macOS with Apple Clang. A different math library may round differently.

```sh
python3 tools/check_recordings.py /path/to/recordings --ac4 build/ac4 --tables .build
```

The checker looks up local files by digest, exports one temporary WAV at
a time and maps its speaker columns back to native order without converting
the float bits. It reports missing selections separately. The complete
check requires **73 matches and zero missing**. A matching digest checks
reproduction of this decoder's results. For independent comparisons use
the following pairs.

## One response across programmes

[28 pairs](../evidence/pairs.tsv) reduce to **13 distinct pairs** after
grouping by both excerpt hashes. Each uses 30 seconds at 48 kHz. Twelve
use 25 fps with 15/16 output-clock conversion. Pair 12 uses 23.4375 fps
with 2,048 samples per frame at both ends. The measured lag of the local
output is 97.5 samples in the converted group and zero in the control.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="images/response-dark.svg">
  <img src="images/response-light.svg" alt="The converted group loses about 1.73 dB in the reference at 22.125 kHz. The native-clock control stays level.">
</picture>

| Group | Pairs | Error below 20 kHz | Full-band error before fit | Effect of the shared response |
|---|---:|---:|---:|---|
| Converted, surround | 8 | −115.05 to −99.31 dB | −92.50 to −50.38 dB | Removes 99.137–99.997% of error power at and above 20 kHz |
| Converted, stereo | 4 | −118.96 to −105.31 dB | −118.62 to −105.26 dB | Removes 50.4–83.4% of a much smaller high-band residual |
| Native clock, stereo | 1 | −141.10 dB | −140.71 dB | Applying the curve increases full-band error to −38.43 dB |

Each error is 10 log₁₀ of summed squared difference divided by **total
reference power**, including for the below-20-kHz column. The level
ratios in the figure use reference divided by local output. In the eight
surround pairs, the reference is 1.395–1.399 dB lower at **22,001.95 Hz**
and 1.724–1.728 dB lower at **22,125 Hz**. The frequency matters on this
slope. The four converted stereo pairs have too little energy in these
bins to estimate their levels.

### Fit once, then hold the response fixed

1. Read 1,440,000 frames without gain fitting. Match stereo directly.
   Use native columns `0 1 2 5 3 4` for six feeds. For ten feeds use
   `0 1 2 11 3 4 5 6 9 10` after checking that rear columns 7 and 8
   are zero. Column numbers start at zero.
2. Use complete 8,192-point periodic Hann windows every 4,096 samples.
   For converted pairs advance the local segment by 97 samples, offset
   its window argument by −½ and rotate bin k by exp(iπk/8192). For
   the native control omit all three adjustments. Include DC once and
   omit Nyquist. No audio is resampled for this measurement.
3. Let X be the aligned local spectrum and Y the reference. On **pair
   21** pool channels and windows at each frequency. Fit a real amplitude
   A = max(0, Re Σ(X conj(Y)) / Σ|X|²). Use unity where local energy
   is at most 10⁻¹⁵ of total reference energy. The delay fixes the linear
   phase. There is no free phase per bin.
4. Freeze A. Compare Σ|AX − Y|² with Σ|X − Y|² on all pairs. One row is
   the fit, eleven converted rows and the native control are held out.
   Level ratios are omitted below the 10⁻¹¹ reference-power threshold.

The curve improves all twelve converted pairs. For the seven held-out
surround pairs it explains at least 99.13% of the high-band discrepancy.
The [local converter in isolation](../evidence/passband.txt) measures
−0.000011 dB at 22,125 Hz. The failure of the same curve on a native
clock and the conversion-specific offset support a difference in the
reference conversion path. A different stage enabled for the same
programmes could produce the pattern. One native programme cannot
identify the filter. **The decoder's converter is unchanged.**

[Results by pair](../evidence/common-response.tsv) ·
[Independent level and phase split](../evidence/response.txt) ·
[Alignment derivation](PROVENANCE.md#independent-upper-band-measurement)

Build [response.cpp](../tools/response.cpp) to repeat the fit with your
own matched captures. Supply a whitespace-separated manifest with
pair label, reference feed count, conversion flag, local file and
reference file. Put the training row at the top. Both inputs are
headerless little-endian float32 in their respective orders.

```sh
c++ -std=c++20 -O2 tools/response.cpp -o build/response
build/response < pairs.in
```

```text
21 6 1 "local-21.f32" "reference-21.f32"
5 10 1 "local-5.f32" "reference-5.f32"
12 2 0 "local-12.f32" "reference-12.f32"
```

## One moving signal

A 15-frame scene with nine objects supplies an isolated handoff from
centre to rear right height. The control update lands at sample
6 × 2,048 + 32 × 32 + 2,048 = **15,360**. Both speaker renders begin
the incoming contribution there. The last nonzero outgoing sample differs.

| Rule | Last outgoing sample | 7.1.4 error | 9.1.6 error |
|---|---:|---:|---:|
| `linear-gain` · default | 16,383 | −11.765 dB | −11.765 dB |
| `linear-power` · optional | 16,382 | −121.431 dB | −121.431 dB |

For TS 103 448 V1.1.1 §5.5.3, step i starts at zero and
t = (i + 1)/(D + 1). Gain is (1 − t)a + tb for endpoints a and b.
The optional law uses t = (i + 1)/max(1, D) and interpolates power.
For nonnegative gains this gives √((1 − t)a² + tb²). Steps stop at
the destination. An interrupted ramp starts again from the current
value. [Signed coefficients](PROVENANCE.md#a-joc-matrix-timing-independent-of-speaker-ramps)
have a separate polarity rule.

For each render, compare samples 15,360–16,383 inclusive on native
columns 2 and width − 1 against capture columns 2 and 11. The stationary
LFE RMS ratio across all 30,720 frames is 0.500000 in both rooms. Apply
that factor to the capture globally, then use unity gain throughout the
moving interval. Report 10 log₁₀ of error power divided by the adjusted
reference power of those two lanes. The [numbers](../evidence/motion.tsv)
apply to this move. They do not measure every object or establish the
algorithm inside the reference. The published gain rule remains the default.

## Seek latency and error

Use three cuts in each of 22 real selections, including channels and
objects. For duration L, start at floor((L − 4,096) × i / 3), i = 1, 2, 3.
Measure the time from choosing the independent frame through preparing
4,096 output frames on an indexed source. Exclude open, comparison and
file output. Sum squared error over all channels and cuts, divide by
the corresponding exact signal energy and take 10 log₁₀. The worst
column uses the largest ratio on a single non-silent cut. The 95th
percentile uses nearest rank.

| Requested units | Median actual | Zero error / 66 | Pooled dB | Worst dB | Median ms | p95 ms |
|---:|---:|---:|---:|---:|---:|---:|
| 0 | 13 | 31 | −9.30 | +1.34 | 22.98 | 136.00 |
| 2 | 23 | 50 | −53.89 | −28.15 | 49.34 | 143.28 |
| 4 | 24 | 51 | −59.27 | −33.47 | 49.65 | 149.97 |
| **8** | **24** | **53** | **−59.27** | **−33.47** | **52.73** | **146.02** |
| 12 | 25 | 57 | −59.27 | −33.47 | 56.24 | 163.55 |
| 32 | 50 | 63 | −59.27 | −33.47 | 107.07 | 276.35 |
| 64 | 75 | 63 | −59.27 | −33.47 | 163.49 | 455.24 |

The [ten-length sweep](../evidence/seek.tsv) used two workers on a shared
arm64 Mac. Eight units gave two more zero-error cuts than four while
keeping p95 below the 150 ms target. Twelve exceeded that target without
improving pooled error at the precision shown. The eight-unit maximum
was 160.78 ms. In a [single-worker repeat](../evidence/cuts.tsv) the
median was **36.42 ms**, p95 **86.82 ms** and maximum **110.18 ms**.
Actual pre-roll reached 56 units.

A separate run through the public C interface reproduced all 66
settling counts, energies and peaks at the precision recorded. Timing
the public call through its ready-buffer copy gave **47.21 ms median**,
**120.46 ms p95** and **180.95 ms maximum** (`api_ms` in the cut list).
65 of 66 calls finished within 150 ms. The exception was the last cut
in selection 43. A player should allow for scheduling and queue headroom.

The largest difference was −55.18 dBFS peak. Three cuts from selection
58, a 5.1.4 broadcast, account for over 99.99% of pooled error energy.
Longer history still left three nonzero cuts at 64. A stable band grid
allows a useful estimate of noise phase. A prior change of grid can
invalidate it. The result stays **approximate** even for a zero-error cut.

### A long recording without splices

Generate 323,677 consecutive mono sync frames at 30,000/1,001 fps. The
counter wraps from 1,020 to 1 and never resets to zero. The 331,445,248
byte file represents 518,401,083 output frames. A callback open read
2,265,747 bytes for indexing and took 215 ms in one run. The initial
approximate seek to position 518,398,000, including a 1,000-frame
ready read, took **6.56 ms** and ten source reads. A repeat under
concurrent load took 12.89 ms after a 1.36 s open. Indexing and seeking
have different costs.

For context, a separate continuous playback experiment reached EOF
before seeking back. Its exact near-end read hit the cache. Reconstructing
the midpoint at 259,199,989 took 161,841 source reads and 83.32 s.
These are different positions and cache conditions. No speedup ratio
is inferred.

## Repeat the probes

Build the library and [generate tables](build.md) in the default
locations. The measurement programs below are development tools. They
write text to standard output and never open an audio device.

```sh
for probe in seek long_seek motion check_slot
do
  c++ -std=c++20 -O2 -Iinclude -Icli -Isrc "tools/$probe.cpp" build/libac4.a -o "build/$probe"
done
build/check_slot
build/seek programme.mp4 .build 0 0 0
build/motion scene.ac4 capture12.f32 capture16.f32
python3 spectral-tests/long_stream.py --continuous
build/long_seek .build/three-hours-continuous.ac4
```

- [seek.cpp](../tools/seek.cpp) accepts an input, table directory,
  presentation index, render width and numeric C flags. Extract TS
  payloads first using the PID and edge policy in the selection list.
  It times `vac4_seek_fast`, then reads and compares all 4,096 frames.
  It also checks that an exact reread after the sweep is unchanged.
  The public call includes copying into the ready window. Timing will
  vary from the internal preparation measurements above.
- [long_seek.cpp](../tools/long_seek.cpp) uses a POSIX offset callback
  and the generated continuous recording. Generation requires about
  332 MB of free space and refuses to overwrite a previous run.
- [motion.cpp](../tools/motion.cpp) expects the
  [three matching inputs](../evidence/motion-inputs.tsv) and their
  specific speaker assignments. The captures are interleaved float32
  at 48 kHz. A different trajectory requires different lane choices.
- [check_slot.cpp](../tools/check_slot.cpp) measures coherent subband
  copies with real and imaginary basis impulses. Compare the
  [slot calculation](../evidence/slots.txt) with the
  [rotation derivation](PROVENANCE.md#why-the-first-difference-can-peak-on-a-slot-grid).
