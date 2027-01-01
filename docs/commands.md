# Using ac4

All commands operate on local files. `info` and `extract` work without
numeric tables. Use `ac4 --help` for the accepted switches. Level
controls take signed decimal dB values. Other numeric arguments are
nonnegative decimal integers. Exit status 0 means success,
1 means processing failed and 2 means a usage error.

For a single sync stream or clear MP4, `info` reads packets by offset.
Playback and verification switch to the same kind of reader above
256 MiB. This keeps unrelated video and padding out of memory. Keep
the file unchanged while the command is running. Paired descriptions
and joined streams still require complete inputs within the memory limits.

## Find the programme

```sh
ac4 info programme.mp4
ac4 info programme.mp4 --json
ac4 info capture.ts --edges
ac4 info capture.ts --pid 4009 --edges --json
ac4 info broadcast.m2ts --json
ac4 info broadcast.m2ts --program 42 --language eng --json
```

A transport scan accepts 188-byte packets, 192-byte M2TS with a
four-byte prefix, and 204-byte packets with 16 parity bytes. The
decoder ignores timestamps in the prefix and does no parity repair.
The CLI scans regular captures up to 64 GiB using a 256 KiB buffer.
Keep the input unchanged while it works. A programme lookup may read
the capture twice, then make a third pass to extract the chosen PID.
Selected audio must fit in 256 MiB and one million sync frames.

- **Start with `ac4 info`.** `candidate_pids` lists clear private streams
  with an AC-4 sync prefix. `services` maps programme numbers to PIDs from
  current, CRC-checked association and programme map tables (PAT and PMT).
  Each entry reports the PMT PID, AC-4 descriptor and registration
  markers, whether the scan saw a clear sync prefix, and any ISO 639
  language codes with numeric audio types.
- **Choose `--program N`** when exactly one matching PID has a clear
  prefix. Add `--language eng` to narrow the choice using the PMT's
  three-letter code. This selects a PID. To choose a presentation within
  that PID, inspect its groups and use `--index` or `--id` for playback.
  The selected report includes the matching `service`.
- **Choose `--pid N`** directly when programme tables are absent,
  inconsistent or ambiguous. A scan reports `pat_complete`, `psi_errors`
  and `mapping_changed`. A change in the programme mapping disables
  automatic selection. Check for PID reuse before extracting. Both
  selection paths validate the actual PES and sync frames.
- **Use `--edges`** for an incomplete capture. This permits a partial head
  or tail and drops dependent units before the earliest independent
  frame. A selected stream reports trim counts on standard error and
  in JSON. Interior damage in that stream still fails.

For a selected stream the inspector scans headers throughout the input.
Use the JSON keys below to separate track facts from frame-local facts.

| Scope | Fields to read |
|---|---|
| Input | `container`, `pid`, `protection`, `crc_verified_frames`, `sync_flag_conflicts` |
| Time | `base_hz`, `frame_rate`, `rate_index`, `frames`, `independent_frames`, `coded_samples`, `clock_change`, `counter_discontinuities` |
| Selected transport | `packet_size`, `head_bytes`, `tail_bytes`, `pes_packets`, `duplicate_packets`, `skipped_frames`, `pes_fragments` |
| MP4 | `dac4_version`, `descriptions`, `edits`, `edited_base_samples` |
| `presentations[]` | `index`, `id`, `version`, `enabled`, `groups`, `factor`, `fraction`, `multi_pid`, `pre_virtualized`, `alternative`, `active_columns`, `loudness`, `drc` |
| `groups[]` | `language`, `language_fragment`, `classifier`, `object_metadata_stream`, `audio` |
| `audio[]` | `kind`, `substream`, `sample_multiplier`, `bitrate_index`, channel mode and presence or object count, downmix and bass signalling |

The metadata snapshot is from `metadata_frame` 0. Rates describe that
frame when the clock changes. A fragmented language label may continue
in subsequent frames. A presentation can share groups with another.
Resolve its group indices before attributing a language or object count.
For a channel presentation, `active_columns` lists the zero-based native
columns to route, in the [C interface order](integration.md#speaker-order).
It is null when the native layout is unresolved or requires an object render.
The WAV writer can reorder the columns. Check `presence` for individual
immersive elements.

Loudness values are signalled data. Integrated, speech, short-term and
momentary levels use LKFS, range uses LU, true peak uses dBTP and
dialnorm uses dB. DRC reports presence and, where signalled, the mode count.
A missing or null value is unknown. It does not mean zero. A clear MP4
has no sync-frame CRC wrapper. On raw input the CRC count tells how
many frames had protection. Inspection does not prove decodability.

## Extract, check or write

```sh
ac4 extract capture.ts audio.ac4 --pid 258 --edges
ac4 extract broadcast.m2ts english.ac4 --program 42 --language eng
ac4 verify programme.mp4 --index 1
ac4 decode programme.mp4 native.wav --index 1
ac4 render programme.mp4 fold.wav --layout stereo
ac4 render objects.ac4 room.wav --layout 7.1.4 --fade linear-power
ac4 decode programme.mp4 preview.wav --start 480000 --count 96000 --fast
```

- Use a zero-based `--index` or a signalled `--id`. The default is
  index zero. An ID may be absent. Use `--join RAW` for a synchronized
  companion elementary stream. `--core` requests a supported core path.
- `decode` keeps a channel presentation's speakers. `render` folds a
  channel presentation to stereo or maps an object presentation to
  5.1, 7.1.4 or 9.1.6. `--group N` selects an object group directly.
  `--target N` selects an alternative rendering target when available.
- `--start` and `--count` use output sample frames. The preview above
  covers 10–12 seconds at 48 kHz. Exact is the default. `--fast` prints
  `approximate` and the actual settling count. `--preroll N` changes the
  minimum history, measured in coded units.
- Use a new output path. WAV is interleaved float32 with an extensible
  header. It preserves overshoot. See [speaker order](integration.md#speaker-order).
  Reduce `--count` when the result would exceed RIFF's 32-bit size.
- `verify` decodes to the end, checks finite samples and reports
  duration, layout width, sample rate, concealment, peak and RMS. It
  rereads three windows byte for byte and checks short reads and EOF.
  It writes no PCM. It accepts the same selection and layout choices.

## Set levels and playback preferences

```sh
ac4 render programme.mp4 stereo.wav --layout stereo --stereo-method left-right
ac4 decode programme.mp4 quiet.wav --target-db -28.5 --drc --headphones
ac4 verify capture.ts --program 42 --language eng --enhance-db 3 --seek-points 6
ac4 render objects.ac4 room.wav --layout 7.1.4 --dialogue-db 3 --associated-db -6
```

Level processing is off by default. Apply these switches to a complete
presentation with `decode`, `render` or `verify`. A positive dialogue
request can be capped by the stream. Some presentations carry no
matching controls, and unsupported tools may prevent decoding.

| Switch | Effect |
|---|---|
| `--target-db` | Set the dialogue target between −64 and 0 dB. For a programme signalling −24, a target of −30 halves amplitude on the programme's binary gain scale. |
| `--realtime` | Apply signalled real-time loudness compensation where present. |
| `--enhance-db` | Request 0 to 12 dB of dialogue enhancement, subject to the transmitted settings. |
| `--dialogue-db` | Adjust separately signalled dialogue between −96 and +12 dB. |
| `--associated-db` | Adjust associated audio between −96 and 0 dB. |
| `--drc` | Apply a matching dynamic range control profile to a channel presentation. Add `--headphones` to request a headphone profile. This leaves the speaker count unchanged. |
| `--stereo-method` | With `--layout stereo`, choose `signalled` (default), `left-right`, `matrix` or `weighted-matrix`. |

`verify --seek-points N` saves up to eight decoder states during its
normal pass. It reports `units_decoded`, `points_saved` and `cache_hits`
after comparing the same three exact seeks. The first count includes
replay work. The memory cost depends on the presentation and speaker
layout. Zero disables the additional states.

## When a file needs a decision

| Diagnostic | What to check | Deliberate recovery |
|---|---|---|
| Track flags disagree with the table of contents | Check `sync_flag_conflicts` and the stream's independence flags | `--repair-sync` trusts AC-4 headers |
| Matching stereo description needed | Check that a version 1 stereo description accompanies the version 2 presentation | `--dsi-stereo` on MP4, or `--dsi-from companion.mp4` on raw input |
| Reserved dialogue angle | Confirm that substituting standard dialogue positions is acceptable | `--default-pan` on channel output |

The companion check compares every payload byte in order. A filename or
matching duration is insufficient. None of these options rewrites a source.
Each has a separate [C status code](api.md#status-codes).
