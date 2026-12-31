# Using ac4

All commands operate on local files. `info` and `extract` work without
numeric tables. Use `ac4 --help` for the accepted switches. Numeric
arguments are nonnegative decimal integers. Exit status 0 means success,
1 means processing failed and 2 means a usage error.

## Find the programme

```sh
ac4 info programme.mp4
ac4 info programme.mp4 --json
ac4 info capture.ts --edges
ac4 info capture.ts --pid 4009 --edges --json
```

A transport scan lists candidate packet IDs. Supply a PID to inspect
its payload. `--edges` permits a partial capture head or tail and drops
dependent units before the earliest independent frame. The trim counts
go to standard error. Interior transport damage still fails.

For a selected stream the inspector scans headers throughout the input.
Use the JSON keys below to separate track facts from frame-local facts.

| Scope | Fields to read |
|---|---|
| Input | `container`, `pid`, `protection`, `crc_verified_frames`, `sync_flag_conflicts` |
| Time | `base_hz`, `frame_rate`, `rate_index`, `frames`, `independent_frames`, `coded_samples`, `clock_change`, `counter_discontinuities` |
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

## When a file needs a decision

| Diagnostic | What to check | Deliberate recovery |
|---|---|---|
| Track flags disagree with the table of contents | Check `sync_flag_conflicts` and the stream's independence flags | `--repair-sync` trusts AC-4 headers |
| Matching stereo description needed | Check that a version 1 stereo description accompanies the version 2 presentation | `--dsi-stereo` on MP4, or `--dsi-from companion.mp4` on raw input |
| Reserved dialogue angle | Confirm that substituting standard dialogue positions is acceptable | `--default-pan` on channel output |

The companion check compares every payload byte in order. A filename or
matching duration is insufficient. None of these options rewrites a source.
Each has a separate [C status code](api.md#status-codes).
