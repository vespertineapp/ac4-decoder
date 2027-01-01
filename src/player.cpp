#include "player.hpp"
#include "controls.hpp"
#include "status.hpp"
#include "timeline.hpp"
#include "packet_reader.hpp"
#include "mix.hpp"
#include "pcm.hpp"
#include "../cli/input.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace {
using namespace ac4;
constexpr unsigned cacheFrames=65536;
VAC4Speaker speaker(Anchor a) {
    using enum Anchor;
    switch (a) {
        case Left: return VAC4_LEFT;
        case Right: return VAC4_RIGHT;
        case Center: return VAC4_CENTER;
        case Lfe: return VAC4_LFE;
        case SideLeft: return VAC4_SIDE_LEFT;
        case SideRight: return VAC4_SIDE_RIGHT;
        case BackLeft: return VAC4_BACK_LEFT;
        case BackRight: return VAC4_BACK_RIGHT;
        case TopFrontLeft: return VAC4_TOP_FRONT_LEFT;
        case TopFrontRight: return VAC4_TOP_FRONT_RIGHT;
        case TopSideLeft: return VAC4_TOP_SIDE_LEFT;
        case TopSideRight: return VAC4_TOP_SIDE_RIGHT;
        case TopBackLeft: return VAC4_TOP_BACK_LEFT;
        case TopBackRight: return VAC4_TOP_BACK_RIGHT;
        case WideLeft: return VAC4_WIDE_LEFT;
        case WideRight: return VAC4_WIDE_RIGHT;
        case Lfe2: return VAC4_LFE2;
        case ScreenLeft: return VAC4_SCREEN_LEFT;
        case ScreenRight: return VAC4_SCREEN_RIGHT;
        case TopCenter: return VAC4_TOP_CENTER;
        case TopFrontCenter: return VAC4_TOP_FRONT_CENTER;
        case TopBackCenter: return VAC4_TOP_BACK_CENTER;
        case BottomFrontLeft: return VAC4_BOTTOM_FRONT_LEFT;
        case BottomFrontRight: return VAC4_BOTTOM_FRONT_RIGHT;
        case BottomFrontCenter: return VAC4_BOTTOM_FRONT_CENTER;
        case BackCenter: return VAC4_BACK_CENTER;
        case Isf: case Dynamic: throw Error::unsupported;
    }
    throw Error::unsupported;
}

Timeline::Decoder selection(const char* directory,const VAC4Options& opt,const VAC4Playback& p) {
    auto load=[&](const char* name,size_t size) {
        auto data=cli::readInput((std::string(directory)+"/"+name).c_str(),size);
        if (data.size()!=size) throw Error::truncated;
        return data;
    };
    auto books=load("books",MusicAsf::packSize),qmf=load("qmf",5120);
    auto aspx=load("aspx",13040),acpl=load("acpl",AcplTables::packSize);
    if (opt.render_channels) {
        ObjectProgram objects(books,qmf,aspx,acpl,load("ajoc",AjocTables::packSize),
                              load("oamd",OamdTables::packSize),load("isf",IsfPlan::packSize),
                              0,opt.render_channels);
        if (p.flags&VAC4_BY_ID) objects.selectPresentationId(opt.presentation_index);
        else objects.selectPresentationIndex(opt.presentation_index);
        if (p.flags&VAC4_OBJECT_TARGET) objects.selectTarget(p.object_target);
        objects.configure(detail::objectControls(p));
        if (opt.flags&VAC4_LINEAR_POWER) objects.useLinearPower();
        return objects;
    }
    Music music(books,qmf,aspx,acpl);
    if (opt.flags&VAC4_DEFAULT_PAN) music.recoverDialoguePan();
    if (p.flags&VAC4_BY_ID) music.selectId(opt.presentation_index);
    else if (!(opt.flags&VAC4_DSI_STEREO)) music.selectIndex(opt.presentation_index);
    if (auto controls=detail::channelControls(p))
        music.configure(load("metadata",ToolTables::packSize),*controls);
    return music;
}

VAC4Status describe(std::unique_ptr<Timeline> timeline,const VAC4Options& opt,VAC4Decoder** result) {
    auto& source=*timeline;
    const auto n=source.channelCount();
    auto decoder=std::make_unique<VAC4Decoder>();
    if (!n || n>decoder->order.size()) return VAC4_UNSUPPORTED;
    if (opt.max_pcm_bytes && source.length()>opt.max_pcm_bytes/sizeof(float)/n) return VAC4_LIMIT;
    decoder->info={source.length(),source.sampleRate(),n};
    decoder->timeline=std::move(timeline);
    decoder->pcm=std::make_unique_for_overwrite<float[]>(cacheFrames*n);
    if (opt.render_channels) {
        decoder->rendered=true;
        auto order=renderOrder(opt.render_channels);
        if (order.size()!=n) return VAC4_UNSUPPORTED;
        std::transform(order.begin(),order.end(),decoder->order.begin(),speaker);
    } else {
        auto mode=source.channelMode();
        if (!mode) return VAC4_UNSUPPORTED;
        detail::ChannelOrder order(*mode);
        if (order.size!=n) return VAC4_UNSUPPORTED;
        for (unsigned i=0;i<n;++i) decoder->order[i]=speaker(order.speakers[i]);
    }
    *result=decoder.release();
    return VAC4_OK;
}

VAC4Status openSource(const VAC4Reader* reader,const uint8_t* input,size_t bytes,const char* tables,
                      const VAC4Options* options,VAC4Decoder** out,
                      VAC4Input type=VAC4_STREAM,const VAC4Playback* playback=nullptr) {
    if (!out) return VAC4_INVALID;
    *out=nullptr;
    if ((!reader && (!input || !bytes)) || !tables || !*tables || strnlen(tables,4096)==4096) return VAC4_INVALID;
    if (bytes>cli::fileLimit) return VAC4_LIMIT;
    if (reader) {
        if (auto rc=detail::validateReader(reader,type);rc!=VAC4_OK) return rc;
    }
    const auto p=playback?*playback:VAC4Playback{};
    const auto opt=options?*options:VAC4Options{};
    if (detail::playbackError(p,opt) || (opt.flags&~(VAC4_REPAIR_SYNC|VAC4_DSI_STEREO|VAC4_LINEAR_POWER|VAC4_DEFAULT_PAN)) ||
        ((opt.flags&VAC4_DEFAULT_PAN) && opt.render_channels) ||
        ((opt.flags&VAC4_LINEAR_POWER) && !opt.render_channels) ||
        (opt.render_channels && renderOrder(opt.render_channels).empty()) ||
        ((opt.flags&VAC4_DSI_STEREO) && (opt.presentation_index || opt.render_channels))) return VAC4_INVALID;
    bool loading=true;
    try {
        // Each decoder holds its filter memories. Keep only a pointer on the caller's stack.
        const std::unique_ptr<Timeline::Decoder> decoder(new Timeline::Decoder(selection(tables,opt,p)));
        loading=false;
        Window window{};
        window.dsiStereo=opt.flags&VAC4_DSI_STEREO;
        if (opt.flags&VAC4_REPAIR_SYNC) window.sync=SyncPolicy::fromToc;
        window.headersOnly=true;
        window.readerMP4=type==VAC4_MP4;
        window.seekPoints=p.seek_points;
        auto source=reader?
            std::make_unique<Timeline>(*reader,std::move(*decoder),window):
            std::make_unique<Timeline>(std::vector<uint8_t>(input,input+bytes),std::move(*decoder),window);
        return describe(std::move(source),opt,out);
    } catch (VAC4Status e) {return e;}
    catch (Error error) {
        return loading?VAC4_TABLES:status(error);
    } catch (const std::bad_alloc&) {
        return VAC4_MEMORY;
    } catch (...) {
        return VAC4_INTERNAL;
    }
}
}
extern "C" {
VAC4Status vac4_open(const uint8_t* input,size_t bytes,const char* tables,
                     const VAC4Options* options,VAC4Decoder** out) {
    return openSource(nullptr,input,bytes,tables,options,out);
}
VAC4Status vac4_open_reader(const VAC4Reader* reader,const char* tables,
                            const VAC4Options* options,VAC4Decoder** out) {
    return openSource(reader,nullptr,0,tables,options,out);
}
VAC4Status vac4_open_mp4_reader(const VAC4Reader* reader,const char* tables,
                                const VAC4Options* options,VAC4Decoder** out) {
    return openSource(reader,nullptr,0,tables,options,out,VAC4_MP4);
}
VAC4Status vac4_open_playback(const VAC4Reader* reader,VAC4Input input,const char* tables,
                              const VAC4Options* options,const VAC4Playback* playback,VAC4Decoder** out) {
    return openSource(reader,nullptr,0,tables,options,out,input,playback);
}
VAC4Status vac4_progress(const VAC4Decoder* decoder,VAC4Progress* out) {
    if (!decoder || !out) return VAC4_INVALID;
    *out=decoder->timeline->progress();
    out->position=decoder->position;
    out->approximate=decoder->approximate;
    return VAC4_OK;
}
uint32_t vac4_active_columns(const VAC4Decoder* decoder) {
    return decoder?decoder->timeline->activeColumns():0;
}
void stageweft_close(VAC4Decoder* decoder) { delete decoder; }
#ifndef STAGEWEFT_EMBEDDED
void vac4_close(VAC4Decoder* decoder) { stageweft_close(decoder); }
#endif

VAC4Status vac4_prepare(VAC4Decoder* decoder,uint32_t frames) {
    if (!decoder || !frames || frames>cacheFrames) return VAC4_INVALID;
    auto& d=*decoder;
    const auto n=d.info.channels;
    if (d.position==d.info.frames) return VAC4_END;
    frames=uint32_t(std::min<uint64_t>(frames,d.info.frames-d.position));
    const auto offset=d.position-d.start;
    if (offset<=d.ready && frames<=d.ready-offset) return VAC4_OK;
    try {
        // Bound temporary output independently of the requested cache
        // size. An incomplete refill must never expose a partial window.
        if (!d.approximate) d.timeline->endApproximate();
        d.ready=0;
        for (unsigned at=0;at<frames;) {
            const unsigned take=std::min(4096u,frames-at);
            auto block=d.timeline->prepare(d.position+at,take);
            if (block.concealed() || block.data().size()!=size_t(take)*n ||
                d.timeline->sampleRate()!=d.info.sample_rate) return VAC4_MALFORMED;
            if (!d.rendered) {
                if (!d.timeline->channelMode()) return VAC4_UNSUPPORTED;
                detail::ChannelOrder order(*d.timeline->channelMode());
                if (order.size!=n) return VAC4_UNSUPPORTED;
                for (unsigned i=0;i<n;++i)
                    if (speaker(order.speakers[i])!=d.order[i]) return VAC4_UNSUPPORTED;
            }
            for (size_t i=0;i<block.data().size();++i) {
                auto v=block.data()[i];
                if (!std::isfinite(v)) return VAC4_MALFORMED;
                d.pcm[size_t(at)*n+i]=v*pcmUnit;
            }
            at+=take;
        }
        d.start=d.position;
        d.ready=frames;
        return VAC4_OK;
    } catch (VAC4Status e) {return e;}
    catch (Error e) {return status(e);}
    catch (const std::bad_alloc&) {return VAC4_MEMORY;}
    catch (...) {return VAC4_INTERNAL;}
}

VAC4Status vac4_seek_fast(VAC4Decoder* d,uint64_t position,uint32_t preroll,VAC4SeekResult* out) {
    if (!out) return VAC4_INVALID;
    *out={};
    if (!d) return VAC4_INVALID;
    if (position>d->info.frames) return VAC4_RANGE;
    if (position==d->info.frames) {
        vac4_seek(d,position);
        return VAC4_END;
    }
    try {
        const auto settled=d->timeline->startApproximate(position,preroll);
        d->position=position;
        d->ready=0;
        d->approximate=true;
        const auto rc=vac4_prepare(d,4096);
        if (rc==VAC4_OK) *out={1,settled};
        else vac4_seek(d,position);
        return rc;
    } catch (VAC4Status e) {return e;}
    catch (Error e) {return status(e);}
    catch (const std::bad_alloc&) {return VAC4_MEMORY;}
    catch (...) {return VAC4_INTERNAL;}
}

VAC4Status vac4_decode_block(VAC4Decoder* d,float* output,size_t capacity,size_t* frames) {
    if (!frames) return VAC4_INVALID;
    *frames=0;
    if (!d || !output || !capacity || capacity>(1u<<24) || capacity%d->info.channels)
        return VAC4_INVALID;
    const auto width=d->info.channels;
    const auto start=d->position;
    const auto count=std::min<uint64_t>(capacity/width,d->info.frames-start);
    size_t done=0;
    while (done<count) {
        auto offset=d->position-d->start;
        if (offset>=d->ready) {
            auto rc=vac4_prepare(d,4096);
            if (rc!=VAC4_OK) {
                d->position=start;
                std::fill_n(output,capacity,0.f);
                return rc;
            }
            offset=0;
        }
        const auto take=std::min<uint64_t>(count-done,d->ready-offset);
        std::memcpy(output+done*width,d->pcm.get()+offset*width,take*width*sizeof(float));
        done+=take;
        d->position+=take;
    }
    std::fill(output+done*width,output+capacity,0.f);
    *frames=done;
    return done?VAC4_OK:VAC4_END;
}
}
