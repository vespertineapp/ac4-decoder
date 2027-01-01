#pragma once
#include "ac4.hpp"
#include "vespertine_ac4.h"
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ac4::cli {
constexpr size_t fileLimit = 256u << 20;
struct File {
    int fd;
    ~File() { if (fd >= 0) close(fd); }
};
struct InputFile {
    File file{-1};
    uint64_t size{};
    explicit InputFile(const char* name) {
        struct stat metadata{};
        if (stat(name,&metadata) || !S_ISREG(metadata.st_mode)) throw Error::container;
        file.fd=open(name,O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (file.fd<0 || fstat(file.fd,&metadata) || !S_ISREG(metadata.st_mode)) throw Error::container;
        if (metadata.st_size<=0) throw Error::truncated;
        size=uint64_t(metadata.st_size);
    }
    InputFile(const InputFile&)=delete;
    InputFile& operator=(const InputFile&)=delete;

    size_t readAt(uint64_t offset,uint8_t* dst,size_t count) const noexcept {
        if (offset>size || count>size-offset) return 0;
        for (size_t pos=0;pos<count;) {
            auto amount=pread(file.fd,dst+pos,count-pos,off_t(offset+pos));
            if (amount<0 && errno==EINTR) continue;
            if (amount<=0) return pos;
            pos+=size_t(amount);
        }
        return count;
    }
    VAC4Reader reader() {
        VAC4Reader io{};
        io.context=this;
        io.size=size;
        io.read_at=[](void* file,uint64_t offset,uint8_t* dst,size_t count) {
            return static_cast<InputFile*>(file)->readAt(offset,dst,count);
        };
        return io;
    }
    std::vector<uint8_t> load(size_t limit=fileLimit) const {
        if (size>limit) throw Error::limit;
        std::vector<uint8_t> data(static_cast<size_t>(size));
        if (readAt(0,data.data(),data.size())!=data.size()) throw Error::truncated;
        return data;
    }
};
inline std::vector<uint8_t> readInput(const char* name,size_t limit=fileLimit) {
    return InputFile(name).load(limit);
}
}
