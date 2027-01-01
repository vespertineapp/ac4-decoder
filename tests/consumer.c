#include <vespertine_ac4.h>
#include <string.h>

int main(void) {
    VAC4Info info = {0};
    VAC4Progress progress = {0};
    VAC4Playback playback = {0};
    VAC4Decoder *handle = NULL;
    size_t count = 1;
    if (vac4_catalogue(NULL, VAC4_STREAM, NULL, 0, &count) != VAC4_INVALID || count) return 1;
    if (vac4_open_mp4_reader(NULL, ".", NULL, &handle) != VAC4_INVALID || handle) return 1;
    if (vac4_open_playback(NULL, VAC4_MP4, ".", NULL, &playback, &handle) != VAC4_INVALID || handle) return 1;
    if (vac4_progress(NULL, &progress) != VAC4_INVALID) return 1;
    if (vac4_seek(NULL, 0) != VAC4_INVALID || stageweft_seek(NULL, 0) != VAC4_INVALID) return 1;
    vac4_close(NULL);
    stageweft_close(NULL);
    if (vac4_describe(NULL, &info) != VAC4_INVALID) return 1;
    if (!strstr(vac4_status_message(VAC4_STEREO_DESCRIPTION), "--dsi-stereo")) return 1;
    return 0;
}
