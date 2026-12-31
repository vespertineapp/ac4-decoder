#pragma once
#include "ac4.hpp"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ac4::cli {
constexpr size_t fileLimit = 256u << 20;
struct File {
    int fd;
    ~File() { if (fd >= 0) close(fd); }
};
inline std::vector<uint8_t> readInput(const char* name, size_t limit = fileLimit) {
    struct stat metadata{};
    if (stat(name,&metadata) || !S_ISREG(metadata.st_mode)) throw Error::container;
    File file{open(name,O_RDONLY | O_NONBLOCK | O_CLOEXEC)};
    if (file.fd < 0 || fstat(file.fd,&metadata) || !S_ISREG(metadata.st_mode)) throw Error::container;
    if (metadata.st_size <= 0) throw Error::truncated;
    if (uint64_t(metadata.st_size) > limit) throw Error::limit;
    std::vector<uint8_t> data(size_t(metadata.st_size));
    for (size_t pos=0; pos<data.size();) {
        auto amount = read(file.fd,data.data()+pos,data.size()-pos);
        if (amount <= 0) throw Error::truncated;
        pos += size_t(amount);
    }
    return data;
}
}
