# Stageweft

Stageweft is Vespertine’s independent AC-4 decoder and speaker renderer. Find the right language
in a broadcast, save a channel mix as float WAV, or follow a moving sound
from the centre speaker to the ceiling. By the developer of
[Vespertine](https://vespertineapp.com), the free Mac music player.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/path-dark.svg">
  <img src="docs/images/path-light.svg" alt="Packets become a presentation, then channel or object signals, then timed PCM for the speakers.">
</picture>

<p align="center">
  <strong>C11 interface · C++20 engine · Swift package · ac4 command line</strong><br>
  <a href="docs/commands.md">Commands</a> ·
  <a href="docs/tour.md">How it works</a> ·
  <a href="docs/integration.md">Player guide</a> ·
  <a href="docs/api.md">C API</a> ·
  <a href="docs/measurements.md">Measurements</a> ·
  <a href="docs/limits.md">Limits</a>
</p>

## Try it in a minute

Use CMake 3.20+, a C++20 compiler, Python 3.10+ and Poppler's
`pdftotext`. Run these commands from the project directory.

```sh
python3 tools/books.py --fetch
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DAC4_TABLES="$PWD/.build"
cmake --build build -j 4
build/ac4 info programme.mp4
build/ac4 decode programme.mp4 mix.wav
```

The generator retrieves four pinned ETSI files and checks their SHA-256
digests. The standard supplies numerical data for codebooks and filters.
Rights to redistribute that data are uncertain, so each build uses a
locally generated copy. Already have the publications? Use
`python3 tools/books.py --offline /path/to/publications` in place of
the fetch command. [Build and install instructions](docs/build.md)
include an offline build for inspection and tests.

```sh
build/ac4 info programme.mp4 --json
build/ac4 verify programme.mp4 --index 1
build/ac4 render objects.ac4 room.wav --layout 7.1.4
build/ac4 info broadcast.ts --edges
build/ac4 extract broadcast.ts audio.ac4 --pid 258 --edges
build/ac4 verify broadcast.m2ts --program 42 --language eng --seek-points 6
build/ac4 decode programme.mp4 dialogue.wav --enhance-db 3 --target-db -24
```

Choose the presentation and PID reported for your file. `info` shows
languages, speaker layouts, objects, clock, protection, loudness and
dynamic range control. `verify` decodes through the end and checks three
seeks without writing audio. WAV files preserve peaks above full scale.
Use a new output path. No command opens an audio device.

## Inside a player

A [Swift source or C reader](docs/integration.md) can open a long recording
without keeping its media in memory. Inspect the first table of contents
without codebooks. Choose a presentation by ID to follow it when the
stream changes the order of its languages. Prepare audio on a worker
and route the active columns by speaker name.

- **Playback controls** include signalled stereo, two matrix folds, speaker
  or headphone compression, a loudness target and separate dialogue and
  associated audio adjustments. [Supported combinations](docs/commands.md)
  depend on the stream. Level processing is off by default.
- **Exact seeking** can remember up to eight decoder states during playback.
  A saved state includes filter and resampler history. Preview seeks
  never supply that history to an exact read. See [what a jump costs](docs/measurements.md#cold-seeks-on-recordings)
  on recordings and generated streams.
- **Vespertine source builds** can use Stageweft beside the existing
  playback and HDMI paths. See the [Mac setup guide](https://github.com/vespertineapp/Vespertine/blob/main/docs/DEVELOPMENT.md#stageweft).
  Existing Swift clients can still import `VespertineAC4`.

The [transform and filterbank benchmark](docs/dsp.md) measured a
1.75×–2.21× speedup across four lengths on one Linux host. The six-channel
IMDCT arrays for a 2,048-sample transform fell from 1,062,912 to 295,808
bytes. These figures isolate two kernels using generated input.

## What it plays

| Area | Decoder paths | Checked on recordings |
|---|---|---|
| Containers | AC-4 sync streams, clear MP4 including fragments, MPEG-TS by PID or programme and language | 47 MP4, 2 raw and 24 transport selections |
| Channels | Mono, stereo, surround, wide and height modes. Stereo fold-down | 23 stereo, 39 six-channel and 6 twelve-column presentations, including 5.1.4 with silent rears |
| Objects | Direct objects, beds and A-JOC to 5.1, 7.1.4 or 9.1.6 speakers | 5 presentations rendered to 7.1.4, plus an isolated move in two rooms |
| Frame rate | All 14 header rate indices, including fractional clocks and 2,048-sample frames | 23.4375, 25, 29.97 and 50 fps at 48 kHz |
| Access | Exact replay, or approximate pre-roll from an independent frame | 219 exact rereads and 66 preview positions across ten pre-roll lengths |

A carrier can have more columns than active speakers. Query
[`vac4_speaker`](docs/api.md#query-the-output) before routing channels.
See [coverage and limits](docs/limits.md) for uncommon combinations,
high sample rates and explicit recovery choices.

## How close is it?

In the [original recording checks](docs/measurements.md), **73 selections from 50 files** reproduced the exact-mode baseline byte
for byte, across 6.53 GB of interleaved float samples. That checks
repeatability. A separate black-box comparison used 28 excerpts,
13 distinct after matching both sides by digest.

- **Below 20 kHz**, the aligned error on eight converted surround pairs
  was −115.05 to −99.31 dB relative to total reference power. Above
  21 kHz the levels diverge. At 22.125 kHz the reference is about
  1.73 dB lower. That slope disappears in a native-clock control.
  See the [converter measurements](docs/measurements.md#converter-response-and-delay)
  and [video timestamp guidance](docs/integration.md#video-timestamps).
- **During one move**, the published linear gain ramp gives −11.77 dB
  error on the two changing speakers. The optional `--fade linear-power`
  gives −121.43 dB on that interval. Linear gain remains the default.
- **For preview**, `--fast` requests eight settling units by default
  and reports the actual count. The C call took 47 ms median and
  120 ms at the 95th percentile after indexing. One of 66 calls took
  181 ms. The worst cut had −33.47 dB error relative to its signal. Use exact mode for
  export.

Nobody has listened to this output yet. There is no conformance
certificate. [Methods, results and reproduction tools](docs/measurements.md)
show what each comparison measures and where it stops.

## Read the implementation

Start with [one frame from file to speakers](docs/tour.md). The
[interpretation record](docs/PROVENANCE.md) follows the ETSI editions
clause by clause and derives the decisions where equations disagree.
For a player, [the C example](examples/blocks.c) reads from a seekable
source with bounded output storage. [The Swift wrapper](swift/Sources/Decoder.swift)
uses the same decoder.

[Contribute](CONTRIBUTING.md) · [Report a security problem](SECURITY.md) ·
[Changes](CHANGELOG.md) · [Citation](CITATION.cff)

See also [Bedhold](https://github.com/vespertineapp/bedhold), which keeps
object audio playing on the channel bed when its position data is damaged.

## Licence and rights

Alexander Szeremeta (Vespertine) · [GPL-3.0-or-later](LICENSE)

This project is independent of Dolby. Dolby and AC-4 are trademarks of
Dolby Laboratories. Implementing a published standard does not grant
patent rights. Check your own position before using or distributing the
software.
