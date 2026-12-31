#include "status.hpp"

namespace ac4 {
VAC4Status status(Error error) {
    switch (error) {
        case Error::truncated: return VAC4_TRUNCATED;
        case Error::malformed: return VAC4_MALFORMED;
        case Error::range: return VAC4_RANGE;
        case Error::limit: return VAC4_LIMIT;
        case Error::unsupported: return VAC4_UNSUPPORTED;
        case Error::crc: return VAC4_CRC;
        case Error::badSync: return VAC4_SYNC;
        case Error::container: return VAC4_CONTAINER;
        case Error::syncConflict: return VAC4_SYNC_CONFLICT;
        case Error::stereoDescription: return VAC4_STEREO_DESCRIPTION;
        case Error::dialogueAngle: return VAC4_DIALOGUE_ANGLE;
    }
    return VAC4_INTERNAL;
}
}

extern "C" const char* vac4_status_message(VAC4Status value) {
    switch (value) {
        case VAC4_OK: return "Success.";
        case VAC4_END: return "End of audio.";
        case VAC4_INVALID: return "Invalid argument or option combination.";
        case VAC4_RANGE: return "Sample position or presentation selection out of range.";
        case VAC4_LIMIT: return "Input, output or requested work exceeds a decoder limit.";
        case VAC4_TABLES: return "Missing or invalid tables. Generate them with python3 tools/books.py --fetch.";
        case VAC4_TRUNCATED: return "A frame or file ends before its declared length.";
        case VAC4_MALFORMED: return "Invalid AC-4 data or inconsistent frame sequence.";
        case VAC4_UNSUPPORTED: return "Unsupported stream or selection. Check presentations and layouts with ac4 info.";
        case VAC4_CRC: return "The frame checksum failed.";
        case VAC4_SYNC: return "Missing sync word. For a transport stream, choose --pid N.";
        case VAC4_CONTAINER: return "Invalid container, track, timing or file access.";
        case VAC4_MEMORY: return "Memory allocation failed.";
        case VAC4_INTERNAL: return "Unexpected decoder error.";
        case VAC4_IO: return "The input callback could not supply the requested data.";
        case VAC4_NOT_READY: return "Prepare the requested sample window before reading.";
        case VAC4_SYNC_CONFLICT:
            return "MP4 track flags disagree with the AC-4 table of contents. "
                   "Use --repair-sync (VAC4_REPAIR_SYNC) to trust the frame headers.";
        case VAC4_STEREO_DESCRIPTION:
            return "This presentation needs a matching stereo description. "
                   "Use --dsi-stereo (VAC4_DSI_STEREO) for MP4, or --dsi-from MP4 "
                   "with an identical companion for raw frames.";
        case VAC4_DIALOGUE_ANGLE:
            return "The dialogue angle uses a reserved code. "
                   "Use --default-pan (VAC4_DEFAULT_PAN) to substitute standard dialogue positions.";
    }
    return "Unknown decoder status.";
}
