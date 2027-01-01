# Limits and open questions

A readable header establishes structure. Successful decoding, a numerical
comparison, a listening test and formal conformance each establish
different things. The [measurements](measurements.md) cover a finite
set of programmes. Nobody has listened to the output yet. There is no
conformance certificate.

## Input and output bounds

| Boundary | Behaviour |
|---|---|
| File input | Memory open, paired descriptions and joined CLI inputs use a 256 MiB limit. Single-file CLI playback uses a seekable reader above this size. Up to 1,400,000 sync units for reader playback and one million for a full CLI inspection. |
| Syntax | Up to 16,777,215 bytes per raw unit, 512 presentations or groups, 4,096 substreams and 16,384 routing entries. Nested structures have additional bounds. |
| MP4 | One local clear AC-4 track, conventional or fragmented, up to one million track samples. Conventional tracks support 4-, 8- and 16-bit compact sizes. Whole-file callbacks accept up to 64 MiB per `moov` or `moof` body and 256 MiB across these bodies, independent of media size. No encrypted samples, external data references, composition offsets, speed changes or general track assembly. |
| MPEG-TS | Stable captures up to 64 GiB, using a 256 KiB read buffer. Select a PID or a programme with optional language from 188-, 192- or 204-byte packets. At most 16,384 service rows, 65,536 language entries and 256 MiB or one million sync frames of selected audio. No clock recovery, decryption, parity repair or live capture. |
| Playback | A finite, stable, seekable input. One selected output format per handle. The worker can allocate and perform I/O. One rolling checkpoint and up to eight optional exact snapshots per handle. Memory per snapshot depends on the stream. At most 43,752 bytes for the additional sync and splice lookup on a reader with 32-bit indices. No deadline guarantee. |
| WAV | Little-endian float32. Frame count is bounded by the RIFF size field. Wider speaker maps may need separate layout information. No RF64 or device output. |

All handles in one process share at most three immutable conversion
banks. Their coefficients occupy 2,131,968 bytes if all three are
used (256 doubles for each of 15 + 25 + 1,001 phases). Each active
converter keeps 256 input floats per channel in its own state. The
number of snapshots is bounded independently of playback length.
The packet index still grows with the number of units.

## What can change the result

- **Presentation syntax.** Bitstream versions 0–2 and presentation
  versions are distinct. Some version 2 presentations have a usable
  companion stereo description. The explicit override is narrowly
  checked. Unknown routing and ambiguous descriptions remain unsupported.
- **Capture damage.** Edge trimming can omit incomplete PES fragments
  and dependent frames. It cannot recover the missing history. Prefer a
  complete independent start. A strict decode can fail after a good open.
- **Timing.** Edits, splice resets and an ordinary independent frame
  have different semantics. Fast seek can leave an audible difference.
  Its error depends on earlier noise and envelope history. Use exact replay
  for a final export. No extra synthesis tail is appended at EOF.
- **Channel tools.** The [player options](api.md#playback-controls) select a native
  channel presentation, stereo fold or speaker render. DRC and stereo
  folding require channel audio. The headphone DRC profile applies gain
  without virtualizing the speakers.
  DRC mode signalling in the inspector does not imply an active profile.
  The stereo command uses the signalled preference when supported.
  Dialogue defaults for reserved angles are a recovery choice.
- **Object tools.** Direct objects, beds and A-JOC have tested paths.
  The 9.1.6 geometry is local. The moving comparison isolates one trajectory.
  It cannot validate an arbitrary scene, all alternative targets, room
  acoustics, individualized headphones or a perceptual match.
- **Less common combinations.** Tests cover individual speech coding
  operations and reject undefined arithmetic intervals. General speech
  interoperability remains unverified. High sampling frequencies, frame
  multipliers, fractional groups, mixed substreams, height layouts and
  core paths have varying synthetic coverage. A valid combination can
  still return `VAC4_UNSUPPORTED`. Combined high sampling frequency and
  multiplied presentations are outside the supported path.

## What remains uncertain

The [interpretation record](PROVENANCE.md) gives the reasons for choices
where the publications disagree, including complex prediction, A-SPX
power averaging, noise history, companding scale, QMF phase and speaker
ramp timing. Those choices need independent vectors. The comparison
above 21 kHz is consistent with a conversion-stage difference. It cannot
locate a filter inside another decoder.

The recording checks concern the tested machine and build. Floating-point
contraction, math libraries and processor architectures may change the last
bits. Keep a local exact baseline when evaluating a port.
