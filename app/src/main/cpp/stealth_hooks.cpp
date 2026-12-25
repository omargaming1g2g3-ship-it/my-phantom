#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <cstdarg>
#include <cstring>
#include <cstdio>
#include <cstdint>
#include <cstddef>
#include <unistd.h>
#include <sys/types.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <link.h>
#include <dirent.h>
#include <cerrno>
#include "safe_mem.h"

static bool is_hidden(const char* s) {
    if (!s) return false;
    if (strstr(s, "libhwui_ext.so")) return true;
    if (strstr(s, "libguard.so")) return true;
    if (strstr(s, "/memfd:")) return true;
    return false;
}
static bool is_maps_path(const char* p) {
    if (!p) return false;
    if (strncmp(p, "/proc/", 6) != 0) return false;
    return strstr(p, "/maps") != nullptr || strstr(p, "/smaps") != nullptr;
}
static bool is_status_path(const char* p) {
    if (!p) return false;
    if (strncmp(p, "/proc/", 6) != 0) return false;
    if (strstr(p, "/status") == nullptr) return false;
    if (strncmp(p, "/proc/self/", 11) == 0) return true;
    char pid[24];
    snprintf(pid, sizeof(pid), "/proc/%d/", getpid());
    return strncmp(p, pid, strlen(pid)) == 0;
}
static bool is_map_files_dir(const char* p) {
    if (!p) return false;
    return strstr(p, "/map_files") != nullptr;
}
static bool is_map_files_path(const char* p) {
    if (!p) return false;
    if (strncmp(p, "/proc/", 6) != 0) return false;
    return strstr(p, "/map_files/") != nullptr;
}
static bool is_net_unix_path(const char* p) {
    if (!p) return false;
    if (strncmp(p, "/proc/", 6) != 0) return false;
    return strstr(p, "/net/unix") != nullptr;
}
static void* build_trampoline(void* target) {
    void* mem = mmap(nullptr, 0x1000, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) return nullptr;
    memcpy(mem, target, 16);
    for (int i = 0; i < 4; i++) {
        uint32_t insn = *(uint32_t*) ((char*) mem + i * 4);
        if ((insn & 0x7C000000) == 0x14000000
            || (insn & 0xFF000010) == 0x54000000
            || (insn & 0x1F000000) == 0x10000000
            || (insn & 0x3B000000) == 0x18000000) {
            munmap(mem, 0x1000);
            return nullptr;
        }
    }
    uintptr_t back = (uintptr_t) target + 16;
    uintptr_t here = (uintptr_t) mem + 16;
    int64_t delta = (int64_t) back - (int64_t) here;
    if (delta < -(1LL << 27) || delta > (1LL << 27)) {
        munmap(mem, 0x1000);
        return nullptr;
    }
    *(uint32_t*) ((char*) mem + 16) = 0x14000000 | ((uint32_t) ((delta >> 2) & 0x03FFFFFF));
    if (mprotect(mem, 0x1000, PROT_READ | PROT_EXEC) != 0) {
        munmap(mem, 0x1000);
        return nullptr;
    }
    __builtin___clear_cache((char*) mem, (char*) ((uintptr_t) mem + 0x1000));
    return mem;
}
static bool install_branch(void* target, void* hook) {
    int64_t dh = (int64_t) (uintptr_t) hook - (int64_t) (uintptr_t) target;
    if (dh < -(1LL << 27) || dh > (1LL << 27)) return false;
    uintptr_t t_page = (uintptr_t) target & ~0xFFFULL;
    if (mprotect((void*) t_page, 0x1000, PROT_READ | PROT_WRITE) != 0) return false;
    *(uint32_t*) target = 0x14000000 | ((uint32_t) ((dh >> 2) & 0x03FFFFFF));
    __builtin___clear_cache((char*) target, (char*) ((uintptr_t) target + 4));
    mprotect((void*) t_page, 0x1000, PROT_READ | PROT_EXEC);
    return true;
}

static FILE* (*g_call_fopen)(const char*, const char*) = nullptr;
static FILE* (*g_call_fopen64)(const char*, const char*) = nullptr;
static int   (*g_call_open)(const char*, int, ...) = nullptr;
static int   (*g_call_open64)(const char*, int, ...) = nullptr;
static int   (*g_call_openat)(int, const char*, int, ...) = nullptr;
static DIR*  (*g_call_opendir)(const char*) = nullptr;
static int   (*g_call_dl)(int (*)(struct dl_phdr_info*, size_t, void*), void*) = nullptr;
static ssize_t (*g_call_readlink)(const char*, char*, size_t) = nullptr;
static ssize_t (*g_call_readlinkat)(int, const char*, char*, size_t) = nullptr;
static int   (*g_call_dladdr)(const void*, Dl_info*) = nullptr;
static uintptr_t g_self_base = 0, g_self_end = 0;

static FILE* filtered_maps_file() {
    int src = (int) syscall(__NR_openat, -100, "/proc/self/maps", 0, 0);
    if (src < 0) return nullptr;
    int dst = (int) syscall(__NR_memfd_create, "m", 0);
    if (dst < 0) { close(src); return nullptr; }
    FILE* sf = fdopen(src, "r");
    if (!sf) { close(src); close(dst); return nullptr; }
    char line[2048];
    while (fgets(line, sizeof(line), sf)) {
        if (!is_hidden(line)) write(dst, line, strlen(line));
    }
    fclose(sf);
    lseek(dst, 0, SEEK_SET);
    FILE* rf = fdopen(dst, "r");
    if (!rf) close(dst);
    return rf;
}
static int filtered_maps_fd() {
    int src = (int) syscall(__NR_openat, -100, "/proc/self/maps", 0, 0);
    if (src < 0) return -1;
    int dst = (int) syscall(__NR_memfd_create, "m", 0);
    if (dst < 0) { close(src); return -1; }
    FILE* sf = fdopen(src, "r");
    if (!sf) { close(src); close(dst); return -1; }
    char line[2048];
    while (fgets(line, sizeof(line), sf)) {
        if (!is_hidden(line)) write(dst, line, strlen(line));
    }
    fclose(sf);
    lseek(dst, 0, SEEK_SET);
    return dst;
}
static FILE* filtered_status_file() {
    int src = (int) syscall(__NR_openat, -100, "/proc/self/status", 0, 0);
    if (src < 0) return nullptr;
    int dst = (int) syscall(__NR_memfd_create, "m", 0);
    if (dst < 0) { close(src); return nullptr; }
    FILE* sf = fdopen(src, "r");
    if (!sf) { close(src); close(dst); return nullptr; }
    char line[512];
    while (fgets(line, sizeof(line), sf)) {
        if (strncmp(line, "TracerPid:", 10) == 0) {
            write(dst, "TracerPid:\t0\n", 13);
        } else {
            write(dst, line, strlen(line));
        }
    }
    fclose(sf);
    lseek(dst, 0, SEEK_SET);
    FILE* rf = fdopen(dst, "r");
    if (!rf) close(dst);
    return rf;
}
static int filtered_status_fd() {
    int src = (int) syscall(__NR_openat, -100, "/proc/self/status", 0, 0);
    if (src < 0) return -1;
    int dst = (int) syscall(__NR_memfd_create, "m", 0);
    if (dst < 0) { close(src); return -1; }
    FILE* sf = fdopen(src, "r");
    if (!sf) { close(src); close(dst); return -1; }
    char line[512];
    while (fgets(line, sizeof(line), sf)) {
        if (strncmp(line, "TracerPid:", 10) == 0) {
            write(dst, "TracerPid:\t0\n", 13);
        } else {
            write(dst, line, strlen(line));
        }
    }
    fclose(sf);
    lseek(dst, 0, SEEK_SET);
    return dst;
}
static bool line_has_our_socket(const char* line) {
    size_t ln = strlen(line);
    for (size_t i = 0; i + 12 <= ln; i++) {
        if (line[i] == '@' && line[i+1] == 's') {
            bool hex_ok = true;
            for (int k = 0; k < 8; k++) {
                char c = line[i + 2 + k];
                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) { hex_ok = false; break; }
            }
            if (hex_ok && line[i+10] == '_' && (line[i+11] == 'c' || line[i+11] == 's'))
                return true;
        }
    }
    return false;
}
static FILE* filtered_net_unix_file() {
    int src = (int) syscall(__NR_openat, -100, "/proc/self/net/unix", 0, 0);
    if (src < 0) return nullptr;
    int dst = (int) syscall(__NR_memfd_create, "m", 0);
    if (dst < 0) { close(src); return nullptr; }
    FILE* sf = fdopen(src, "r");
    if (!sf) { close(src); close(dst); return nullptr; }
    char line[512];
    while (fgets(line, sizeof(line), sf)) {
        if (!line_has_our_socket(line)) write(dst, line, strlen(line));
    }
    fclose(sf);
    lseek(dst, 0, SEEK_SET);
    FILE* rf = fdopen(dst, "r");
    if (!rf) close(dst);
    return rf;
}
static int filtered_net_unix_fd() {
    int src = (int) syscall(__NR_openat, -100, "/proc/self/net/unix", 0, 0);
    if (src < 0) return -1;
    int dst = (int) syscall(__NR_memfd_create, "m", 0);
    if (dst < 0) { close(src); return -1; }
    FILE* sf = fdopen(src, "r");
    if (!sf) { close(src); close(dst); return -1; }
    char line[512];
    while (fgets(line, sizeof(line), sf)) {
        if (!line_has_our_socket(line)) write(dst, line, strlen(line));
    }
    fclose(sf);
    lseek(dst, 0, SEEK_SET);
    return dst;
}
static void compute_self_range() {
    if (g_self_base) return;
    // find our library by containing address — not by name
    uintptr_t my_addr = (uintptr_t) &compute_self_range;
    void* p = dlsym(RTLD_DEFAULT, "dl_iterate_phdr");
    if (!p) return;
    auto raw = (int(*)(int(*)(struct dl_phdr_info*, size_t, void*), void*)) p;
    struct Ctx { uintptr_t my; uintptr_t base, end; } c{my_addr, 0, 0};
    raw([](struct dl_phdr_info* info, size_t, void* d) -> int {
        auto* x = (Ctx*) d;
        for (int i = 0; i < info->dlpi_phnum; i++) {
            const auto& ph = info->dlpi_phdr[i];
            if (ph.p_type != PT_LOAD) continue;
            uintptr_t s = (uintptr_t) info->dlpi_addr + ph.p_vaddr;
            uintptr_t e = s + ph.p_memsz;
            if (x->my >= s && x->my < e) {
                uintptr_t lo = (uintptr_t)-1, hi = 0;
                for (int j = 0; j < info->dlpi_phnum; j++) {
                    const auto& ph2 = info->dlpi_phdr[j];
                    if (ph2.p_type != PT_LOAD) continue;
                    uintptr_t s2 = (uintptr_t) info->dlpi_addr + ph2.p_vaddr;
                    uintptr_t e2 = s2 + ph2.p_memsz;
                    if (s2 < lo) lo = s2;
                    if (e2 > hi) hi = e2;
                }
                x->base = lo; x->end = hi;
                return 1;
            }
        }
        return 0;
    }, &c);
    g_self_base = c.base;
    g_self_end = c.end;
}
static FILE* hook_fopen(const char* p, const char* m) {
    if (is_maps_path(p))   { FILE* f = filtered_maps_file(); if (f) return f; }
    if (is_status_path(p)) { FILE* f = filtered_status_file(); if (f) return f; }
    if (is_net_unix_path(p)) { FILE* f = filtered_net_unix_file(); if (f) return f; }
    if (!g_call_fopen) return nullptr;
    return g_call_fopen(p, m);
}
static FILE* hook_fopen64(const char* p, const char* m) {
    if (is_maps_path(p))   { FILE* f = filtered_maps_file(); if (f) return f; }
    if (is_status_path(p)) { FILE* f = filtered_status_file(); if (f) return f; }
    if (is_net_unix_path(p)) { FILE* f = filtered_net_unix_file(); if (f) return f; }
    if (!g_call_fopen64) return nullptr;
    return g_call_fopen64(p, m);
}
static int hook_open(const char* p, int flags, ...) {
    if (is_maps_path(p))   { int fd = filtered_maps_fd(); if (fd >= 0) return fd; }
    if (is_status_path(p)) { int fd = filtered_status_fd(); if (fd >= 0) return fd; }
    if (is_net_unix_path(p)) { int fd = filtered_net_unix_fd(); if (fd >= 0) return fd; }
    int mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    if (!g_call_open) { errno = ENOSYS; return -1; }
    return g_call_open(p, flags, mode);
}
static int hook_open64(const char* p, int flags, ...) {
    if (is_maps_path(p))   { int fd = filtered_maps_fd(); if (fd >= 0) return fd; }
    if (is_status_path(p)) { int fd = filtered_status_fd(); if (fd >= 0) return fd; }
    if (is_net_unix_path(p)) { int fd = filtered_net_unix_fd(); if (fd >= 0) return fd; }
    int mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    if (!g_call_open64) { errno = ENOSYS; return -1; }
    return g_call_open64(p, flags, mode);
}
static int hook_openat(int dirfd, const char* p, int flags, ...) {
    if (is_maps_path(p))   { int fd = filtered_maps_fd(); if (fd >= 0) return fd; }
    if (is_status_path(p)) { int fd = filtered_status_fd(); if (fd >= 0) return fd; }
    if (is_net_unix_path(p)) { int fd = filtered_net_unix_fd(); if (fd >= 0) return fd; }
    int mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    if (!g_call_openat) { errno = ENOSYS; return -1; }
    return g_call_openat(dirfd, p, flags, mode);
}
static DIR* hook_opendir(const char* p) {
    if (is_map_files_dir(p)) { errno = ENOENT; return nullptr; }
    if (!g_call_opendir) { errno = ENOSYS; return nullptr; }
    return g_call_opendir(p);
}
struct DlCtx {
    int (*cb)(struct dl_phdr_info*, size_t, void*);
    void* data;
};
static int dl_wrap(struct dl_phdr_info* info, size_t sz, void* d) {
    auto* c = (DlCtx*) d;
    if (info->dlpi_name && is_hidden(info->dlpi_name)) return 0;
    return c->cb(info, sz, c->data);
}
static int hook_dl(int (*cb)(struct dl_phdr_info*, size_t, void*), void* data) {
    if (!g_call_dl) return 0;
    DlCtx c{ cb, data };
    return g_call_dl(dl_wrap, &c);
}
static ssize_t hook_readlink(const char* p, char* buf, size_t sz) {
    if (is_map_files_path(p) || is_hidden(p)) { errno = ENOENT; return -1; }
    if (!g_call_readlink) { errno = ENOSYS; return -1; }
    return g_call_readlink(p, buf, sz);
}
static ssize_t hook_readlinkat(int dfd, const char* p, char* buf, size_t sz) {
    if (is_map_files_path(p) || is_hidden(p)) { errno = ENOENT; return -1; }
    if (!g_call_readlinkat) { errno = ENOSYS; return -1; }
    return g_call_readlinkat(dfd, p, buf, sz);
}
static int hook_dladdr(const void* addr, Dl_info* info) {
    uintptr_t a = (uintptr_t) addr;
    if (g_self_base && a >= g_self_base && a < g_self_end) return 0;
    if (!g_call_dladdr) return 0;
    return g_call_dladdr(addr, info);
}
extern "C" void stealth_hooks_install() {
    compute_self_range();
    void* p;
    void* p64;
    p = dlsym(RTLD_DEFAULT, "fopen");
    if (p) {
        g_call_fopen = (FILE*(*)(const char*, const char*)) build_trampoline(p);
        if (g_call_fopen) install_branch(p, (void*) hook_fopen);
    }
    p64 = dlsym(RTLD_DEFAULT, "fopen64");
    if (p64 && p64 != p) {
        g_call_fopen64 = (FILE*(*)(const char*, const char*)) build_trampoline(p64);
        if (g_call_fopen64) install_branch(p64, (void*) hook_fopen64);
    } else if (p64 == p) {
        g_call_fopen64 = g_call_fopen;
    }
    p = dlsym(RTLD_DEFAULT, "open");
    if (p) {
        g_call_open = (int(*)(const char*, int, ...)) build_trampoline(p);
        if (g_call_open) install_branch(p, (void*) hook_open);
    }
    p64 = dlsym(RTLD_DEFAULT, "open64");
    if (p64 && p64 != p) {
        g_call_open64 = (int(*)(const char*, int, ...)) build_trampoline(p64);
        if (g_call_open64) install_branch(p64, (void*) hook_open64);
    } else if (p64 == p) {
        g_call_open64 = g_call_open;
    }
    p = dlsym(RTLD_DEFAULT, "openat");
    if (p) {
        g_call_openat = (int(*)(int, const char*, int, ...)) build_trampoline(p);
        if (g_call_openat) install_branch(p, (void*) hook_openat);
    }
    p = dlsym(RTLD_DEFAULT, "opendir");
    if (p) {
        g_call_opendir = (DIR*(*)(const char*)) build_trampoline(p);
        if (g_call_opendir) install_branch(p, (void*) hook_opendir);
    }
    p = dlsym(RTLD_DEFAULT, "dl_iterate_phdr");
    if (p) {
        g_call_dl = (int(*)(int(*)(struct dl_phdr_info*, size_t, void*), void*))
                    build_trampoline(p);
        if (g_call_dl) install_branch(p, (void*) hook_dl);
    }
    p = dlsym(RTLD_DEFAULT, "readlink");
    if (p) {
        g_call_readlink = (ssize_t(*)(const char*, char*, size_t)) build_trampoline(p);
        if (g_call_readlink) install_branch(p, (void*) hook_readlink);
    }
    p = dlsym(RTLD_DEFAULT, "readlinkat");
    if (p) {
        g_call_readlinkat = (ssize_t(*)(int, const char*, char*, size_t)) build_trampoline(p);
        if (g_call_readlinkat) install_branch(p, (void*) hook_readlinkat);
    }
    p = dlsym(RTLD_DEFAULT, "dladdr");
    if (p) {
        g_call_dladdr = (int(*)(const void*, Dl_info*)) build_trampoline(p);
        if (g_call_dladdr) install_branch(p, (void*) hook_dladdr);
    }
}
