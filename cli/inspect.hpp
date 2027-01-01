#pragma once
#include "ts.hpp"
#include <string>

namespace ac4::cli {
std::string inspectTransport(const TransportMap& map,bool json);
std::string inspect(const VAC4Reader& input,bool raw,bool json,
                    const Transport* capture=nullptr,const TransportService* service=nullptr);
}
