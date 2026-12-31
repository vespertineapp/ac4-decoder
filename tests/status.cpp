#include "check.hpp"
#include "vespertine_ac4.h"
#include <string_view>
using namespace test;

TEST(diagnostics_name_the_opt_in) {
    auto message=[](VAC4Status status) {return std::string_view(vac4_status_message(status));};
    CHECK(message(VAC4_SYNC_CONFLICT).find("--repair-sync")!=std::string_view::npos);
    CHECK(message(VAC4_STEREO_DESCRIPTION).find("--dsi-stereo")!=std::string_view::npos);
    CHECK(message(VAC4_STEREO_DESCRIPTION).find("--dsi-from")!=std::string_view::npos);
    CHECK(message(VAC4_DIALOGUE_ANGLE).find("--default-pan")!=std::string_view::npos);
}
