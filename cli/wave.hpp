#pragma once
#include "timeline.hpp"
#include <string>

namespace ac4::cli {
void wave(const char* path,Timeline&,uint64_t start,uint64_t frames,unsigned renderChannels);
}
