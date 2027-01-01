// Worker for cold_seek.py. One indexed reader per cut, no audio device.
#include <vespertine_ac4.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {
using Handle=std::unique_ptr<VAC4Decoder,decltype(&vac4_close)>;
using Clock=std::chrono::steady_clock;
constexpr unsigned window=4096;

void check(bool ok) {
    if (!ok) throw std::runtime_error("inconsistent read");
}
void check(VAC4Status rc) {
    if (rc!=VAC4_OK) throw std::runtime_error(vac4_status_message(rc));
}
struct Source {
    bool mp4,stereo;
    int fd;
    uint64_t bytes,reads{};
    static size_t read(void* ctx,uint64_t at,uint8_t* dst,size_t n) {
        auto& s=*static_cast<Source*>(ctx);
        ++s.reads;
        auto got=pread(s.fd,dst,n,at);
        return got<0?0:size_t(got);
    }
    Handle open() {
        VAC4Reader r{this,bytes,read,0,nullptr,nullptr,0};
        VAC4Decoder* d=nullptr;
        VAC4Options options{};
        if (stereo) options.flags=VAC4_DSI_STEREO;
        check((mp4?vac4_open_mp4_reader:vac4_open_reader)(&r,".build",&options,&d));
        reads=0;
        return Handle(d,vac4_close);
    }
};

void measure(Source& source,unsigned cuts,std::FILE* output) {
    VAC4Info info{};
    check(vac4_describe(source.open().get(),&info));
    check(info.frames>=window*cuts && info.sample_rate==48000);
    const auto width=info.channels;
    std::vector<float> block(window*width),linear(block.size());
    std::vector<uint64_t> positions;
    for (unsigned i=1;i<=cuts;++i) {
        // Vary the offset within a sync interval. Include the last full cut.
        const unsigned weight=100*i-(i==cuts?0:i*37%51);
        positions.push_back((info.frames-window)*weight/(100*cuts));
    }
    // Keep just the test windows. The continuous control runs after timing.
    std::vector<float> exact;
    for (bool fast:{false,true}) for (auto pos:positions) {
        auto h=source.open();
        VAC4Progress progress{};
        check(vac4_progress(h.get(),&progress));
        check(!progress.units_decoded && !progress.points_saved);
        VAC4SeekResult result{};
        const auto start=Clock::now();
        if (fast) check(vac4_seek_fast(h.get(),pos,VAC4_DEFAULT_PREROLL,&result));
        else {
            check(vac4_seek(h.get(),pos));
            check(vac4_prepare(h.get(),window));
        }
        const double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        const auto reads=source.reads;
        size_t got=0;
        check(vac4_read_ready(h.get(),block.data(),block.size(),&got));
        check(got==window && reads==source.reads);
        check(vac4_progress(h.get(),&progress));
        check(progress.approximate==fast && result.approximate==fast);
        check(std::all_of(block.begin(),block.end(),[](float x){return std::isfinite(x);}));
        // A recording may be silent at a cut. The generated streams are not.
        check(source.mp4 || std::any_of(block.begin(),block.end(),[](float x){return x!=0;}));
        if (!fast) exact.insert(exact.end(),block.begin(),block.end());
        check(std::fwrite(block.data(),sizeof(float),block.size(),output)==block.size());
        std::printf("%s %llu %.6f %llu %llu %u\n",fast?"fast":"exact",
                    (unsigned long long)pos,ms,(unsigned long long)reads,
                    (unsigned long long)progress.units_decoded,result.settling_frames);
        std::fflush(stdout);
    }
    auto h=source.open();
    uint64_t at=0;
    for (size_t i=0;i<cuts;++i) {
        auto read=[&](unsigned n) {
            size_t got=0;
            check(vac4_decode_block(h.get(),linear.data(),n*width,&got));
            check(got==n);
            at+=got;
        };
        while (at<positions[i]) read(unsigned(std::min<uint64_t>(positions[i]-at,window)));
        read(window);
        check(!std::memcmp(linear.data(),exact.data()+i*linear.size(),sizeof(float)*linear.size()));
    }
    check(at==info.frames);
}
}

int main(int argc,char** argv) try {
    const std::string kind=argc==5?argv[4]:"";
    if (argc!=4 && kind!="--mp4" && kind!="--mp4-stereo") return 2;
    const auto cuts=std::atoi(argv[3]);
    check(cuts>0 && cuts<=100);
    using File=std::unique_ptr<std::FILE,decltype(&std::fclose)>;
    File input(std::fopen(argv[1],"rb"),std::fclose);
    File output(std::fopen(argv[2],"wbx"),std::fclose);
    check(input && output);
    struct stat st{};
    check(!fstat(fileno(input.get()),&st) && st.st_size>0);
    Source source{!kind.empty(),kind=="--mp4-stereo",fileno(input.get()),uint64_t(st.st_size)};
    measure(source,unsigned(cuts),output.get());
    check(std::fclose(output.release())==0);
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr,"cold seek probe failed: %s\n",e.what());
    return 1;
}
