#pragma once
#include "input.hpp"
#include <cstdio>
namespace ac4::cli {
inline bool writeAll(int fd,std::span<const std::byte> bytes) noexcept {
    while (!bytes.empty()) {
        const auto n=write(fd,bytes.data(),bytes.size());
        if (n<=0) return false;
        bytes=bytes.subspan(size_t(n));
    }
    return true;
}
template<class Write> void newFile(const char* name,Write emit) {
    int fd=open(name,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
    if (fd<0) throw Error::container;
    const bool complete=emit(fd);
    if (close(fd) || !complete) {
        std::fprintf(stderr,"I/O failure, output may be incomplete\n");
        throw Error::container;
    }
}
inline void saveBytes(const char* name,std::span<const std::byte> bytes) {
    newFile(name,[&](int fd) noexcept {return writeAll(fd,bytes);});
}
}
