#include "output.hpp"
#include <algorithm>
#include <array>
#include "inspect.hpp"
#include "verify.hpp"
#include "wave.hpp"
#include "ts.hpp"
#include "status.hpp"
#include "controls.hpp"
#include <cerrno>
#include <cmath>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace ac4;
using Data=std::vector<uint8_t>;
using namespace std::literals;
constexpr auto help=R"(ac4 0.1.0  ·  Stageweft AC-4 decoder and speaker renderer

  ac4 info INPUT [--json]                  Read headers and metadata
  ac4 decode INPUT OUT.wav                 Decode the channel presentation
  ac4 render INPUT OUT.wav --layout ROOM   Mix objects or fold channels to stereo
  ac4 verify INPUT [--layout ROOM]         Check finite PCM, exact seeks and EOF
  ac4 extract INPUT OUT.ac4                Save the selected transport payload

Transport    --pid N | --program N [--language eng]
Capture      --edges              trim incomplete capture edges explicitly
Selection    --index N | --id N   presentation index (default 0) or bitstream ID
Objects      --layout 5.1|7.1.4|9.1.6 [--group N] [--target N]
Channels     --layout stereo [--stereo-method signalled|left-right|matrix|weighted-matrix]
Loudness     --target-db -24  --realtime  --drc [--headphones]
Dialogue     --enhance-db N  --dialogue-db N  --associated-db N
Verify       --seek-points N      learn 0 to 8 exact decoder states
Interval     --start N [--count N]  sample frames on the output clock
Seeking      --fast [--preroll N]  approximate, for decode and render
Movement     --fade linear-gain|linear-power  (default linear-gain)
Options      --core  --join RAW  --repair-sync  --default-pan
Stereo       --dsi-stereo | --dsi-from MP4
Tables       --tables DIR  (default AC4_TABLES or .build)

WAV is interleaved float32. Use a new output path. No command plays audio.
)";

struct Usage : std::runtime_error { using std::runtime_error::runtime_error; };
void check(bool ok,const char* reason) { if (!ok) throw Usage(reason); }
template<class T> T number(std::string_view arg) {
    T result{};
    auto [ptr,error]=std::from_chars(arg.begin(),arg.end(),result);
    check(error==std::errc{} && ptr==arg.end(),"Expected a nonnegative decimal integer.");
    return result;
}

double decibels(const char* arg) {
    std::string_view token(arg);
    check(!token.empty() && token.find_first_not_of("0123456789.-+")==token.npos,"Expected a decimal dB value.");
    errno=0;
    char* end=nullptr;
    const auto value=std::strtod(arg,&end);
    check(!errno && !*end && std::isfinite(value),"Expected a decimal dB value.");
    return value;
}

struct Command {
    std::string_view action;
    const char *input=nullptr,*output=nullptr,*companion=nullptr,*join=nullptr;
    std::string tables=".build";
    std::optional<unsigned> pid,program,index,id,group,target,preroll;
    std::string language;
    std::optional<uint64_t> start,count;
    bool json{},edges{},repair{},stereo{},pan{},fast{},power{},fade{},core{};
    unsigned layout{};
    VAC4Playback playback{};

    Command(int argc,char** argv):action(argv[1]) {
        bool write=action=="render" || action=="decode";
        bool media=write || action=="verify";
        check(media || action=="info" || action=="extract","Unknown command.");
        if (auto path=std::getenv("AC4_TABLES");path && *path) tables=path;
        std::vector<std::string_view> seen;
        for (int i=2;i<argc;++i) {
            std::string_view arg=argv[i];
            if (!arg.starts_with("--")) {
                if (!input) input=argv[i];
                else if (!output && (write || action=="extract")) output=argv[i];
                else throw Usage("Unexpected extra path.");
                continue;
            }
            check(std::find(seen.begin(),seen.end(),arg)==seen.end(),"Duplicate option.");
            seen.push_back(arg);
            auto next=[&] {
                check(++i<argc && !std::string_view(argv[i]).starts_with("--"),"Missing option value.");
                return argv[i];
            };
            auto n=[&] {return number<unsigned>(next());};
            if (arg=="--pid") pid=n();
            else if (arg=="--program") program=n();
            else if (arg=="--language") {
                language=next();
                check(language.size()==3,"Use a three-letter ISO 639 language code.");
                for (auto& c:language) {
                    if (c>='A' && c<='Z') c+='a'-'A';
                    check(c>='a' && c<='z',"Use a three-letter ISO 639 language code.");
                }
            } else if (arg=="--edges") edges=true;
            else if (action=="info" && arg=="--json") json=true;
            else if (!media) throw Usage("Option unavailable for this command.");
            else if (arg=="--tables") tables=next();
            else if (arg=="--index") index=n();
            else if (arg=="--id") id=n();
            else if (arg=="--group") group=n();
            else if (arg=="--target") target=n();
            else if (arg=="--dsi-from") companion=next();
            else if (arg=="--dsi-stereo") stereo=true;
            else if (arg=="--default-pan") pan=true;
            else if (arg=="--core") core=true;
            else if (arg=="--target-db") {
                playback.flags|=VAC4_LEVEL;
                playback.target_db=decibels(next());
            } else if (arg=="--realtime") playback.flags|=VAC4_REAL_TIME;
            else if (arg=="--drc") playback.flags|=VAC4_DYNAMICS;
            else if (arg=="--headphones") playback.flags|=VAC4_HEADPHONES;
            else if (arg=="--enhance-db") playback.enhancement_db=decibels(next());
            else if (arg=="--dialogue-db") playback.dialogue_db=decibels(next());
            else if (arg=="--associated-db") playback.associated_db=decibels(next());
            else if (action=="verify" && arg=="--seek-points") playback.seek_points=n();
            else if (arg=="--stereo-method") {
                std::string_view method=next();
                playback.flags|=VAC4_STEREO;
                playback.stereo_method=method=="signalled"?0:method=="left-right"?1:method=="matrix"?2:
                                       method=="weighted-matrix"?3:4;
                check(playback.stereo_method<=3,"Unknown stereo method.");
            } else if (arg=="--repair-sync") repair=true;
            else if (arg=="--join") join=next();
            else if (write && arg=="--start") start=number<uint64_t>(next());
            else if (write && arg=="--count") count=number<uint64_t>(next());
            else if (write && arg=="--fast") fast=true;
            else if (write && arg=="--preroll") preroll=n();
            else if (arg=="--layout" && action!="decode") {
                std::string_view room=next();
                layout=room=="5.1"?6:room=="7.1.4"?12:room=="9.1.6"?16:room=="stereo"?2:0;
                check(layout,"Unknown output layout.");
            } else if (arg=="--fade") {
                std::string_view rule=next();
                check(rule=="linear-power" || rule=="linear-gain","Unknown fade law.");
                fade=true;
                power=rule=="linear-power";
            } else throw Usage("Unknown option for this command.");
        }
        check(input,"Missing input path.");
        check(!(write || action=="extract") || output,"Missing output path.");
        check(!pid || (*pid && *pid<8191),"Invalid PID.");
        check(!program || (*program && *program<=65535),"Invalid transport programme number.");
        check(!program || !pid,"Choose --pid or --program.");
        check(language.empty() || program,"--language requires --program.");
        check(!edges || pid || program || action=="info","--edges requires a transport selection.");
        check(action!="extract" || pid || program,"Specify --pid or --program for extract.");
        check(action!="render" || layout,"Choose --layout for render.");
        check(!preroll || fast,"--preroll requires --fast.");
        check(!index || (!id && !group),"Choose one presentation.");
        check(!group || !join,"Use a presentation for joined streams.");
        check(layout>2 || (!group && !target && !fade),"Object controls require a speaker layout.");
        check(layout<=2 || !pan,"--default-pan applies to channel mixes.");
        check(layout==2 || !(playback.flags&VAC4_STEREO),"--stereo-method requires --layout stereo.");
        if (layout==2) playback.flags|=VAC4_STEREO;
        if (id) playback.flags|=VAC4_BY_ID;
        if (target) {
            playback.flags|=VAC4_OBJECT_TARGET;
            playback.object_target=*target;
        }
        VAC4Options options{};
        if (layout>2) options.render_channels=layout;
        if (stereo || companion) options.flags=VAC4_DSI_STEREO;
        if (auto error=detail::playbackError(playback,options)) throw Usage(error);
        check(!group || !detail::levelControlsRequested(playback),"Use a complete presentation for level or dialogue controls.");
        check(!(companion || stereo) || (!index && !id && layout<=2 && !join && !(companion && stereo)),
              "Stereo description requires a single channel presentation.");
    }
};

cli::InputFile openMedia(const char* path) {
    try { return cli::InputFile(path); }
    catch (Error e) {
        if (e==Error::container) throw std::runtime_error("Cannot open input as a regular file.");
        throw;
    }
}

Data readMedia(const char* path,size_t limit=cli::fileLimit) {
    return openMedia(path).load(limit);
}

Dsi pairedDescription(Bytes raw,Bytes source,SyncPolicy policy) {
    auto frames=scanRaw(raw).frames;
    auto track=movie(source,policy);
    auto mismatch=[] {throw std::runtime_error("The companion MP4 must contain exactly the same AC-4 payloads.");};
    if (frames.size()!=track.samples.size()) mismatch();
    for (size_t i=0;i<frames.size();++i) {
        auto a=raw.subspan(frames[i].offset,frames[i].size);
        auto b=source.subspan(track.samples[i].offset,track.samples[i].size);
        if (!std::equal(a.begin(),a.end(),b.begin(),b.end())) mismatch();
    }
    return std::move(track.info);
}

Timeline::Decoder select(const Command& cmd,Bytes input,const Window& options) {
    auto load=[&](const char* key,size_t size) {
        try {
            auto data=cli::readInput((cmd.tables+"/"+key).c_str(),size);
            if (data.size()==size) return data;
        } catch (Error) {}
        throw std::runtime_error(std::string("Missing or invalid table '")+key+
            "'. Run python3 tools/books.py --fetch or set --tables DIR.");
    };
    auto books=load("books",MusicAsf::packSize),qmf=load("qmf",5120);
    auto aspx=load("aspx",13040),acpl=load("acpl",AcplTables::packSize);
    if (cmd.layout>2) {
        ObjectProgram program(books,qmf,aspx,acpl,load("ajoc",AjocTables::packSize),
            load("oamd",OamdTables::packSize),load("isf",IsfPlan::packSize),cmd.group.value_or(0),cmd.layout);
        if (cmd.group) {
            if (cmd.id) program.selectId(*cmd.id);
        } else if (cmd.id) program.selectPresentationId(*cmd.id);
        else program.selectPresentationIndex(cmd.index.value_or(0));
        if (cmd.target) program.selectTarget(*cmd.target);
        if (cmd.core) program.selectCore();
        if (!cmd.group) program.configure(detail::objectControls(cmd.playback));
        if (cmd.power) program.useLinearPower();
        return program;
    }
    Music music(books,qmf,aspx,acpl);
    if (cmd.pan) music.recoverDialoguePan();
    if (cmd.core) music.selectCore();
    if (cmd.companion) music.selectDsiStereo(pairedDescription(input,readMedia(cmd.companion),options.sync));
    else if (cmd.id) music.selectId(*cmd.id);
    else if (!cmd.stereo) music.selectIndex(cmd.index.value_or(0));
    if (auto mix=detail::channelControls(cmd.playback))
        music.configure(load("metadata",ToolTables::packSize),*mix);
    return music;
}

TransportService chooseService(const TransportMap& map,const Command& cmd) {
    if (map.mappingChanged)
        throw std::runtime_error("Transport mapping changed during capture. Check the recording and choose --pid.");
    if (!map.patComplete)
        throw std::runtime_error("No complete current programme association table. Check candidate PIDs with ac4 info.");
    const TransportService* selected=nullptr;
    for (const auto& entry:map.services) {
        if (entry.program!=*cmd.program || !entry.payload) continue;
        if (!cmd.language.empty() && std::none_of(entry.languages.begin(),entry.languages.end(),
            [&](const auto& language){return language.code==cmd.language;})) continue;
        if (selected) throw std::runtime_error("Several AC-4 PIDs match. Use --language or select --pid explicitly.");
        selected=&entry;
    }
    if (!selected) throw std::runtime_error("No matching clear AC-4 PID found. Check programmes and languages with ac4 info.");
    return *selected;
}

bool looksLikeTransport(Bytes bytes,std::string_view path) {
    if (bytes.size()>=188 && bytes.front()==0x47) return true;
    if (rawPrefix(bytes) && (path.ends_with(".ac4") || path.ends_with(".AC4"))) return false;
    if (bytes.size()>=192 && bytes[4]==0x47 && (bytes.size()==192 ||
        (bytes.size()>=384 && bytes[196]==0x47))) return true;
    auto dot=path.find_last_of('.');
    if (dot==path.npos) return false;
    std::string ext(path.substr(dot));
    for (char& c:ext) if (c>='A' && c<='Z') c+='a'-'A';
    return ext==".ts" || ext==".m2ts" || ext==".mts" || ext==".trp";
}

void run(const Command& cmd) {
    auto input=openMedia(cmd.input);
    Data bytes;
    bool streaming=false;
    Window window;
    if (cmd.pid || cmd.program) {
        std::optional<TransportService> service;
        if (cmd.program) service=chooseService(transportMapReader(input.reader(),cmd.edges),cmd);
        const unsigned pid=service?service->pid:*cmd.pid;
        Transport result;
        try {
            result=transportExtractReader(input.reader(),pid,cmd.edges);
        } catch (Error error) {
            if (error!=Error::badSync) throw;
            throw std::runtime_error("Lost sync while extracting PID "+std::to_string(pid)+
                                     ". Check packet continuity and AC-4 frame boundaries.");
        }
        bytes=std::move(result.stream);
        if (cmd.edges) {
            std::cerr<<"Trimmed "<<result.skipped<<" dependent frames and "<<result.fragments
                     <<" PES fragments. Removed "<<result.head<<" leading and "<<result.tail<<" trailing bytes.\n";
        }
        if (cmd.action=="extract") {
            cli::saveBytes(cmd.output,std::as_bytes(Bytes(bytes)));
            return;
        }
        if (cmd.action=="info") {
            VAC4Reader io{};
            io.context=&bytes;
            io.size=bytes.size();
            io.read_at=[](void* context,uint64_t at,uint8_t* out,size_t size) {
                const auto& data=*static_cast<const Data*>(context);
                if (at>data.size() || size>data.size()-at) return size_t(0);
                std::memcpy(out,data.data()+at,size);
                return size;
            };
            std::cout<<cli::inspect(io,true,cmd.json,&result,service?&*service:nullptr)<<'\n';
            return;
        }
    } else if (cmd.action=="info") {
        std::array<uint8_t,384> probe{};
        const auto count=std::min<uint64_t>(input.size,probe.size());
        if (input.readAt(0,probe.data(),count)!=count) throw Error::truncated;
        if (cmd.edges || looksLikeTransport(Bytes(probe).first(count),cmd.input))
            std::cout<<cli::inspectTransport(transportMapReader(input.reader(),cmd.edges),cmd.json)<<'\n';
        else std::cout<<cli::inspect(input.reader(),rawPrefix(Bytes(probe).first(count)),cmd.json)<<'\n';
        return;
    } else if (input.size>cli::fileLimit && !cmd.join && !cmd.companion) {
        // Joined streams and paired descriptions require byte comparison.
        // Single large files can stay on disk through verification and export.
        std::array<uint8_t,3> prefix{};
        if (input.readAt(0,prefix.data(),prefix.size())!=prefix.size()) throw Error::truncated;
        window.readerMP4=!rawPrefix(prefix);
        streaming=true;
    } else bytes=input.load();
    if (cmd.repair) window.sync=SyncPolicy::fromToc;
    window.dsiStereo=cmd.stereo;
    window.seekPoints=cmd.playback.seek_points;
    auto decoder=select(cmd,bytes,window);
    Data joined;
    if (cmd.join) joined=readMedia(cmd.join,cli::fileLimit-bytes.size());
    auto stream=streaming?Timeline(input.reader(),std::move(decoder),window):
                          Timeline(std::move(bytes),std::move(decoder),window,std::move(joined));
    if (cmd.action=="verify") {
        cli::verify(stream);
        if (window.seekPoints) {
            const auto progress=stream.progress();
            std::cout<<"units_decoded="<<progress.units_decoded<<" points_saved="<<progress.points_saved
                     <<" cache_hits="<<progress.cache_hits<<'\n';
        }
        return;
    }
    auto start=cmd.start.value_or(0);
    check(start<stream.length(),"Start is beyond the last sample.");
    auto frames=cmd.count.value_or(stream.length()-start);
    check(frames && frames<=stream.length()-start,"Requested interval exceeds the available audio.");
    if (cmd.fast) {
        auto settled=stream.startApproximate(start,cmd.preroll.value_or(VAC4_DEFAULT_PREROLL));
        std::cout<<"approximate settling_frames="<<settled<<' ';
    }
    cli::wave(cmd.output,stream,start,frames,cmd.layout);
    std::cout<<"samples="<<frames<<" channels="<<stream.channelCount()<<" hz="<<stream.sampleRate()<<'\n';
}
}

int main(int argc,char** argv) try {
    if (argc<2 || std::string_view(argv[1])=="--help" || (argc==3 && std::string_view(argv[2])=="--help")) {
        std::cout<<help;
        return argc<2?2:0;
    }
    if (argc==2 && std::string_view(argv[1])=="--version") {
        std::cout<<"ac4 0.1.0\n";
        return 0;
    }
    run(Command(argc,argv));
    return 0;
} catch (const Usage& e) {
    std::cerr<<"ac4: "<<e.what()<<" See ac4 --help.\n";
    return 2;
} catch (VAC4Status e) {
    std::cerr<<"ac4: "<<vac4_status_message(e)<<'\n';
    return 1;
} catch (ac4::Error e) {
    std::cerr<<"ac4: "<<vac4_status_message(ac4::status(e))<<'\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr<<"ac4: "<<e.what()<<'\n';
    return 1;
}
