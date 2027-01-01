#pragma once
#include "pcm.hpp"
#include "timeline.hpp"
#include "vespertine_ac4.h"

namespace ac4::detail {
// The command line and player API share one set of bounds. Comparison
// pairs also reject NaN and infinity from foreign callers.
inline const char* playbackError(const VAC4Playback& p,const VAC4Options& opt) noexcept {
    if (p.flags&~(VAC4_BY_ID|VAC4_STEREO|VAC4_LEVEL|VAC4_REAL_TIME|VAC4_DYNAMICS|
                  VAC4_HEADPHONES|VAC4_OBJECT_TARGET)) return "Unknown playback flags.";
    if (p.seek_points>8) return "Choose 0 to 8 exact seek points.";
    if ((p.flags&VAC4_BY_ID) && (opt.flags&VAC4_DSI_STEREO))
        return "A stereo description cannot select by ID.";
    if (p.stereo_method>3 || (p.stereo_method && !(p.flags&VAC4_STEREO)))
        return "Choose a valid method for stereo output.";
    if (opt.render_channels && (p.flags&(VAC4_STEREO|VAC4_DYNAMICS|VAC4_HEADPHONES)))
        return "A stereo fold or DRC requires a channel presentation.";
    if ((p.flags&VAC4_HEADPHONES) && !(p.flags&VAC4_DYNAMICS))
        return "The headphones profile requires DRC.";
    if ((p.flags&VAC4_OBJECT_TARGET) ? !opt.render_channels : p.object_target!=0)
        return "An object target requires a speaker render.";
    if (!(p.flags&VAC4_LEVEL) && p.target_db!=0) return "Enable level control to set a target.";
    if (!(p.target_db>=-64 && p.target_db<=0)) return "Target level must be between -64 and 0 dB.";
    if (!(p.enhancement_db>=0 && p.enhancement_db<=12)) return "Enhancement must be between 0 and 12 dB.";
    if (!(p.dialogue_db>=-96 && p.dialogue_db<=12)) return "Dialogue gain must be between -96 and 12 dB.";
    if (!(p.associated_db>=-96 && p.associated_db<=0)) return "Associated gain must be between -96 and 0 dB.";
    return nullptr;
}

inline bool levelControlsRequested(const VAC4Playback& p) noexcept {
    return (p.flags&(VAC4_LEVEL|VAC4_REAL_TIME)) || p.enhancement_db || p.dialogue_db || p.associated_db;
}
inline ObjectOptions objectControls(const VAC4Playback& p) {
    ObjectOptions controls;
    if (p.flags&VAC4_LEVEL) controls.target=p.target_db;
    controls.realTime=p.flags&VAC4_REAL_TIME;
    controls.enhancement=p.enhancement_db;
    controls.dialogueDb=p.dialogue_db;
    controls.associatedDb=p.associated_db;
    return controls;
}
inline std::optional<PlaybackOptions> channelControls(const VAC4Playback& p) {
    if (!(p.flags&(VAC4_STEREO|VAC4_DYNAMICS)) && !levelControlsRequested(p)) return {};
    const auto common=objectControls(p);
    PlaybackOptions controls;
    if (p.flags&VAC4_STEREO) controls.stereo=p.stereo_method;
    controls.dynamics=p.flags&VAC4_DYNAMICS;
    controls.headphones=p.flags&VAC4_HEADPHONES;
    controls.fullScale=1./pcmUnit;
    controls.target=common.target;
    controls.realTime=common.realTime;
    controls.enhancement=common.enhancement;
    controls.dialogueDb=common.dialogueDb;
    controls.associatedDb=common.associatedDb;
    return controls;
}
}
