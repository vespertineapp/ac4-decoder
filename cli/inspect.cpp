#include "inspect.hpp"
#include "bits.hpp"
#include "metadata.hpp"
#include "mix.hpp"
#include "movie.hpp"
#include "payload.hpp"
#include "packet_reader.hpp"
#include "targets.hpp"
#include <algorithm>
#include <iomanip>
#include <sstream>

namespace ac4::cli {
namespace {
using detail::require;

// Input labels are bytes, never terminal escapes or JSON syntax.
std::string quote(std::string_view value) {
    std::ostringstream out;
    out<<'"';
    for (unsigned char c:value) {
        if (c=='"' || c=='\\') out<<'\\'<<c;
        else if (c>=32 && c<127) out<<c;
        else out<<"\\u00"<<std::hex<<std::setfill('0')<<std::setw(2)<<unsigned(c);
    }
    return out.str()+'"';
}

struct Object {
    std::ostringstream fields;
    void raw(std::string_view key,const std::string& value) {
        if (fields.tellp()) fields<<',';
        fields<<quote(key)<<':'<<value;
    }
    void label(std::string_view key,std::string_view value) { raw(key,quote(value)); }
    void flag(std::string_view key,bool value) { raw(key,value?"true":"false"); }
    template<class T> void number(std::string_view key,T value) {
        std::ostringstream out;
        out<<std::setprecision(12)<<value;
        raw(key,out.str());
    }
    template<class T> void nullable(std::string_view key,std::optional<T> value) {
        if (value) number(key,*value);
        else raw(key,"null");
    }
    std::string str() const { return "{"+fields.str()+"}"; }
};

struct List {
    std::string entries;
    void add(const std::string& value) {
        if (!entries.empty()) entries+=',';
        entries+=value;
    }
    std::string str() const { return "["+entries+"]"; }
};

double frameRate(const Frame& f) {
    if (f.rate==13) return f.baseHz/2048.;
    const bool fractional=f.rate==0 || f.rate==3 || f.rate==5 || f.rate==8 || f.rate==11;
    const unsigned clock=f.rate==2 || f.rate==7 || f.rate==10?51200:46080;
    return double(clock)/f.internalSamples*(fractional?1000./1001:1.);
}

std::string_view modeName(unsigned mode) {
    constexpr std::string_view names[]={"mono","stereo","3.0","5.0","5.1",
        "7.0 back","7.1 back","7.0 wide","7.1 wide","5.0.2","5.1.2",
        "7.0.4 carrier","7.1.4 carrier","9.0.4 screen","9.1.4 screen","22.2"};
    return mode<std::size(names)?names[mode]:"reserved";
}

struct MetadataView {
    Metadata metadata;
    std::optional<bool> drc;
    std::optional<unsigned> modes;
    std::string_view source;
};

Bytes stream(Bytes raw,const Frame& f,unsigned index) {
    require(index<f.streams.size());
    auto s=f.streams[index];
    return raw.subspan(s.offset,s.size);
}

MetadataView control(Bytes raw,const Frame& f,const Presentation& p) {
    require(p.enabled && !p.groups.empty() && !p.multiPID && p.fraction==1,Error::unsupported);
    const auto& group=f.groups.at(p.groups.front());
    require(!group.audio.empty(),Error::unsupported);
    const auto& audio=group.audio.front();
    bool independent=p.independent;
    Metadata md;
    Bytes data;
    if (p.metadata) {
        data=stream(raw,f,*p.metadata);
        bool objects=false,fixed=true,bass=false,height=false;
        unsigned elements=0;
        for (auto id:p.groups) for (const auto& a:f.groups.at(id).audio) {
            ++elements;
            if (a.kind==Kind::channel) {
                if (a.channelMode>=11 && a.channelMode<=14) {
                    height=true;
                    bass|=(*a.channelMode%2)==0;
                }
            } else {
                objects=true;
                fixed&=a.kind==Kind::ajoc && a.staticDownmix;
                bass|=a.lfe;
            }
        }
        if (objects) {
            detail::Bits b(data);
            if (p.alternative) TargetReader{}.read(b,elements);
            md=objectPresentationMetadata(b,unsigned(p.groups.size()),fixed?(height?5:3)+int(bass):-1);
        } else {
            auto mode=p.version==2?1u:detail::dryOrder(f,p).mode;
            md=presentationMetadata(data,mode,{},unsigned(p.groups.size()),audio.presence.value_or(15));
        }
    } else {
        require(audio.channelMode && audio.index && !audio.version,Error::unsupported);
        auto part=stream(raw,f,*audio.index);
        data=part.subspan(split(part).metadata.offset);
        const auto role=group.classifier;
        md=audioMetadata(data,*audio.channelMode,0,{},role==2 || role==3 || role==5,role==4);
        independent=audio.ndot!=0;
    }
    MetadataView view{md,{},{},p.metadata?"presentation":"audio"};
    if (md.toolBits) {
        detail::Bits b(data);
        b.skip(md.toolStart);
        auto tools=b.take(md.toolBits);
        view.drc=tools.flag();
        if (*view.drc && independent) view.modes=1+tools.get(3);
    }
    return view;
}

void reportMetadata(Object& entry,std::ostream& text,const MetadataView& view) {
    auto& m=view.metadata;
    Object level,drc;
    text<<"\n    Loudness";
    auto write=[&](const char* key,const char* name,std::optional<double> n,const char* unit="LKFS") {
        level.nullable(key,n);
        if (n) text<<"  "<<name<<" "<<*n<<" "<<unit;
    };
    write("dialnorm","dialnorm",m.level.dialnorm,"dB");
    write("relative","integrated",m.level.relative);
    write("speech","speech",m.level.speech);
    write("short_term","short term",m.level.shortTerm);
    write("max_short_term","max short term",m.level.maxShortTerm);
    write("momentary","momentary",m.level.momentary);
    write("max_momentary","max momentary",m.level.maxMomentary);
    write("range","range",m.level.range,"LU");
    write("true_peak","true peak",m.level.truePeak,"dBTP");
    write("max_true_peak","max true peak",m.level.maxTruePeak,"dBTP");
    if (!m.level.dialnorm && !m.level.relative) text<<"  programme level unavailable";
    text<<"\n    DRC  "<<(!view.drc?"unavailable":*view.drc?"present":"absent");
    if (view.modes) text<<"  modes "<<*view.modes;
    text<<"  ·  "<<view.source<<" metadata";
    if (view.drc) drc.flag("present",*view.drc);
    else drc.raw("present","null");
    drc.nullable("modes",view.modes);
    entry.label("metadata_source",view.source);
    entry.raw("loudness",level.str());
    entry.raw("drc",drc.str());
    entry.flag("advanced_dialogue",m.advancedDE.has_value());
    entry.flag("immersive",m.immersive);
    if (m.advancedDE) text<<"  ·  advanced dialogue";
}

void describe(Object& root,std::ostream& text,const Frame& f,Bytes raw) {
    List presentations,groups;
    const bool needsDescription=f.version==2 && f.presentations.size()==1 &&
        f.presentations.front().version==2 && f.groups.size()==1 &&
        f.groups.front().audio.size()==1 && f.groups.front().audio.front().kind==Kind::channel;
    root.flag("stereo_description_required",needsDescription);
    if (needsDescription) text<<"\nVersion 2 needs an explicit stereo description. "
        "Use --dsi-stereo for MP4 or --dsi-from MP4 with matching raw audio.";
    for (unsigned i=0;i<f.presentations.size();++i) {
        auto& p=f.presentations[i];
        Object entry;
        text<<"\n\nPresentation "<<i;
        if (p.id) text<<"  ·  ID "<<*p.id;
        text<<"  ·  v"<<p.version<<(p.enabled?"":"  ·  disabled");
        if (p.multiPID) text<<"  ·  multiple PIDs";
        if (p.preVirtualized) text<<"  ·  pre-virtualized";
        text<<"\n    Groups";
        entry.number("index",i);
        entry.nullable("id",p.id);
        entry.number("version",p.version);
        entry.nullable("configuration",p.config);
        entry.flag("enabled",p.enabled);
        entry.flag("multi_pid",p.multiPID);
        entry.flag("pre_virtualized",p.preVirtualized);
        entry.flag("alternative",p.alternative);
        entry.number("factor",p.factor);
        entry.number("fraction",p.fraction);
        List ids;
        for (auto id:p.groups) {
            ids.add(std::to_string(id));
            text<<' '<<id;
        }
        entry.raw("groups",ids.str());
        std::optional<uint32_t> active;
        if (!needsDescription && p.enabled && !p.multiPID && !p.groups.empty()) {
            try { active=detail::activeColumns(f,p,detail::dryOrder(f,p)); }
            catch (Error) {} // No native channel layout, e.g. an object presentation.
        }
        if (active) {
            List columns;
            text<<"\n    Active columns ";
            for (unsigned c=0;c<24;++c) if (*active&(1u<<c)) {
                columns.add(std::to_string(c));
                text<<' '<<c;
            }
            entry.raw("active_columns",columns.str());
        } else entry.raw("active_columns","null");
        try { reportMetadata(entry,text,control(raw,f,p)); }
        catch (Error) {
            text<<"\n    Loudness and DRC unavailable in this frame";
            entry.raw("loudness","null");
            entry.raw("drc","null");
        }
        presentations.add(entry.str());
    }
    for (unsigned i=0;i<f.groups.size();++i) {
        const auto& g=f.groups[i];
        Object group;
        text<<"\n\nGroup "<<i;
        group.number("index",i);
        if (g.language.empty()) group.raw("language","null");
        else {
            std::string tag(g.language.begin(),g.language.end());
            group.label("language",tag);
            text<<"  ·  "<<quote(tag)<<(g.serialized?" (fragment)":"");
        }
        group.flag("language_fragment",g.serialized);
        group.nullable("classifier",g.classifier);
        if (g.classifier) text<<"  ·  classifier "<<*g.classifier;
        group.nullable("object_metadata_stream",g.oamd);
        group.flag("high_sample_frequency",g.hsf);
        List elements;
        for (const auto& a:g.audio) {
            Object e;
            e.nullable("substream",a.index);
            e.number("sample_multiplier",a.sampleMultiplier);
            e.nullable("bitrate_index",a.bitrateIndex);
            e.nullable("channel_mode",a.channelMode);
            e.nullable("presence",a.presence);
            text<<"\n    ";
            if (a.index) text<<"Stream "<<*a.index<<"  ·  ";
            if (a.kind==Kind::channel && a.channelMode) {
                std::string layout(needsDescription?"unresolved":modeName(*a.channelMode));
                if (!needsDescription && a.presence && (*a.channelMode==11 || *a.channelMode==12)) {
                    const unsigned flags=*a.presence;
                    const unsigned base=4+unsigned(bool(flags&4))+2*unsigned(bool(flags&8));
                    const unsigned heights=(flags&3)==3?4:(flags&3)?2:0;
                    layout=std::to_string(base)+(*a.channelMode==12?".1":".0");
                    if (heights) layout+="."+std::to_string(heights);
                    e.label("carrier",modeName(*a.channelMode));
                }
                text<<layout<<"  ·  channel mode "<<*a.channelMode;
                if (a.presence) text<<"  ·  presence "<<*a.presence;
                e.label("kind","channels");
                e.label("layout",layout);
            } else if (a.kind==Kind::ajoc) {
                text<<"A-JOC  ·  "<<a.downmix<<" downmix signals to "<<a.upmix<<" objects";
                e.label("kind","ajoc");
                e.number("downmix",a.downmix);
                e.number("objects",a.upmix);
                e.flag("static_downmix",a.staticDownmix);
            } else {
                text<<"Direct objects  ·  "<<a.objects;
                e.label("kind","objects");
                e.number("objects",a.objects);
            }
            if (a.kind!=Kind::channel) {
                e.flag("lfe",a.lfe);
                if (a.lfe) text<<" + LFE";
            }
            if (a.sampleMultiplier>1) text<<"  ·  "<<f.baseHz*a.sampleMultiplier<<" Hz";
            elements.add(e.str());
        }
        group.raw("audio",elements.str());
        groups.add(group.str());
    }
    root.raw("presentations",presentations.str());
    root.raw("groups",groups.str());
}

std::string describeService(const TransportService& service,std::ostream& text) {
    Object row;
    List languages;
    row.number("program",service.program);
    row.number("pmt_pid",service.pmtPid);
    row.number("pid",service.pid);
    row.flag("ac4_descriptor",service.descriptor);
    row.flag("ac4_registration",service.registration);
    row.flag("payload_detected",service.payload);
    text<<"\nProgramme "<<service.program<<"  ·  PMT "<<service.pmtPid<<"  ·  PID "<<service.pid;
    for (const auto& language:service.languages) {
        Object item;
        item.label("code",language.code);
        item.number("audio_type",language.audioType);
        languages.add(item.str());
        text<<"  ·  "<<language.code<<" (type "<<language.audioType<<")";
    }
    if (service.descriptor) text<<"  ·  AC-4 descriptor";
    if (service.registration) text<<"  ·  AC-4 registration";
    text<<(service.payload?"  ·  sync prefix":"  ·  no clear sync prefix");
    row.raw("languages",languages.str());
    return row.str();
}
}

std::string inspectTransport(const TransportMap& map,bool json) {
    Object root;
    List pids,services;
    std::ostringstream text;
    root.label("container","MPEG-TS");
    root.number("packet_size",map.packetSize);
    root.number("head_bytes",map.head);
    root.number("tail_bytes",map.tail);
    root.number("psi_errors",map.psiErrors);
    root.flag("pat_complete",map.patComplete);
    root.flag("mapping_changed",map.mappingChanged);
    text<<"MPEG-TS  ·  "<<map.packetSize<<"-byte packets";
    if (map.head || map.tail) text<<"  ·  trimmed "<<map.head<<" leading and "<<map.tail<<" trailing bytes";
    text<<"\nCandidate PIDs";
    for (auto pid:map.candidates) {
        text<<' '<<pid;
        pids.add(std::to_string(pid));
    }
    for (const auto& service:map.services) services.add(describeService(service,text));
    if (map.psiErrors) text<<"\nProgramme table errors  "<<map.psiErrors;
    if (map.mappingChanged) text<<"\nTransport mapping changed during capture.";
    else if (!map.patComplete) text<<"\nNo complete current programme association table.";
    text<<"\nUse --pid N";
    if (!map.services.empty()) text<<" or --program N [--language eng]";
    text<<" to inspect the selected stream.";
    root.raw("candidate_pids",pids.str());
    root.raw("services",services.str());
    return json?root.str():text.str();
}

std::string inspect(const VAC4Reader& input,bool raw,bool json,
                    const Transport* capture,const TransportService* service) {
    auto pid=capture?std::optional(capture->pid):std::nullopt;
    detail::PacketReader packets(input);
    std::optional<Frame> first,previous;
    std::vector<uint8_t> payload,storage;
    uint64_t duration=0;
    unsigned frames=0,independent=0,protectedFrames=0,changes=0,repaired=0;
    std::optional<Dsi> description;
    unsigned edits=0;
    uint64_t editedDuration=0;
    bool clockChange=false;
    auto visit=[&](detail::PacketLocation packet) {
        require(++frames<=1000000,Error::limit);
        auto unit=packets.payload(packet,storage);
        auto f=parse(unit,previous?&*previous:nullptr);
        if (!first) {
            first=f;
            // Metadata reporting uses only the first payload. The remaining
            // packets reuse a single buffer, including for CRC verification.
            payload.assign(unit.begin(),unit.end());
        }
        clockChange|=f.baseHz!=first->baseHz || f.rate!=first->rate;
        duration+=f.samples;
        independent+=f.independent;
        changes+=f.sourceChange;
        previous=std::move(f);
    };
    if (raw) {
        while (auto packet=packets.next()) {
            protectedFrames+=packet->crc;
            visit(*packet);
        }
    } else {
        auto track=movieReader(input,SyncPolicy::fromToc);
        repaired=track.repaired;
        description=std::move(track.info);
        edits=unsigned(track.edits.size());
        for (auto& edit:track.edits) editedDuration+=edit.length;
        for (auto& s:track.samples) visit({s.offset,s.size});
    }
    require(first.has_value(),Error::truncated);
    const auto& f=*first;
    Object root;
    std::ostringstream text;
    auto container=pid?"MPEG-TS":raw?"AC-4 sync":"MP4";
    text<<container<<"  ·  bitstream v"<<f.version;
    if (pid) text<<"  ·  PID "<<*pid;
    text<<"  ·  "<<f.baseHz<<" Hz  ·  "<<std::setprecision(7)<<frameRate(f)<<" fps\n"
        <<frames<<" frames  ·  "<<independent<<" independent  ·  "<<duration<<" coded samples"
        <<"  ·  "<<changes<<" counter discontinuities\n";
    if (raw) text<<"CRC  "<<protectedFrames<<" protected frames verified";
    else text<<"Protection  clear track, no sync wrapper";
    if (capture) {
        root.number("packet_size",capture->packetSize);
        root.number("head_bytes",capture->head);
        root.number("tail_bytes",capture->tail);
        root.number("pes_packets",capture->pes);
        root.number("duplicate_packets",capture->duplicates);
        root.number("skipped_frames",capture->skipped);
        root.number("pes_fragments",capture->fragments);
        text<<"\n"<<capture->packetSize<<"-byte packets  ·  "<<capture->pes<<" PES  ·  "
            <<capture->duplicates<<" duplicate packets";
        if (service) root.raw("service",describeService(*service,text));
    }
    if (repaired) text<<"\nWarning  "<<repaired<<" track flags disagree with the TOC. Use --repair-sync.";
    if (description) {
        List entries;
        text<<"\ndac4 v"<<description->version<<"  ·  "<<edits<<" edits";
        for (const auto& p:description->presentations) {
            Object row;
            row.number("version",p.version);
            row.nullable("id",p.id);
            row.nullable("channel_mode",p.channelMode);
            row.flag("enabled",p.enabled);
            row.flag("understood",p.understood);
            entries.add(row.str());
            text<<"\n    Description v"<<p.version;
            if (p.id) text<<"  ·  ID "<<*p.id;
            if (p.channelMode) text<<"  ·  "<<modeName(*p.channelMode);
            if (!p.understood) text<<"  ·  unparsed";
        }
        root.number("dac4_version",description->version);
        root.number("edits",edits);
        root.number("edited_base_samples",edits?editedDuration:duration);
        root.raw("descriptions",entries.str());
    }
    if (clockChange) text<<"\nClock changes detected. Rates shown for frame 0.";
    root.flag("clock_change",clockChange);
    text<<"\nMetadata at frame 0  ·  "<<f.presentations.size()<<" presentations  ·  "<<f.groups.size()<<" groups";
    root.label("container",container);
    root.nullable("pid",pid);
    root.number("bitstream_version",f.version);
    root.number("base_hz",f.baseHz);
    root.number("frame_rate",frameRate(f));
    root.number("rate_index",f.rate);
    root.number("frames",frames);
    root.number("independent_frames",independent);
    root.number("counter_discontinuities",changes);
    root.number("coded_samples",duration);
    root.number("metadata_frame",0);
    root.number("sequence",f.sequence);
    root.number("sync_flag_conflicts",repaired);
    root.label("protection",raw?"sync":"clear");
    root.number("crc_verified_frames",protectedFrames);
    describe(root,text,f,payload);
    return json?root.str():text.str();
}
}
