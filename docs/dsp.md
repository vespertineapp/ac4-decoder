# Filterbank and transform checks

The inverse modified discrete cosine transform (IMDCT) runs on each coded
channel. For ordinary-rate channel PCM the quadrature mirror filterbank
(QMF) follows it. The same kernels serve object decoding. This experiment
isolates those stages from parsing, entropy decoding, A-SPX, mixing, object
rendering and resampling. It uses a synthetic filter and generated numbers.
No publication, recording or external decoder is required.

## What changed

- The IMDCT uses the same positive-exponent FFT and window definitions as
  before. The pre-rotation now writes in mixed-radix order. For each FFT
  length, the odd factor is 1, 3 or 15. A 15-point group uses three
  5-point transforms followed by five 3-point transforms. The remaining
  passes merge adjacent groups in place. Unfolding directly into the
  overlap eliminates the doubled time buffer.
- Channels and seek checkpoints share read-only plans. Plans are built
  once on demand during construction, keyed by rate multiplier, base
  length and window index. Equal FFT lengths at two multipliers can have
  different windows. Each channel retains its own overlap and work buffer.
- Both QMF histories now use ten circular rows. The FFT handles real and
  imaginary components separately so a compiler can vectorize independent
  butterflies. The fixed phases are shared. With no subband tools, each
  pending slot is consumed and then filled with the next analysis result.
  A frame of delayed real samples replaces the full complex scratch frame.

The derivations and edition references are in
[the interpretation record](PROVENANCE.md#analysis-alignment-and-synthesis),
including Part I clauses 5.5–5.7 and 6.2.7. These changes preserve filter
definitions, the order of tap accumulation, and the lag.

## Memory

For six channels with a 2,048-sample full transform, IMDCT array payloads
drop from **1,062,912 to 295,808 bytes**. A further seek checkpoint requires
196,608 bytes for those six channels. This counts array elements, excluding
vector capacity, allocator overhead, metadata and all other decoder stages.

- The five lengths sum to 3,968. Each old channel used 24 bytes per
  planned sample for coefficients and 40 bytes per full-length sample
  for mutable storage.
- The shared plan adds one 16-bit permutation entry per two samples, so
  the set takes 99,200 bytes. The two mutable arrays use 16 bytes per
  full-length sample per channel. If every supported size and multiplier
  is used, the process retains at most 45 plans with 1,866,200 bytes of
  coefficient and permutation elements in total.

## Repeat the comparison

From the project root on a little-endian host, compile both versions
with identical flags. The shell below uses a fresh directory under
`build` for the baseline. Keep the binary comparison streams local.

```sh
mkdir -p build
work=$(mktemp -d build/dsp.XXXXXX)
git archive 85ef755 include src | tar -x -C "$work"
for source in "$work" .; do
    name=before
    if [ "$source" = . ]; then name=after; fi
    c++ -std=c++20 -O3 -DNDEBUG -I"$source/include" tools/dsp.cpp \
        "$source/src/qmf.cpp" "$source/src/synthesis.cpp" -o "$work/$name"
    "$work/$name" --binary > "$work/$name.raw"
    "$work/$name"
done
cmp "$work/before.raw" "$work/after.raw"
```

The binary check covers every pair of block lengths within each legal
rate family, signed zeros, 512 successive analysis and synthesis slots,
and eleven in-place frames for each of the eight QMF lengths. On x86-64
Linux, GCC 14.2 and Clang 17 each matched all **7,881,088 bytes** against
the earlier build with the flags above. The SHA-256 of that stream was
`59431c700db1a2e3f3fe9e0d4655854b0033e13149c614fdf7a9ff55b0007f2a`.

Processor features, contraction and math libraries can affect the last
bits. Repeating the comparison with `-march=native` on an AMD EPYC 9V74
gave byte equality between revisions with Clang. With GCC, 146,906 of
985,136 doubles differed, with maximum absolute difference 3.56 × 10⁻¹⁵.
Casting both streams to float32 left 742 differing values, each smaller
than 5.61 × 10⁻¹⁵ in magnitude. The check does not cover real recordings
or other platforms.

The offline core suite separately checks every QMF input phase and output
band against direct complex sums with distinct taps, including history
expiry. Peak absolute error was 3.94 × 10⁻¹⁴. The IMDCT basis and window
test peaked at 3.42 × 10⁻¹². Split and combined processing, reset, parallel
channel creation and a fork of nonempty overlap history are also checked.

## Timing

The tool prints the median process CPU time per sample across nine batches
of about 262,144 samples per test, after construction. The guard sum keeps
an output sample from each iteration. It is independent of the binary
comparison. Times are specific to the machine and build. They do not
predict an audio deadline or full-file throughput.

On the same Linux host using GCC 14.2 with the portable flags above, seven
runs of each binary were interleaved on one logical CPU. The table gives
the median of the seven reported medians, in nanoseconds per sample. Each
pair shows the baseline first and the new code second. The combined test
feeds the IMDCT result through the dry QMF path in place.

| Length | IMDCT | QMF | Combined | Combined speedup |
|---:|---:|---:|---:|---:|
| 384 | 19.39 → 13.05 | 76.39 → 39.46 | 95.59 → 49.50 | 1.93× |
| 1,536 | 19.74 → 15.50 | 73.95 → 34.29 | 97.96 → 52.83 | 1.85× |
| 1,920 | 23.52 → 15.79 | 72.93 → 35.96 | 94.98 → 54.43 | 1.75× |
| 2,048 | 19.95 → 13.37 | 78.88 → 34.22 | 104.81 → 47.47 | 2.21× |

The host was shared. For example, the seven combined 2,048-point medians
ranged from 91.19 to 276.15 ns before and 34.52 to 54.19 ns after.
