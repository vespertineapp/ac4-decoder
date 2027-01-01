#include "player.hpp"
#include <algorithm>
#include <cstring>

extern "C" {
VAC4Status vac4_describe(const VAC4Decoder* decoder,VAC4Info* info) {
    if (!decoder || !info) return VAC4_INVALID;
    *info=decoder->info;
    return VAC4_OK;
}
VAC4Speaker vac4_speaker(const VAC4Decoder* decoder,uint32_t column) {
    if (!decoder || column>=decoder->info.channels) return VAC4_UNKNOWN;
    return decoder->order[column];
}
VAC4Status vac4_read_ready(VAC4Decoder* decoder,float* output,size_t capacity,size_t* frames) {
    if (!frames) return VAC4_INVALID;
    *frames=0;
    if (!decoder || !output || !capacity || capacity>(1u<<24)) return VAC4_INVALID;
    const auto width=decoder->info.channels;
    if (capacity%width) return VAC4_INVALID;
    const auto count=std::min<uint64_t>(decoder->info.frames-decoder->position,capacity/width);
    if (count) {
        const auto offset=decoder->position-decoder->start;
        if (offset>decoder->ready || count>decoder->ready-offset) {
            std::fill_n(output,capacity,0.f);
            return VAC4_NOT_READY;
        }
        std::memcpy(output,decoder->pcm.get()+offset*width,count*width*sizeof(float));
        decoder->position+=count;
        *frames=size_t(count);
    }
    std::fill(output+count*width,output+capacity,0.f);
    return count?VAC4_OK:VAC4_END;
}
VAC4Status stageweft_seek(VAC4Decoder* decoder,uint64_t position) {
    if (!decoder) return VAC4_INVALID;
    if (position>decoder->info.frames) return VAC4_RANGE;
    // No deallocation on this path. The worker retires the traversal.
    if (decoder->approximate) {
        decoder->ready=0;
        decoder->approximate=false;
    }
    decoder->position=position;
    return VAC4_OK;
}
#ifndef STAGEWEFT_EMBEDDED
VAC4Status vac4_seek(VAC4Decoder* decoder,uint64_t position) {
    return stageweft_seek(decoder,position);
}
#endif
VAC4Status vac4_reset(VAC4Decoder* decoder) {
    return vac4_seek(decoder,0);
}
}
