#include "output.hpp"
#include <algorithm>
#include "inspect.hpp"
#include "verify.hpp"
#include "wave.hpp"
#include "ts.hpp"
#include "status.hpp"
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
constexpr auto help=R"(ac4 0.1.0  ·  AC-4 decoder and speaker renderer

  ac4 info INPUT [--json]                  Read headers and metadata
  ac4 decode INPUT OUT.wav                 Decode the channel presentation
  ac4 render INPUT OUT.wav --layout ROOM   Mix objects or fold channels to stereo
  ac4 verify INPUT [--layout ROOM]         Check finite PCM, exact seeks and EOF
  ac4 extract INPUT OUT.ac4 --pid N        Save a transport payload

Transport    --pid N [--edges]    trim incomplete capture edges explicitly
Selection    --index N | --id N   presentation index (default 0) or bitstream ID
Objects      --layout 5.1|7.1.4|9.1.6 [--group N] [--target N]
Channels     --layout stereo      for render or verify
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

struct Command {
    std::string_view action;
    const char *input=nullptr,*output=nullptr,*companion=nullptr,*join=nullptr;
    std::string tables=".build";
    std::optional<unsigned> pid,index,id,group,target,preroll;
    std::optional<uint64_t> start,count;
    bool json{},edges{},repair{},stereo{},pan{},fast{},power{},fade{},core{};
    unsigned layout{};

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
            else if (arg=="--edges") edges=true;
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
            else if (arg=="--repair-sync") repair=true;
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
        check(!pid || *pid<8191,"Invalid PID.");
        check(!edges || pid || action=="info","--edges requires a transport PID.");
        check(action!="extract" || pid,"Specify --pid for extract.");
        check(action!="render" || layout,"Choose --layout for render.");
        check(!preroll || fast,"--preroll requires --fast.");
        check(!index || (!id && !group),"Choose one presentation.");
        check(!group || !join,"Use a presentation for joined streams.");
        check(layout>2 || (!group && !target && !fade),"Object controls require a speaker layout.");
        check(layout<=2 || !pan,"--default-pan applies to channel mixes.");
        check(!(companion || stereo) || (!index && !id && layout<=2 && !join && !(companion && stereo)),
              "Stereo description requires a single channel presentation.");
    }
};

Data readMedia(const char* path,size_t limit=cli::fileLimit) {
    try { return cli::readInput(path,limit); }
    catch (Error e) {
        if (e==Error::container) throw std::runtime_error("Cannot open input as a regular file.");
        throw;
    }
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
        if (cmd.power) program.useLinearPower();
        return program;
    }
    Music music(books,qmf,aspx,acpl);
    if (cmd.pan) music.recoverDialoguePan();
    if (cmd.core) music.selectCore();
    if (cmd.companion) music.selectDsiStereo(pairedDescription(input,readMedia(cmd.companion),options.sync));
    else if (cmd.id) music.selectId(*cmd.id);
    else if (!cmd.stereo) music.selectIndex(cmd.index.value_or(0));
    if (cmd.layout==2) {
        PlaybackOptions mix;
        mix.stereo=0;
        music.configure(load("metadata",ToolTables::packSize),mix);
    }
    return music;
}

void run(const Command& cmd) {
    auto bytes=readMedia(cmd.input);
    if (cmd.pid) {
        auto result=transportExtract(bytes,*cmd.pid,cmd.edges);
        bytes=std::move(result.stream);
        if (cmd.edges) {
            auto units=scanRaw(bytes).frames;
            auto found=std::find_if(units.begin(),units.end(),[](const auto& u){return u.independent;});
            if (found==units.end()) throw std::runtime_error("Capture contains no independent frame.");
            const auto skipped=found-units.begin();
            if (skipped) {
                size_t offset=0;
                for (auto i=0;i<skipped;++i) offset+=ac4::sync(Bytes(bytes).subspan(offset)).total;
                bytes.erase(bytes.begin(),bytes.begin()+offset);
            }
            std::cerr<<"Trimmed "<<skipped<<" dependent frames and "<<result.fragments<<" PES fragments.\n";
        }
        if (cmd.action=="extract") {
            cli::saveBytes(cmd.output,std::as_bytes(Bytes(bytes)));
            return;
        }
    } else if (cmd.action=="info" && !rawPrefix(bytes) &&
              (cmd.edges || (bytes.size()>=188 && bytes.front()==0x47) ||
               std::string_view(cmd.input).ends_with(".ts"))) {
        auto pids=transportCandidates(bytes,cmd.edges);
        std::cout<<(cmd.json?"{\"container\":\"MPEG-TS\",\"candidate_pids\":[":"Candidate PIDs");
        for (size_t i=0;i<pids.size();++i) std::cout<<(cmd.json?(i?",":""):" ")<<pids[i];
        std::cout<<(cmd.json?"]}\n":"\nUse --pid N to inspect a programme.\n");
        return;
    }
    if (cmd.action=="info") {
        std::cout<<cli::inspect(bytes,cmd.json,cmd.pid)<<'\n';
        return;
    }
    Window window;
    if (cmd.repair) window.sync=SyncPolicy::fromToc;
    window.dsiStereo=cmd.stereo;
    auto decoder=select(cmd,bytes,window);
    Data joined;
    if (cmd.join) joined=readMedia(cmd.join,cli::fileLimit-bytes.size());
    Timeline stream(std::move(bytes),std::move(decoder),window,std::move(joined));
    if (cmd.action=="verify") { cli::verify(stream); return; }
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
} catch (ac4::Error e) {
    std::cerr<<"ac4: "<<vac4_status_message(ac4::status(e))<<'\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr<<"ac4: "<<e.what()<<'\n';
    return 1;
}
