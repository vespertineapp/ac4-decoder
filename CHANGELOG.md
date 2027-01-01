# Changelog

## Unreleased · Stageweft

- Read clear MP4 files by byte range, including fragments, compact sample sizes, empty edits and repeated excerpts. Stream large single-file CLI inputs from disk.
- Accept an MP4 edit whose end was rounded up to the next tick of the movie clock. It is trimmed to the last sample. These files were refused.
- Discover transport programmes and languages, verify table CRCs and select AC-4 from TS, M2TS or 204-byte packets.
- Catalogue presentations without codebooks. Follow a stable ID, adjust programme and dialogue levels, choose a DRC profile or stereo method, and select an object target through the player API.
- Save bounded exact states on demand and report replay work. Reject changes to native speaker routing after open.
- Skip output conversion while replaying toward an exact cut. Recordings at 25 and 29.97 fps reached it about four times sooner, with the same samples. Find earlier sync and splice points without walking the whole index.
- Share transform plans and resampler taps. Reduce QMF history movement. Apply the first requested programme gain during priming.
- Keep spectra and filter memories off the caller's stack. Object playback in an unoptimized build could overflow a 512 KiB thread. The deepest measured use is now about 64 KiB.
- Add the Stageweft Swift product, seekable and cancellable sources and offline playback tests. Keep the existing C entry points, Swift import and command name.

## 0.1.0 (2026-12-31)

- Decode AC-4 sync streams and local MP4 tracks. Inspect and extract AC-4 from a selected transport PID.
- Select presentations, render direct objects and A-JOC to speakers, and write float WAV.
- Inspect languages, layouts, loudness, DRC and timing in text or JSON.
- Read through a C interface or a Swift wrapper. Use exact replay or request approximate pre-roll.
- Select linear power for moving objects. The default follows the published linear gain rule.
- Distinguish container flag conflicts, missing stereo descriptions and reserved dialogue angles.
- Reject channel-only speaker renders at open. Return `VAC4_RANGE` for absent presentation indices and IDs.
- Expose active native columns in C, Swift and `ac4 info`. Existing C structures and PCM order are unchanged.
- Generate the numerical data locally from pinned ETSI publications.
