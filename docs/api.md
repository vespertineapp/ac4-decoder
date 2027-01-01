# C interface

[vespertine_ac4.h](../include/vespertine_ac4.h) is the public interface.
It works from C11 and C++20. All functions use C linkage. Treat the
`VAC4Decoder` handle as opaque. Zero-initialize structures and use named
constants. A handle has one owner at a time.

## Open a selection

```c
VAC4Status vac4_open(const uint8_t *input, size_t bytes, const char *tables,
                     const VAC4Options *options, VAC4Decoder **out);
VAC4Status vac4_open_reader(const VAC4Reader *reader, const char *tables,
                            const VAC4Options *options, VAC4Decoder **out);
VAC4Status vac4_open_mp4_reader(const VAC4Reader *reader, const char *tables,
                                const VAC4Options *options, VAC4Decoder **out);
VAC4Status vac4_open_playback(const VAC4Reader *reader, VAC4Input input,
                              const char *tables, const VAC4Options *options,
                              const VAC4Playback *playback, VAC4Decoder **out);
void vac4_close(VAC4Decoder *decoder);
```

All opens index the source on the worker. The table directory is a
nonempty NUL-terminated path shorter than 4,096 bytes. Pass a valid
`out` address. On success, close the returned handle once on the worker.
Failure leaves `*out` null. Closing null is safe. An open can succeed
before a later packet fails validation.

`vac4_open` copies up to 256 MiB of sync frames or a clear MP4 file, including
its supported edits. The caller can release the bytes on return.
`vac4_open_reader` uses the following members of `VAC4Reader`.

| Field | Contract |
|---|---|
| `context` | Opaque caller state passed back on each call |
| `size` | Stable, nonzero byte length as a 64-bit unsigned integer |
| `read_at(context, offset, dst, count)` | Copy exactly `count` bytes at the absolute byte offset and return that count. A short read fails. |
| `sample_count`, `sample_at` | Leave both zero for sync frames. For demuxed MP4, supply a positive count and a callback returning 1 after writing a 64-bit offset and 32-bit payload size for index 0 through count − 1. Exclude sync wrappers. The caller handles edits. |
| `dac4`, `dac4_bytes` | Optional box body and length together, up to 65,536 bytes. Required for the stereo override on this path. |

The callbacks run synchronously. Keep their state and underlying bytes stable
until close. Do not reenter the handle. Depacketize transport data upstream.
The reader accepts up to 1,400,000 units. See [blocks.c](../examples/blocks.c).

`vac4_open_mp4_reader` takes a whole clear MP4. Set just `context`, `size`
and `read_at`. The decoder interprets sample tables, fragments and edits.
It reads bounded metadata, clock prefixes and the first TOC during open.
Unrelated media bytes can stay on disk.

`vac4_open_playback` adds a processing configuration to either reader.
Choose `VAC4_MP4` for whole files and `VAC4_STREAM` for sync or demuxed
inputs. Null playback options give the dry defaults.

## Inspect before opening

```c
VAC4Status vac4_catalogue(const VAC4Reader *reader, VAC4Input input,
                          VAC4Track *tracks, size_t capacity, size_t *count);
```

No tables are required. The catalogue describes the first TOC only.
It does not validate frame CRCs, later payloads or playback support.
A successful call writes up to `capacity` rows in TOC order and reports
the **total** in `*count`, at most 512. Pass null and zero for a count
only. Failure clears the count when supplied.

Each row gives the index, version, number of groups, declared object
count (excluding separate LFE) and first complete ASCII language tag,
or an empty string. Test `VAC4_HAS_ID` before using `id`. An ID of zero
is valid. Other bits distinguish enabled, multi-PID, pre-virtualized
and alternative presentations, channel, direct and A-JOC components,
associated audio, serialized language fragments and high sample rates.
A presentation can have several component types.

## VAC4Options

A null pointer selects zero defaults. The four fields are
`uint32_t presentation_index`, `uint32_t render_channels`, `uint32_t flags`
and `uint64_t max_pcm_bytes`. The presentation is a zero-based table-of-contents
index. Render width 0 preserves channels. Widths 6, 12 and 16 select speaker
renders for object presentations. A nonzero byte ceiling bounds the entire
decoded length, independently of the bounded working window.

All opens check the selected presentation in the first frame’s table of
contents (TOC). A speaker render requires at least one direct object or
A-JOC group. A channel bed can accompany it. A channel-only selection
returns `VAC4_UNSUPPORTED` at open for any render width, even if the
channel count matches. The TOC distinguishes these cases without reading
audio. Fractional transmissions use the first fragment’s TOC. Assembly,
payload and metadata checks, and changes in later frames can still fail
during preparation or decoding.

By default `presentation_index` selects a TOC position. With
`VAC4_BY_ID` in **playback** flags the same field selects a signalled
ID on each frame, even if its position changes. An absent index or ID
gives `VAC4_RANGE`. A disabled selection, ambiguous enabled ID or
incompatible render gives `VAC4_UNSUPPORTED`. The DSI stereo override
requires selection by index.

Combine flags with bitwise OR.

| Flag | Effect |
|---|---|
| `VAC4_REPAIR_SYNC` | Prefer AC-4 independence bits to conflicting MP4 track flags |
| `VAC4_DSI_STEREO` | Use a matching version 1 stereo description with index and render width zero |
| `VAC4_LINEAR_POWER` | Interpolate squared gains during object movement. Requires a render width. |
| `VAC4_DEFAULT_PAN` | Substitute default positions for reserved dialogue angles in channel mixes |

## Playback controls

Zero-initialize `VAC4Playback`. These flags belong to `playback.flags`,
separate from `options.flags`. Unused fields must stay zero.

| Flag or field | Effect |
|---|---|
| `VAC4_BY_ID` | Follow the signalled presentation ID. |
| `VAC4_STEREO` | Fold channels. Set `stereo_method` to 0 for the signalled choice, 1 for left/right, 2 for matrix or 3 for weighted matrix. |
| `VAC4_LEVEL` | Apply `target_db` between −64 and 0, using signalled dialogue level. |
| `VAC4_REAL_TIME` | Apply real-time loudness correction where signalled. |
| `VAC4_DYNAMICS` | Apply a matching channel compression profile. Add `VAC4_HEADPHONES` for the headphone profile. |
| `VAC4_OBJECT_TARGET` | Select `object_target`, a zero-based target on a speaker render. |
| `enhancement_db` | Request 0 to 12 dB of dialogue enhancement, subject to stream limits. |
| `dialogue_db` | Adjust separate dialogue from −96 to +12 dB. |
| `associated_db` | Adjust associated audio from −96 to 0 dB. |
| `seek_points` | Choose 0–8 additional exact states during ordinary playback. |

Stereo and dynamic compression require channel output. Channel processing
loads the generated `metadata` file. Controls depend on the presentation
and do not extract dialogue from an arbitrary mix. A target of −30 for a
programme signalling −24 halves its amplitude on the binary gain scale.
Output is unclipped. Check downstream headroom after boosting gains.

## Query the output

```c
VAC4Status vac4_describe(const VAC4Decoder *decoder, VAC4Info *info);
VAC4Speaker vac4_speaker(const VAC4Decoder *decoder, uint32_t column);
uint32_t vac4_active_columns(const VAC4Decoder *decoder);
```

`VAC4Info.frames` is the 64-bit number of sample frames on the output clock.
`sample_rate` and `channels` are 32-bit counts. A sample frame contains one
float per channel. Query every zero-based column for its speaker identity.
The speaker function returns `VAC4_UNKNOWN` for a null handle or invalid
column. It names the carrier even when a column is inactive.

Use `vac4_active_columns` before routing. Bit `i` corresponds to zero-based
column `i` in the native interleaved output. A set bit means the layout can
use that column. A null handle returns zero. The query performs no I/O or
allocation. The Swift wrapper exposes the same bits as
`Decoder.activeColumnMask`. The C structures and sample stride are unchanged.

```c
uint32_t active = vac4_active_columns(decoder);
for (uint32_t i = 0; i < info.channels; ++i) {
    if (active & (UINT32_C(1) << i))
        route(i, vac4_speaker(decoder, i));
}
```

This is a snapshot of the selected presentation in the first TOC. It
describes signalling, independent of sample levels. In modes 11–14 the
back, centre and two height pairs can carry encoded silence (Part II,
tables 57–59). A lone top pair carries side heights in the indicated
front or back slots. A channel mix can move that pair or fill a column
from another element. The mask includes possible pan destinations when
the angles depend on payload metadata. A stereo override sets both bits.
An object render sets all target bits, even if an object never reaches
a particular speaker. A later change to the native channel mode or active set stops
preparation with `VAC4_UNSUPPORTED` so a compacted host layout cannot
discard a new speaker. Reopen at a known layout change.

For mode 12 with presence 7 the mask is `0xE7F`. Keep the 12-float stride
and route columns 0–6 and 9–11. Back left and right occupy native columns
7 and 8. In the CLI’s reordered WAV they occupy 4 and 5. Never apply the
native mask directly to reordered samples.

## Prepare and transfer

```c
VAC4Status vac4_prepare(VAC4Decoder *decoder, uint32_t frames);
VAC4Status vac4_read_ready(VAC4Decoder *decoder, float *output,
                           size_t capacity, size_t *frames_read);
VAC4Status vac4_decode_block(VAC4Decoder *decoder, float *output,
                             size_t capacity, size_t *frames_read);
```

- Prepare 1–65,536 sample frames starting at the cursor on a worker.
  Preparation leaves the cursor in place. The internal refill step is at most
  4,096 frames. EOF returns `VAC4_END`.
- Both read functions take a capacity in **floats**, from 1 through 2²⁴, divisible
  by the number of channels. Supply a writable buffer and count pointer.
  The result is interleaved, unclipped, nominal full scale 1. Read the returned
  count in **frames**. A successful short read zeroes the tail. EOF returns
  `VAC4_END`, zero frames and silence.
- `vac4_read_ready` transfers an existing window without reading the source,
  allocating or locking. An unavailable interval returns `VAC4_NOT_READY`
  with silence and no cursor change. The worker convenience call
  `vac4_decode_block` refills as needed. On refill failure it restores the
  starting cursor and clears the valid output buffer.

## Position

```c
VAC4Status vac4_seek(VAC4Decoder *decoder, uint64_t position);
VAC4Status vac4_reset(VAC4Decoder *decoder);
VAC4Status vac4_seek_fast(VAC4Decoder *decoder, uint64_t position,
                          uint32_t preroll, VAC4SeekResult *result);
```

Positions are output sample frames. A position past the end returns
`VAC4_RANGE` and preserves the cursor. Exact seek accepts the end position.
It schedules replay on the next worker read. Reset is exact seek to zero.
Either operation retires any approximate cache from use.

Fast seek runs on the worker. It primes up to 4,096 sample frames without
advancing past the requested position. At the end it positions there and
returns `VAC4_END`. Provide a non-null result. On success,
`result.approximate` is 1 and `result.settling_frames` is the number of
complete coded units preceding the target in the chosen history. Both
fields are 32-bit unsigned. Use `VAC4_DEFAULT_PREROLL` (8) or supply a
minimum. Zero selects the nearest usable independent unit. An earlier
splice or file start may shorten the history. Sparse sync points may
lengthen it. If priming fails, explicitly reposition before retrying.

## Replay accounting

`vac4_progress(decoder, &progress)` reports the output cursor in
`position`, the `approximate` flag, cumulative `units_decoded`
(including previews and replay), `points_saved` and `cache_hits`.
A hit counts a restore from a learned state. A ready PCM read and the
ordinary rolling checkpoint do not count as hits.

The worker spaces snapshots over the coded timeline, before edits, and
learns them only when an exact traversal reaches each boundary. They
retain the previous unit’s PCM, overlap, gain, filter and resampler
history. The memory cost depends on the presentation. A cold exact
seek can still require replay from the start. Reset keeps exact states.

When a jump needs replay, the ordinary checkpoint saves the target
unit and its PCM through the remainder of that internal refill (up
to 4,096 sample frames). A preview leaves the checkpoint intact.
Later exact work can replace it. Replay still checks the intervening
packets and advances the synthesis state, even when it can skip the
last conversion step. See the [timings on generated files](measurements.md#cold-seeks-on-generated-streams).

## Status codes

`const char *vac4_status_message(VAC4Status status)` returns static UTF-8
text. Branch on the enum. The wording may change.

| VAC4Status | Meaning |
|---|---|
| `VAC4_OK`, `VAC4_END` | Success or exhausted source |
| `VAC4_INVALID`, `VAC4_RANGE`, `VAC4_LIMIT` | Bad argument, position or presentation out of range, or bounded resource exceeded |
| `VAC4_TABLES` | Local numeric data missing or unreadable |
| `VAC4_TRUNCATED`, `VAC4_MALFORMED`, `VAC4_UNSUPPORTED` | Short input, inconsistent syntax, or unsupported selection |
| `VAC4_CRC`, `VAC4_SYNC`, `VAC4_CONTAINER` | Checksum, sync word, or container failure |
| `VAC4_MEMORY`, `VAC4_INTERNAL`, `VAC4_IO` | Allocation, unexpected internal error, or reader failure |
| `VAC4_NOT_READY` | Requested samples have not been prepared |
| `VAC4_SYNC_CONFLICT` | MP4 track flags disagree with the TOC. Review `VAC4_REPAIR_SYNC`. |
| `VAC4_STEREO_DESCRIPTION` | A matching stereo description is needed. Review `VAC4_DSI_STEREO`. |
| `VAC4_DIALOGUE_ANGLE` | A reserved angle needs an explicit `VAC4_DEFAULT_PAN` decision. |
