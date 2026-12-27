// language: C++, file: app/src/main/cpp/memfd_loader.cpp
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <unistd.h>
#include <dlfcn.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <android/log.h>
#include <android/dlext.h>   // for android_dlopen_ext, android_dlextinfo
#include <sys/stat.h>        // for fchmod
#include "syscall_raw.h"

#define TAG "mfd"

#ifndef AGENT_KEY
#define AGENT_KEY 0x4F2A9C1E5B8D7F33ULL
#endif

static uint64_t derive_key() {
    return AGENT_KEY;
}

static inline void splitmix(uint64_t* s) {
    uint64_t z = (*s += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    *s = z ^ (z >> 31);
}

static const char* random_memfd_name() {
    static char name[16] = {0};
    if (name[0]) return name;
    int fd = (int) raw_syscall3(RS_OPENAT, -100, (long) "/dev/urandom", 0);
    uint8_t b[12] = {0};
    if (fd >= 0) {
        raw_syscall3(RS_READ, fd, (long) b, 12);
        raw_syscall1(RS_CLOSE, fd);
    }
    static const char alphabet[] = "abcdefghijklmnopqrstuvwxyz0123456789";
    for (int i = 0; i < 12; i++) name[i] = alphabet[b[i] % 36];
    name[12] = 0;
    return name;
}

extern "C" void* phantom_dlopen_mem(const uint8_t* enc, size_t sz, const char* name) {
    (void) name;
    if (!enc || sz < 64) return nullptr;

    uint8_t* dec = (uint8_t*) malloc(sz);
    if (!dec) return nullptr;
    memcpy(dec, enc, sz);

    uint64_t state = derive_key() ^ 0xA5A5A5A5A5A5A5A5ULL;
    for (size_t i = 0; i < sz; ++i) {
        splitmix(&state);
        dec[i] ^= (uint8_t)(state & 0xFF);
    }

    if (dec[0] != 0x7F || dec[1] != 'E' || dec[2] != 'L' || dec[3] != 'F') {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "ELF magic mismatch");
        free(dec);
        return nullptr;
    }

    const char* mname = random_memfd_name();
    // MFD_CLOEXEC (0x0001) | MFD_ALLOW_SEALING (0x0002)
    long fd_l = raw_syscall2(RS_MEMFD_CREATE, (long) mname, 0x0003);
    if (fd_l < 0) { free(dec); return nullptr; }
    int fd = (int) fd_l;

    size_t off = 0;
    while (off < sz) {
        long w = raw_syscall3(RS_WRITE, fd, (long)(dec + off), (long)(sz - off));
        if (w <= 0) {
            raw_syscall1(RS_CLOSE, fd);
            free(dec);
            return nullptr;
        }
        off += (size_t) w;
    }
    free(dec);
    // Reset file offset to 0 so the linker can read the ELF from the start
    raw_syscall3(RS_LSEEK, fd, 0, 0);
    // Mark the memfd as executable
    fchmod(fd, 0755);

    // Preferred: android_dlopen_ext with ANDROID_DLEXT_USE_LIBRARY_FD
    android_dlextinfo info;
    memset(&info, 0, sizeof(info));
    info.flags = ANDROID_DLEXT_USE_LIBRARY_FD;
    info.library_fd = fd;

    void* h = android_dlopen_ext("libphantom_ext.so", RTLD_NOW | RTLD_LOCAL, &info);
    raw_syscall1(RS_CLOSE, fd);

    if (!h) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "android_dlopen_ext failed: %s", dlerror());
    }
    return h;
}
