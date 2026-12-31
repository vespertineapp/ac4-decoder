#include <vespertine_ac4.h>
#include <string.h>

int main(void) {
    VAC4Info info = {0};
    if (vac4_describe(NULL, &info) != VAC4_INVALID) return 1;
    if (!strstr(vac4_status_message(VAC4_STEREO_DESCRIPTION), "--dsi-stereo")) return 1;
    return 0;
}
