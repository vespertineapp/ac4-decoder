# Integrating a player

A decoder represents a finite source, one presentation and one speaker
order. Start with [the C example](../examples/blocks.c). It reads a raw
stream with offset callbacks, counts every sample frame, primes an
approximate seek and returns to exact mode. The [API reference](api.md)
lists contracts and errors.

## Keep one owner

Open, decode, seek, refill and close on a worker. Serialize calls on
each handle, including queries. Use separate handles for independent
playheads. To change a presentation, open another handle, check its
clock and speakers, prepare at the corresponding time and swap queues
between blocks. Retire the old handle on its worker.

1. Allocate a small pool of interleaved blocks after `vac4_describe`.
   A block of 512 sample frames in 5.1 takes 3,072 floats, or 12 KiB.
2. Have the worker call `vac4_decode_block` and enqueue completed blocks
   with the returned frame count. For two threads, use a bounded
   single-producer, single-consumer queue owned by your application.
3. Let the consumer transfer ready blocks. On underrun, supply silence
   according to the player's clock policy. Keep file access, memory
   management and waits out of the consumer.
4. On a seek, advance a generation counter. Discard queued blocks from
   the old generation and publish new blocks after preparation succeeds.
   An unsuccessful seek must never publish stale samples as the target.

An alternative for a host that can hand off exclusive ownership is
`vac4_prepare` followed by `vac4_read_ready`. Preparation does the work
without advancing. The ready read copies a prepared interval and advances.
For example, prepare 4,096 frames, then request eight blocks of 512.
If the interval is missing, the ready call returns `VAC4_NOT_READY`
and fills the buffer with zeros. Schedule another worker refill.
Neither entry permits a simultaneous call on the same handle.

## Choose a source

Use `vac4_open` for a complete local MP4 or sync stream up to 256 MiB.
It retains a copy and handles supported MP4 edits. Use `vac4_open_reader`
for longer sync streams and `vac4_open_mp4_reader` for a whole clear movie
with its own edits. A callback provides stable byte ranges. Supply a
sample map for demuxed MP4, with offsets to raw payloads in decode order.
Apply the edit list in the host on that path. A transport demuxer can
provide a logical sync stream. The handle needs the final byte length
and random access for its entire lifetime.

Indexing does not synthesize the programme. A later CRC, payload or
source error can still stop a refill. Surface `vac4_status_message`
with the affected sample position. A callback returning a short read
fails the request. Reopen on a changed source.

## Speaker order

Read `vac4_active_columns` and call `vac4_speaker` for each set bit before
wiring the output. Keep the full interleaved stride. See the
[mask example](api.md#query-the-output) for a 5.1.4 carrier. Channel
order is stable during a traversal. Each row below gives native float
order for a common case. A carrier can include silent columns.

| Selection | Columns from left to right |
|---|---|
| Stereo | L R |
| Channel mode 4 | L R C Ls Rs LFE |
| Channel mode 12 | L R C Ls Rs Tfl Tfr Lb Rb Tbl Tbr LFE |
| 5.1 object render | L R C LFE Ls Rs |
| 7.1.4 object render | L R C LFE Ls Rs Lb Rb Tfl Tfr Tbl Tbr |
| 9.1.6 object render | L R C LFE Ls Rs Lb Rb Lw Rw Tfl Tfr Tsl Tsr Tbl Tbr |

Here s, b and w denote side, back and wide. T denotes a top speaker.
Modes 5–10 can add back, wide or top front speakers. Modes 13–14 start
with screen speakers and include wides. In mode 15 both low-frequency
channels precede the other speakers.

The CLI reorders WAV columns by ascending WAVEFORMATEXTENSIBLE speaker
bit when every speaker has a distinct bit. If a position lacks one, it
warns, preserves native order and writes mask zero. Preserve that order
out of band for interchange. Samples are linear float with nominal full
scale 1 and can exceed ±1. Treat peak management as an output decision.

## Seek on the sample clock

Convert time to a 64-bit **output sample frame** index using the rate
from the handle. For instance, 2.5 seconds at 48 kHz is frame 120,000
at any channel count. Avoid rounding the number of video frames and
multiplying by a guessed packet length.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="images/seek-dark.svg">
  <img src="images/seek-light.svg" alt="Exact replay starts from known history. Approximate playback settles from a preceding independent frame.">
</picture>

- **Exact** · Use `vac4_seek` for export, editing and repeatable reads.
  It moves the cursor. A subsequent prepare or worker read may need to
  replay from a snapshot, a splice or the beginning. Time the refill if
  measuring latency.
- **Approximate** · Use `vac4_seek_fast` for preview. It selects an
  earlier independent frame and primes up to 4,096 sample frames. Mark
  the resulting traversal approximate. `settling_frames` counts preceding
  coded units and excludes the target unit. Sparse independent frames
  may increase it beyond the requested minimum. Show the actual count.
- **Return to exact** · Issue `vac4_seek` at the desired position even
  if the approximate cursor is already there. It invalidates that window.
  The worker discards the temporary decoder before the next exact refill.
  A reset returns to zero. Neither operation promotes approximate state
  into the exact snapshot cache.

The [latency measurements](measurements.md#seek-latency-and-error) include
a real recording with a persistent difference after long pre-roll.

## Video timestamps

For an application that timestamps the midpoint of the composition
buffer as recommended by ETSI TS 103 190-1 §6.2.18, schedule the PCM
at that point for the timestamp. On an unedited 25 fps dry channel
stream with 48 kHz output, the point lands **2,310.9375 output samples**
after the nominal start of that packet in the output. Start its PCM
48.145 ms before the timestamp, or buffer video by the equivalent
interval. A common start time for the packet timestamp and its
untrimmed PCM would play the sound late.

For one base-rate audio frame per packet on the dry 48 kHz path, N
is the internal frame length, D is table 188's PCM delay and P/Q is
the output/input ratio. Let C be 128 for conversion and zero for
bypass. The offset from the packet's integer output boundary is

    ((N/2 + D + 384 + 577 + C) × P + (phase × N × P) mod Q) / Q

At 30,000/1,001 fps this is 2,036.409375 output samples at phase
zero, plus 0.6, 0.2, 0.8 or 0.4 at phases 1–4 respectively. Keep
fractional time when mapping to video. The same offset does not
apply to high sampling frequencies, grouped units or separately
timed object controls.

Stageweft returns the requested media interval. Its transport
extractor does not deliver timestamps. Check the application's
timestamp convention and any prior compensation, including MP4
edits, before applying an offset. A raw stream alone cannot establish
the encoder's origin. The 97.5-sample difference in a decoder
comparison is unsuitable as a trim. See the [timing derivation](PROVENANCE.md#video-timestamps-and-the-converter)
and [measured peaks](measurements.md#converter-response-and-delay).

## Swift

Use the `Stageweft` product on one serial worker. `Decoder.Source`
keeps the file or callback alive until the decoder closes. The data
initializer still takes a copy for small, complete inputs. Failed
operations throw `DecoderError` with a code and readable description.

```swift
import Foundation
import Stageweft

func excerpt(_ file: URL, tables: URL, id: UInt32) throws -> [Float] {
    let source = try Decoder.Source(file: file, container: .mp4)
    let tracks = try Decoder.presentations(in: source)
    guard tracks.contains(where: { $0.enabled && $0.id == id }) else { return [] }
    var playback = Decoder.Playback()
    playback.seekPoints = 4
    playback.targetDB = -24
    let decoder = try Decoder(source: source, tables: tables, selection: .id(id),
                              playback: playback)
    try decoder.seek(to: decoder.frames / 2)
    var samples = [Float](repeating: 0, count: 512 * decoder.channels)
    let frames = try decoder.read(into: &samples)
    return Array(samples.prefix(frames * decoder.channels))
}
```

For a raw stream use `.sync`. For a speaker render choose a matching
presentation and `layout: .sevenOneFour` or `.nineOneSix`. Use
`decoder.speakers` and `decoder.activeColumnMask` for routing.
`decoder.progress` exposes the cursor and [replay counters](api.md#replay-accounting).

The callback initializer accepts a stable size and a closure that reads
into the supplied buffer at an absolute offset. It retries positive short
reads and rejects zero, negative or oversized returns. Set `readAhead` to
coalesce small requests (up to 1 MiB). The file initializer uses 64 KiB.
The `cancelled` closure is checked on cache access and between retries.
A cancellation fails that read. The worker can retry after cancellation
clears. A callback doing blocking I/O must implement its own cancellation.

`prepare(frames:)` and `readReady(into:)` split preparation from copying.
The Swift ready read returns nil for an underrun and zero at EOF. Keep
Swift ownership work on the worker and use the C transfer on a real-time
thread. `seekFast(to:)` opts into an approximate preview. Always use
`seek(to:)` before resuming exact playback or export.
