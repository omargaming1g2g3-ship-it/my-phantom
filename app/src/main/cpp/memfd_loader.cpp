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
#include "syscall_raw.h"

#define TAG "mfd"

static uint64_t derive_key() {
    return 0x4F2A9C1E5B8D7F33ULL;
}

static inline void splitmix(uint64_t* s) {
    uint64_t z = (*s += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    *s = z ^ (z >> 31);
}

extern "C" void* phantom_dlopen_mem(const uint8_t* enc, size_t sz, const char* name) {
    (void) name;  // ignored — we always use a benign memfd name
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

    // benign memfd name — looks like an Android JIT cache
    long fd_l = raw_syscall2(RS_MEMFD_CREATE, (long) "jit-cache", 0);
    if (fd_l < 0) { free(dec); return nullptr; }
    int fd = (int) fd_l;

    size_t off = 0;
    while (off < sz) {
        long w = raw_syscall3(RS_WRITE, fd, (long)(dec + off), (long)(sz - off));
        if (w <= 0) { raw_syscall1(RS_CLOSE, fd); free(dec); return nullptr; }
        off += (size_t) w;
    }
    free(dec);
    raw_syscall3(RS_LSEEK, fd, 0, 0);

    char path[64];
    snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
    void* h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    raw_syscall1(RS_CLOSE, fd);
    if (!h) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "dlopen failed: %s", dlerror());
    }
    return h;
}
