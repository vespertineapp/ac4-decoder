#ifndef VESPERTINE_AC4_H
#define VESPERTINE_AC4_H

#include <stddef.h>
#include <stdint.h>

/* SwiftPM defines SWIFT_PACKAGE for downstream C and C++ sources too.
   Direct includes must take the same path as importing the CAC4 module. */
#if defined(SWIFT_PACKAGE) && !defined(STAGEWEFT_EMBEDDED)
#define STAGEWEFT_EMBEDDED 1
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct VAC4Decoder VAC4Decoder;

typedef enum {
    VAC4_OK = 0, VAC4_END, VAC4_INVALID, VAC4_RANGE, VAC4_LIMIT,
    VAC4_TABLES, VAC4_TRUNCATED, VAC4_MALFORMED, VAC4_UNSUPPORTED,
    VAC4_CRC, VAC4_SYNC, VAC4_CONTAINER, VAC4_MEMORY, VAC4_INTERNAL,
    VAC4_IO, VAC4_NOT_READY, VAC4_SYNC_CONFLICT, VAC4_STEREO_DESCRIPTION,
    VAC4_DIALOGUE_ANGLE
} VAC4Status;

/* Static UTF-8 diagnostic, including relevant command-line options. */
const char *vac4_status_message(VAC4Status status);

typedef enum {
    VAC4_UNKNOWN = 0, VAC4_LEFT, VAC4_RIGHT, VAC4_CENTER, VAC4_LFE,
    VAC4_SIDE_LEFT, VAC4_SIDE_RIGHT, VAC4_BACK_LEFT, VAC4_BACK_RIGHT,
    VAC4_TOP_FRONT_LEFT, VAC4_TOP_FRONT_RIGHT, VAC4_TOP_SIDE_LEFT, VAC4_TOP_SIDE_RIGHT,
    VAC4_TOP_BACK_LEFT, VAC4_TOP_BACK_RIGHT, VAC4_WIDE_LEFT, VAC4_WIDE_RIGHT,
    VAC4_LFE2, VAC4_SCREEN_LEFT, VAC4_SCREEN_RIGHT, VAC4_TOP_CENTER,
    VAC4_TOP_FRONT_CENTER, VAC4_TOP_BACK_CENTER, VAC4_BOTTOM_FRONT_LEFT,
    VAC4_BOTTOM_FRONT_RIGHT, VAC4_BOTTOM_FRONT_CENTER, VAC4_BACK_CENTER
} VAC4Speaker;

enum { VAC4_REPAIR_SYNC = 1, VAC4_DSI_STEREO = 2, VAC4_LINEAR_POWER = 4,
       VAC4_DEFAULT_PAN = 8 };
typedef struct {
    uint32_t presentation_index; /* zero-based TOC index, RANGE past last. Zero for DSI stereo */
    uint32_t render_channels;    /* 0 for channels, 6/12/16 for object presentations */
    uint32_t flags;              /* optional flags above, LINEAR_POWER requires a render */
    uint64_t max_pcm_bytes;      /* optional total output limit, zero disables it */
} VAC4Options;

typedef struct {
    uint64_t frames; /* one sample per channel */
    uint32_t sample_rate;
    uint32_t channels;
} VAC4Info;

/* Worker I/O. Return exactly count bytes or fail. The address space
   may be a file or a logical, depacketized transport payload. For raw
   sync frames leave sample_count and sample_at zero. For a demuxed
   MP4 supply both. Return 1 and the absolute offset and size of each
   raw AC-4 payload (without sync wrapper), in decoding order. The
   caller owns edits on this path. Optional dac4 is the box body.
   The context and stable byte source must live until close. The
   callbacks are synchronous and must not reenter this handle. */
typedef struct {
    void *context;
    uint64_t size;
    size_t (*read_at)(void *context, uint64_t offset, uint8_t *dst, size_t count);
    uint32_t sample_count;
    int (*sample_at)(void *context, uint32_t index, uint64_t *offset, uint32_t *size);
    const uint8_t *dac4;
    size_t dac4_bytes;
} VAC4Reader;

VAC4Status vac4_open_reader(const VAC4Reader *reader, const char *tables,
                            const VAC4Options *options, VAC4Decoder **out);
/* Whole, clear MP4. Only context, size and read_at may be set. The
   decoder owns demux, sync validation and the edited playback clock. */
VAC4Status vac4_open_mp4_reader(const VAC4Reader *reader, const char *tables,
                                const VAC4Options *options, VAC4Decoder **out);

/* First TOC, in bitstream order. Inspection needs no numeric tables.
   Returns the total number of entries in count, writing at most capacity.
   Pass NULL with capacity 0 for a count. No synthesis or CRC verification. */
typedef enum { VAC4_STREAM = 0, VAC4_MP4 = 1 } VAC4Input;
enum {
    VAC4_ENABLED = 1, VAC4_MULTIPID = 2, VAC4_PREVIRTUALIZED = 4,
    VAC4_ALTERNATIVE = 8, VAC4_CHANNELS = 16, VAC4_DIRECT = 32,
    VAC4_AJOC = 64, VAC4_ASSOCIATED = 128, VAC4_HAS_ID = 256,
    VAC4_LANGUAGE_FRAGMENT = 512, VAC4_HSF = 1024
};
typedef struct {
    uint32_t index, id, version, flags;
    uint32_t groups, objects; /* direct and A-JOC outputs excluding separate LFE */
    char language[64]; /* first complete ASCII tag or empty */
} VAC4Track;
VAC4Status vac4_catalogue(const VAC4Reader *reader, VAC4Input input,
                          VAC4Track *tracks, size_t capacity, size_t *count);

/* Optional processing on the worker. Zero initialization preserves dry
   playback. BY_ID interprets presentation_index as a signalled ID.
   STEREO folds a channel programme using stereo_method (0 = signalled).
   Compression and headphone profiles are channel-only. */
enum {
    VAC4_BY_ID = 1, VAC4_STEREO = 2, VAC4_LEVEL = 4, VAC4_REAL_TIME = 8,
    VAC4_DYNAMICS = 16, VAC4_HEADPHONES = 32, VAC4_OBJECT_TARGET = 64
};
typedef struct {
    uint32_t flags, stereo_method, object_target, seek_points;
    double target_db, enhancement_db, dialogue_db, associated_db;
} VAC4Playback;
VAC4Status vac4_open_playback(const VAC4Reader *reader, VAC4Input input,
                              const char *tables, const VAC4Options *options,
                              const VAC4Playback *playback, VAC4Decoder **out);
/* Worker only. The memory convenience entry copies compressed input
   during open. Supports raw and MP4 including edits. Both entries
   index headers without synthesizing PCM. Payload errors can surface
   at prepare/decode time. NULL options selects zero defaults.
   On failure *out is NULL. Close once, off the audio thread. */
VAC4Status vac4_open(const uint8_t *input, size_t bytes, const char *tables,
                     const VAC4Options *options, VAC4Decoder **out);
void stageweft_close(VAC4Decoder *decoder);
#ifdef STAGEWEFT_EMBEDDED
static inline void vac4_close(VAC4Decoder *decoder) { stageweft_close(decoder); }
#else
void vac4_close(VAC4Decoder *decoder);
#endif

/* Single consumer per handle. Queries and cursor movement allocate
   nothing and perform no I/O. */
VAC4Status vac4_describe(const VAC4Decoder *decoder, VAC4Info *info);
VAC4Speaker vac4_speaker(const VAC4Decoder *decoder, uint32_t column);
/* Bit i marks a native output column to route, using the first TOC.
   Object renders include every target. NULL returns zero. */
uint32_t vac4_active_columns(const VAC4Decoder *decoder);
/* Worker only. Fill a bounded window of 1..65536 sample frames at
   the cursor without advancing it. At EOF returns END. */
VAC4Status vac4_prepare(VAC4Decoder *decoder, uint32_t frames);
/* Realtime transfer only. Never invokes a reader or allocates.
   NOT_READY zeroes output without moving the cursor if the requested
   interval has not been prepared. Serialize access to this handle. */
VAC4Status vac4_read_ready(VAC4Decoder *decoder, float *output,
                           size_t capacity, size_t *frames_read);
/* Worker convenience read. May refill, perform I/O and decode.
   Interleaved float, nominal full scale 1. Unclipped. Capacity counts
   floats, must hold whole frames, 1..2^24 floats. A short final read
   returns OK and zeroes the unused tail. At EOF returns END and zeros. */
VAC4Status vac4_decode_block(VAC4Decoder *decoder, float *output,
                             size_t capacity, size_t *frames_read);
/* Positions count frames. Seeking to the end is valid. An invalid
   position leaves the cursor unchanged. Reset seeks to zero. */
VAC4Status stageweft_seek(VAC4Decoder *decoder, uint64_t position);
#ifdef STAGEWEFT_EMBEDDED
static inline VAC4Status vac4_seek(VAC4Decoder *decoder, uint64_t position) {
    return stageweft_seek(decoder, position);
}
#else
VAC4Status vac4_seek(VAC4Decoder *decoder, uint64_t position);
#endif
VAC4Status vac4_reset(VAC4Decoder *decoder);

/* Exact decoder states are learned lazily. No speculative decode. */
typedef struct {
    uint64_t position;
    uint64_t units_decoded;  /* includes replay and preview work */
    uint64_t cache_hits;     /* restores of learned exact states */
    uint32_t points_saved;
    uint32_t approximate;
} VAC4Progress;
VAC4Status vac4_progress(const VAC4Decoder *decoder, VAC4Progress *progress);

enum { VAC4_DEFAULT_PREROLL = 8 };
typedef struct {
    uint32_t approximate;     /* always 1 on success, including near sample zero */
    uint32_t settling_frames; /* actual preceding coded units, excluding target */
} VAC4SeekResult;

/* Worker only. Approximate from an independent unit. Prepares up to
   4096 sample frames, without advancing the new position. A sparse
   sync grid can increase the requested pre-roll. Zero requests the
   nearest preceding sync. Exact seek/reset exits approximate playback.
   END at the end position. An invalid position preserves the cursor. */
VAC4Status vac4_seek_fast(VAC4Decoder *decoder, uint64_t position,
                          uint32_t preroll, VAC4SeekResult *result);

#ifdef __cplusplus
}
#endif
#endif
