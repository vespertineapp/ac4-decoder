/* Read an AC-4 sync stream a block at a time. No audio output. */
#define _POSIX_C_SOURCE 200809L
#include <vespertine_ac4.h>
#include <inttypes.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

static size_t read_at(void *ctx, uint64_t offset, uint8_t *out, size_t count) {
    FILE *file = ctx;
    if (fseeko(file, (off_t)offset, SEEK_SET)) return 0;
    return fread(out, 1, count, file);
}

static VAC4Status scan(VAC4Decoder *decoder) {
    VAC4Info info;
    VAC4Status status = vac4_describe(decoder, &info);
    if (status != VAC4_OK) return status;
    printf("%" PRIu64 " frames, %u channels, %u Hz\n",
           info.frames, info.channels, info.sample_rate);

    float block[512 * 24];
    uint64_t total = 0;
    for (;;) {
        size_t frames = 0;
        status = vac4_decode_block(decoder, block, 512 * info.channels, &frames);
        if (status == VAC4_END) break;
        if (status != VAC4_OK) return status;
        total += frames;
    }
    if (total != info.frames) return VAC4_INTERNAL;
    if (!total) return VAC4_OK;

    VAC4SeekResult cut;
    status = vac4_seek_fast(decoder, total / 2, VAC4_DEFAULT_PREROLL, &cut);
    if (status != VAC4_OK) return status;
    printf("Approximate midpoint, %u settling units\n", cut.settling_frames);
    size_t frames = 0;
    status = vac4_read_ready(decoder, block, 512 * info.channels, &frames);
    if (status != VAC4_OK) return status;
    return vac4_reset(decoder);
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: blocks TABLES INPUT.ac4\n");
        return 2;
    }
    FILE *file = fopen(argv[2], "rb");
    if (!file) { perror("input"); return 1; }
    struct stat st;
    if (fstat(fileno(file), &st) || !S_ISREG(st.st_mode) || st.st_size <= 0) {
        fclose(file);
        return 1;
    }
    VAC4Reader reader = {0};
    reader.context = file;
    reader.size = (uint64_t)st.st_size;
    reader.read_at = read_at;
    VAC4Decoder *decoder = NULL;
    VAC4Status status = vac4_open_reader(&reader, argv[1], NULL, &decoder);
    if (status == VAC4_OK) status = scan(decoder);
    vac4_close(decoder);
    fclose(file);
    if (status != VAC4_OK) fprintf(stderr, "%s\n", vac4_status_message(status));
    return status != VAC4_OK;
}
