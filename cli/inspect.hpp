#pragma once
#include "ac4.hpp"
#include <string>

namespace ac4::cli {
std::string inspect(Bytes input, bool json, std::optional<unsigned> pid = {});
}
