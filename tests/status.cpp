#include "check.hpp"
#include "vespertine_ac4.h"
#include <string_view>
#include <limits>
using namespace test;

TEST(diagnostics_name_the_opt_in) {
    auto message=[](VAC4Status status) {return std::string_view(vac4_status_message(status));};
    CHECK(message(VAC4_SYNC_CONFLICT).find("--repair-sync")!=std::string_view::npos);
    CHECK(message(VAC4_STEREO_DESCRIPTION).find("--dsi-stereo")!=std::string_view::npos);
    CHECK(message(VAC4_STEREO_DESCRIPTION).find("--dsi-from")!=std::string_view::npos);
    CHECK(message(VAC4_DIALOGUE_ANGLE).find("--default-pan")!=std::string_view::npos);
}

TEST(player_validates_before_io) {
    bool called=false;
    VAC4Reader r{};
    r.context=&called;
    r.size=32;
    r.read_at=[](void* p,uint64_t,uint8_t*,size_t) {
        *static_cast<bool*>(p)=true;
        return size_t(0);
    };
    auto reject=[&](VAC4Playback p,VAC4Options opt={}) {
        VAC4Decoder* handle=reinterpret_cast<VAC4Decoder*>(&called);
        CHECK(vac4_open_playback(&r,VAC4_STREAM,".",&opt,&p,&handle)==VAC4_INVALID);
        CHECK(!called && !handle);
    };
    reject({.flags=VAC4_HEADPHONES});
    reject({.flags=VAC4_OBJECT_TARGET});
    reject({.flags=VAC4_DYNAMICS},{.render_channels=12});
    reject({.flags=VAC4_BY_ID},{.flags=VAC4_DSI_STEREO});
    reject({.flags=VAC4_STEREO,.stereo_method=4});
    reject({.stereo_method=2});
    reject({.seek_points=9});
    reject({.flags=VAC4_LEVEL,.target_db=-65});
    reject({.flags=VAC4_LEVEL,.target_db=std::numeric_limits<double>::quiet_NaN()});
    reject({.enhancement_db=std::numeric_limits<double>::infinity()});
    reject({.associated_db=1});
    reject({.dialogue_db=-97});
    reject({.flags=1u<<31});
    size_t count=3;
    CHECK(vac4_catalogue(&r,VAC4_STREAM,nullptr,1,&count)==VAC4_INVALID && !count && !called);
    CHECK(vac4_catalogue(&r,VAC4_STREAM,nullptr,0,nullptr)==VAC4_INVALID && !called);
    r.sample_count=1;
    CHECK(vac4_catalogue(&r,VAC4_MP4,nullptr,0,&count)==VAC4_INVALID && !called);
    CHECK(vac4_catalogue(&r,VAC4_STREAM,nullptr,0,&count)==VAC4_INVALID && !called);
    r.sample_count=0;
    CHECK(vac4_catalogue(&r,VAC4_STREAM,nullptr,0,&count)==VAC4_IO && !count && called);
}
