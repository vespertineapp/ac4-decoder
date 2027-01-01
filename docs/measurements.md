# What the comparisons show

Three questions need three different controls. Exact replay is checked
against continuous decoding. An approximate cut is compared with the same
samples reached from the beginning. A cross-decoder comparison requires
a known speaker order, clock and level.

The cross-decoder comparisons use an existing decoder as a black box.
No reference code, media or PCM is included.
All results are numerical. There has been no listening test.

## Stageweft offline checks

The [offline test build](build.md#inspect-without-tables) generates
test signals, a fixed-width alphabet and a simplified filter. These
measurements exercise scheduling, routing and DSP. A separate run with
the ETSI data is needed to test ordinary AC-4 recordings.

| Check | Input and prediction | Result on Linux |
|---|---|---|
| [Exact seeks](../tests/offline/player.cpp) | After playing 42 units of 2,048 samples, request 32 samples ending at units 36, 30, 24, 18, 12 and 6. | With the ordinary checkpoint, 126 units replayed. With six learned states, zero units replayed and no source reads. Both matched every sample. |
| [MP4 offsets](../tests/controls.py) | Put a 4 GiB hole in the media box before the audio, move the sample table with it and retain a 73-sample trim. | JSON, verification and both seeked WAV exports matched the small file byte for byte. The 4,096 exported mono samples also matched the raw stream. |
| [Controls](../tests/controls.py) | Select speaker and headphone profiles in turn for the same programme. Test a separate stream with a 6 dB dialogue limit. | The selected DRC mode halved amplitude. Requests for 6 and 12 dB of enhancement produced identical output at the limit. |
| [Synthesis kernels](dsp.md) | Compare pre-change and current transforms on a deterministic sequence. | 7,881,088 bytes matched on each portable compiler build. See the kernel notes for flags, rounding and CPU timings. |

The seek example deliberately hits saved boundaries. Arbitrary positions
still need replay from the nearest usable state. The same test suite
compares 35 pseudorandom cuts on each of two clocks with continuous
playback, including the final short read when a cut reaches EOF.

## Stageweft checks with ETSI data

On x86-64 Linux the [pinned editions](build.md#generate-the-numeric-data)
yielded 282 arrays. All 13 CTest groups passed in release mode, including
153 synthesis cases. The instrumented runs covered the same groups with
AddressSanitizer and UndefinedBehaviorSanitizer. The playback tests repeated
the seek, MP4 and control checks above using the published codebooks and
filters. All nine Swift tests passed with each set of player signals.

Vespertine's `ajoc-move.ac4` test signal carries eight A-JOC objects and
a separate LFE. Its SHA-256 is
`2cfbc27fa8f4a5912ecc5088358caff10b5e03580c43b7ce0a20fb9115f261d6`.
After the [full build](build.md#test-the-signal-path), run these commands
with Vespertine checked out beside this repository.

```sh
scene=../Vespertine/Packages/VespertineKit/Tests/VespertineAudioTests/Fixtures/Formats/ajoc-move.ac4
for room in 5.1 7.1.4 9.1.6; do
  for fade in linear-gain linear-power; do
    build/ac4 verify "$scene" --id 0 --layout "$room" --fade "$fade" --seek-points 6
  done
done
VESPERTINE_STAGEWEFT_TABLES="$PWD/.build" python3 ../Vespertine/scripts/check-stageweft.py
```

Each of the six renders produced 30,720 frames at 48 kHz with zero
concealment. The C reader's 997-frame blocks matched the WAV bytes after
matching speakers by role. A 997-frame cut starting at 15,300 also matched
continuous playback. In both height layouts the top back right feed
began at sample 15,360. The twelve common feeds agreed sample for sample.

These are linear RMS levels in 2,048-sample windows with `linear-gain`.
They use the unscaled float output.

| First sample | Centre | Top back right |
|---:|---:|---:|
| 8,192 | 0.04246 | 0 |
| 14,336 | 0.03467 | 0.01732 |
| 20,480 | 0 | 0.04246 |

The portable Vespertine check reads the player's planar output in both
height layouts. It checks speaker order, level ranges, silent feeds,
move onset and the seek across the transition. This check ends at the
worker output, before Core Audio or any playback device.

The same scene also travelled through generated containers. Two PIDs
carried the sync frames with and without CRCs in 188-, 192- and 204-byte
packets. All 18 full renders matched the raw render in the corresponding
room. A continuity gap stopped the affected PID while the other remained
playable. In both height layouts, conventional and fragmented MP4s and
a sparse MP4 with 64-bit chunk offsets matched the raw scene. A 21,801-frame
edit starting at sample 437 matched the corresponding slice. These are
comparisons between input paths of the same decoder.

The recording comparisons below are the original project's baseline.
The exact output check was repeated with Stageweft on arm64 macOS: all 73
selections matched, none were missing or concealed, and all 219 seek
windows were exact. The pair comparisons have not been repeated.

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

## Converter response and delay

The 25 fps output preserves the amplitude of a 22,125 Hz tone to
0.000012 dB in this test. The [earlier comparison](#one-response-across-programmes)
found a 1.73 dB difference there. The measured converter is flatter at
that frequency. Neither that difference nor the 97.5-sample relative
lag establishes absolute sync or another decoder's filter. The paired
measurement covers 25 fps and one native control. **There is no paired
29.97 fps result.** At that rate 22,125 Hz already lies in this
converter's transition band.

At 48 kHz output there are three nonidentity ratios. These measurements
cover every phase, with an 8,192-point frequency grid per phase. The
passband extends to 92% of the smaller Nyquist frequency. Ripple is
peak to peak. The phase and group delay columns give the largest
absolute deviations from a delay of 128 input samples in that band.

| Output/input | Input Hz | Passband edge Hz | Ripple dB | Phase error rad | Delay error, input samples | Gain at 22,125 Hz, dB |
|---|---:|---:|---:|---:|---:|---:|
| 15/16 | 51,200 | 22,080 | 0.00004484 | 1.19 × 10⁻⁷ | 0.0000143 | −0.000011 |
| 25/24 | 46,080 | 21,196.8 | 0.00004648 | 2.94 × 10⁻⁷ | 0.0000395 | −6.252 |
| 1,001/960 | 46,033.966 | 21,175.6 | 0.00004668 | 2.98 × 10⁻⁷ | 0.0000398 | −7.073 |

For 15/16 the highest response from 24,000 to 25,600 Hz, sampled
every 6.25 Hz, was **−111.19 dB**. For the two upward conversions
there is no input band beyond the output Nyquist frequency.
The combined power in images and other noncarrier lines for a
passband tone peaked at −132.66 dBc for 25/24 and −132.67 dBc for
1,001/960. For 15/16 it peaked at −137.32 dBc. These are grid
measurements of the float impulse response, with no claim about
extrema between bins or artifacts from other stages.

| Frame rate | Converter delay in output samples | Composition midpoint in output samples at phase zero | Measured peak |
|---|---:|---:|---:|
| 25 | 120 | 2,310.9375 | 2,311 |
| 30,000/1,001 | 133.4667 | 2,036.409375 | 2,036 |
| 30 | 133.3333 | 2,034.375 | 2,034 |
| 23.4375 | 0 | 2,337 | 2,337 |

The midpoint is the timestamp reference recommended in Part I §6.2.18.
The [impulse check](../spectral-tests/resample.cpp) placed it within
half a sample of prediction on all 70 rate and starting phase combinations
on the dry 48 kHz path. See [video timestamps](integration.md#video-timestamps)
before scheduling PCM. The native path copies samples unchanged.
The filter shape, delay and media trims are unchanged.

Run the following at the project root after a release build. The
[response probe](../tools/clock.cpp) works without numeric data.
The midpoint check runs in the synthesis suite with the ETSI data.

```sh
c++ -std=c++20 -O2 -Iinclude tools/clock.cpp build/libac4.a -o build/clock
build/clock
ctest --test-dir build -R synthesis -V
```

[Derivation and measurement method](PROVENANCE.md#video-timestamps-and-the-converter)

## Surrounds at 25 and 29.97 fps

The evidence points to the two encodes and the phase of the decorrelated
signal. The measured A-CPL ramps follow the specified slot counts.
No decoder adjustment was made.

Use [selections](../evidence/selections.tsv) 11–12 for Voices and 23–26
for Silent. Take the first 60 seconds at 48 kHz, zero-pad to twice that
length and retain bins below 3 kHz. Maximize the absolute summed
cross-correlation over all six channels once per pair. Advance the
25 fps output by 276 samples for both programmes. The same-rate pairs
need no shift. Levels below are second over first, with no gain fit.

| Comparison | Left surround correlation | Right surround correlation | Left / right level (dB) |
|---|---:|---:|---:|
| Voices 128 kbps, 25 to 29.97 | 0.9703 | 0.8795 | +0.07 / +0.29 |
| Silent 128 kbps, 25 to 29.97 | 0.6689 | 0.5984 | +0.95 / +0.98 |
| Silent 192 kbps, 25 to 29.97 | 0.9803 | 0.9843 | +0.006 / +0.007 |
| Silent 25 fps, 192 to 128 kbps | 0.5495 | 0.5198 | −1.83 / −0.84 |
| Silent 29.97 fps, 192 to 128 kbps | 0.5437 | 0.5762 | −0.89 / +0.13 |

### Which parameters change

All six streams use channel mode 4. At 128 kbps every frame has
`5_X_codec_mode` 3 (Part I table 97). A-SPX extends the front pair and
centre, starting at QMF band 34. A-CPL mode 2 reconstructs each front
and surround pair from band zero, with decorrelators D0 and D1 and
transient ducking (5.7.7.4 and 5.7.7.6.1). At 192 kbps every frame has
codec mode 1. A-SPX starts at band 32 and includes a separate surround
pair. There is no A-CPL. Both crossovers are above 11 kHz.

Each 128 kbps side carries one parameter set per frame. In Silent the
3,978 frames at 25 fps have 86 left and 87 right steep updates. The
4,768 frames at 29.97 have 75 and 69. All other updates are smooth.
Table 189 and 5.7.7.3 pseudocode 109 give the smooth weight as
`(t + 1) / N` for zero-based slot t. N is the internal frame length
divided by 64, hence 32 or 24. Two sets would split at floor(N/2).
Steep changes take effect at the signalled slot. There is no scaling
by the alternating external sample count.

For both programmes a separate calculation from the preceding and
current endpoints agreed with every applied alpha and beta in bands
0–7 to within 4.5 × 10⁻¹⁶. Both rates buffered one frame of controls.
The last queued set lies beyond the decoded interval. The synthetic
[slot test](../spectral-tests/coupling.cpp) checks both clocks with
one and two sets and a last-slot step.

### Where the difference enters

Write a surround as the sum of a direct term and a decorrelated term
(Part I pseudocodes 116–117). For the input mid signal x and ducked
decorrelator output y driven by 2x, these are √2 (1 − α)x and
−√2 βy/2. In a diagnostic pass retain only the first term at that
sum. Subtract its PCM from the ordinary output to isolate the second.
All four other WAV channels stayed identical.

For Silent the direct terms correlate at **0.9591 / 0.9579** across
rates. The decorrelated terms correlate at **0.3126 / 0.0416**. Their
squared differences account for 91.1% / 96.0% of total surround
difference power, with the direct terms accounting for 7.9% / 5.4%
and the signed cross terms for +1.0% / −1.4%. The level change has
a related cause. Relative to 25 fps total power, the change in twice
the inner product of the two terms is +20.56 / +25.55 percentage
points out of +24.37 / +25.24 total. Voices puts much less energy
into the decorrelated term, 3–16% of surround power across the two
rates versus 36–49% in Silent.

The same filter coefficients need not give the same phase at a given
frequency. Table 198 delays bands 0–6 by seven slots before all-pass
filtering. One slot lasts 1.25 or 1.3903 ms. For a steady 600 Hz cosine
the table 199 response predicts a direct-to-D0 correlation of +0.2740
or −0.5731, respectively. A QMF analysis, filter and synthesis check
over 3,072 slots after discarding 1,024 gave +0.2740 and −0.5731.
This effect requires no time-varying parameters.

The first minute's level difference is concentrated in seconds 54–60.
Before then the left and right differences are +0.13 and −0.21 dB,
rising to +1.40 and +1.43 dB over those six seconds. Across the full
minute the 375–750 Hz band gains +1.53 / +1.84 dB while 1.5–3 kHz
loses 0.40 / 1.08 dB. In the final six seconds of that minute all
150 and 180 parameter intervals per side are smooth. Summing QMF
power in bands 0–6 over those intervals gives cross terms of −35.8%
and −9.9% of surround power at 25 fps, versus −3.9% and +20.4% at
29.97. The QMF bands span different physical frequencies at each rate.

For the 30-second 25 fps reference at 128 kbps the below-3-kHz error
relative to each surround's reference power is −117.6 / −118.1 dB
using the 97.5-sample alignment above. There is no matching independent
29.97 fps reference here. The checks cannot establish absolute accuracy
at that rate, isolate the encoder's contribution or resolve the ducker
state wording in pseudocodes 112–113 independently.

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

## Cold seeks on generated streams

Each timed cut uses a **fresh indexed reader**, with no decoded
units, ready samples or saved states. Open and indexing are outside
the timer. A cold handle can share process-wide transform and
conversion coefficients and the operating system's file cache.
The results include wall-clock delays on a shared arm64 Mac
running Apple Clang 21 release builds. "Before" is `e9adaa3`.

| Stream | Mode | Median before / after (ms) | p95 before / after (ms) | Worst before / after (ms) |
|---|---|---:|---:|---:|
| 29.97 fps mono | Exact | 5,190.04 / 997.40 | 10,548.89 / 1,313.40 | 13,565.20 / 1,349.42 |
| 29.97 fps mono | Preview | 17.07 / 4.01 | 25.83 / 5.92 | 29.93 / 6.27 |
| 25 fps 5.1 | Exact | 5,783.02 / 1,782.45 | 15,543.12 / 4,089.43 | 64,041.11 / 4,177.22 |
| 25 fps 5.1 | Preview | 61.54 / 28.67 | 88.82 / 56.24 | 112.03 / 59.86 |
| Three-hour mono, spliced | Exact | 762.57 / 131.49 | 1,391.38 / 257.72 | 1,445.01 / 297.64 |
| Three-hour mono, spliced | Preview | 9.86 / 10.72 | 24.74 / 14.15 | 40.38 / 23.72 |

The three-hour comparison ran while other builds and tests did. Its preview median **rose by 0.86 ms**. Each
preview settled for exactly eight units and needed 11 or 12 reads.
The p95 and maximum fell. These timings do not guarantee faster
preview on every file.

The unusually long 64-second call is included. Other work on the
host slowed at the same time. How much scheduling contributed is
unknown.

For each mode and file the [script](../tools/cold_seek.py) takes
20 cuts, each 4,096 sample frames. For cut i from 1 to 20, use
w = 100i − (37i mod 51), except w = 2,000 at the end. Start at
floor((length − 4,096) × w / 2,000). The varying offsets exercise
different distances from sync. The median averages ranks 10 and
11. The 95th percentile is rank 19. The [reader probe](../tools/cold_seek.cpp)
times `vac4_seek` plus `vac4_prepare` in exact mode and
`vac4_seek_fast` with a minimum of eight units in preview mode.
It reads the prepared samples and checks for additional I/O after
the timer stops. It runs exact cuts, previews and a continuous pass
in that order, with the baseline build preceding the new build.

Both builds read the same file at the same offsets. For each mode
the raw float bytes, packet reads, decoded units and settling counts
agreed between builds. Each exact window also matched its own
continuous pass byte for byte. No preview state or optional learned
point was available to the timed exact calls.

- **Mono** has 17,982 independent units, about ten minutes at
  30,000/1,001 fps. The counter wraps from 1,020 to 1. Exact cuts
  read 569–17,982 units, previews 11–12. Input SHA-256
  `214cf2a8b2940c177558e22a60d828412d51bef5a992f8dccbe6eb802c61fb18`.
- **5.1** has 4,500 units, three minutes at 25 fps. A sync point
  occurs every 50 units. The generator varies the coupling selector
  over 12 values. Exact cuts read 144–4,500 units, previews 12–60.
  Input SHA-256
  `47d8d2198d9056a61dc1e09261f43610fafae6b88d9a3cd766d9f14b3d4ad5d7`.
- **Three-hour mono** has 270,000 units at 25 fps. It repeats the
  controlled resets of `long_stream.py` every 1,000 units, omitting
  the trailing fill. This exercises a large packet index with a known
  upper bound on replay. Exact calls read 101–1,000 units.
  It cannot predict the cost of an exact jump
  in a three-hour stream without splices. Input SHA-256
  `0c93d20bad83bf3dde64741c7b0107339b3cc5108004e7d4b568ce71dc9181ee`.

Replay still scales with distance to a usable exact state. The
savings on these continuous streams come from doing less work per
unit. No extra independent unit is treated as a reset. See
[discarded output and exact replay](PROVENANCE.md#discarded-output-and-exact-replay)
for the history and memory bounds.

Build `e9adaa3` and the changed tree separately in release mode with
the same compiler. Only the static libraries are needed. From the
changed tree with the numeric data in `.build`, run the following.

```sh
python3 -B tools/cold_seek.py ../before/libac4.a build/libac4.a --verbose
python3 -B tools/cold_seek.py ../before/libac4.a build/libac4.a --hours --verbose
```

Use `--short` for a smoke test with 120 units per stream. The short
run does not reproduce the latency distribution above.

## Cold seeks on recordings

The same cuts and timer on seven local MP4 files, in release builds on
a shared arm64 Mac. The first four are Dolby's channel identification
clips. The songs are commercial releases and are not in this repository.

| Recording | Mode | Median before / after (ms) | p95 before / after (ms) | Worst before / after (ms) |
|---|---|---:|---:|---:|
| Stereo, 25 fps | Exact | 569.98 / 127.48 | 1,082.58 / 226.47 | 1,132.59 / 240.71 |
| Stereo, 25 fps | Preview | 13.92 / 4.62 | 20.82 / 5.93 | 23.49 / 6.01 |
| 5.1, 25 fps | Exact | 1,362.96 / 359.79 | 2,408.37 / 657.86 | 2,650.10 / 692.59 |
| 5.1, 25 fps | Preview | 34.64 / 11.30 | 53.00 / 16.04 | 58.34 / 17.26 |
| 5.1, 29.97 fps | Exact | 1,339.23 / 320.93 | 2,725.01 / 588.13 | 2,744.16 / 636.31 |
| 5.1, 29.97 fps | Preview | 33.30 / 12.04 | 54.44 / 17.55 | 54.46 / 17.75 |
| Headphone stereo, 25 fps | Exact | 593.37 / 134.36 | 1,078.75 / 252.10 | 1,154.95 / 265.93 |
| Headphone stereo, 25 fps | Preview | 14.38 / 4.74 | 20.63 / 6.12 | 20.96 / 6.40 |
| Song 1, 23.4375 fps | Exact | 307.76 / 302.69 | 550.29 / 564.04 | 590.70 / 598.55 |
| Song 1, 23.4375 fps | Preview | 3.09 / 2.93 | 4.38 / 4.52 | 4.42 / 4.70 |
| Song 2, 23.4375 fps | Exact | 419.58 / 425.73 | 788.26 / 773.80 | 835.49 / 843.22 |
| Song 2, 23.4375 fps | Preview | 2.99 / 3.04 | 4.09 / 4.22 | 4.52 / 4.48 |
| Song 3, 23.4375 fps | Exact | 402.35 / 411.34 | 754.99 / 764.07 | 815.43 / 818.74 |
| Song 3, 23.4375 fps | Preview | 3.19 / 3.28 | 4.42 / 4.38 | 4.62 / 4.64 |

All 14 pairs of outputs matched byte for byte, and every exact window
matched continuous playback. At 25 and 29.97 fps the output clock is
converted, and discarded replay no longer pays for that. At 23.4375 fps
there is no conversion to skip, so **the songs did not change**. Jumps
deep into a long uninterrupted track still cost the most. Seven files
on one machine do not predict another library.

```sh
c++ -O2 -std=c++20 -Iinclude tools/cold_seek.cpp build/libac4.a -o cold-seek
./cold-seek recording.mp4 cuts.pcm 20 --mp4         # or --mp4-stereo
```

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
