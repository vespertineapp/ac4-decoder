# Changelog

## Unreleased

- Exposed speaker positions and active column indices in the Swift decoder, preserving the interleaved PCM stride.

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
