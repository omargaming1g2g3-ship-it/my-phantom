#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <cstdarg>
#include <cstring>
#include <cstdio>
#include <cstdint>
#include <cstddef>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/prctl.h>
#include <link.h>
#include <elf.h>
#include <dirent.h>
#include <cerrno>
#include "safe_mem.h"

#ifndef PR_SET_VMA
#define PR_SET_VMA 0x53564d41
#endif
#ifndef PR_SET_VMA_ANON_NAME
#define PR_SET_VMA_ANON_NAME 0
#endif

// -------- path/name filters --------

static bool is_hidden(const char* s) {
    if (!s) return false;
    return strstr(s, "libhwui_ext.so") != nullptr
        || strstr(s, "libguard.so") != nullptr;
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
    return fdopen(dst, "r");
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
    return fdopen(dst, "r");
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

// -------- original function pointers --------

static FILE* (*g_orig_fopen)(const char*, const char*) = nullptr;
static FILE* (*g_orig_fopen64)(const char*, const char*) = nullptr;
static int   (*g_orig_open)(const char*, int, ...) = nullptr;
static int   (*g_orig_open64)(const char*, int, ...) = nullptr;
static int   (*g_orig_openat)(int, const char*, int, ...) = nullptr;
static DIR*  (*g_orig_opendir)(const char*) = nullptr;

// -------- hooks --------

static FILE* hook_fopen(const char* p, const char* m) {
    if (is_maps_path(p))   { FILE* f = filtered_maps_file(); if (f) return f; }
    if (is_status_path(p)) { FILE* f = filtered_status_file(); if (f) return f; }
    return g_orig_fopen ? g_orig_fopen(p, m) : nullptr;
}

static FILE* hook_fopen64(const char* p, const char* m) {
    if (is_maps_path(p))   { FILE* f = filtered_maps_file(); if (f) return f; }
    if (is_status_path(p)) { FILE* f = filtered_status_file(); if (f) return f; }
    if (g_orig_fopen64) return g_orig_fopen64(p, m);
    return g_orig_fopen ? g_orig_fopen(p, m) : nullptr;
}

static int hook_open(const char* p, int flags, ...) {
    if (is_maps_path(p))   { int fd = filtered_maps_fd(); if (fd >= 0) return fd; }
    if (is_status_path(p)) { int fd = filtered_status_fd(); if (fd >= 0) return fd; }
    int mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    return g_orig_open ? g_orig_open(p, flags, mode) : -1;
}

static int hook_open64(const char* p, int flags, ...) {
    if (is_maps_path(p))   { int fd = filtered_maps_fd(); if (fd >= 0) return fd; }
    if (is_status_path(p)) { int fd = filtered_status_fd(); if (fd >= 0) return fd; }
    int mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    return g_orig_open64 ? g_orig_open64(p, flags, mode) : -1;
}

static int hook_openat(int dirfd, const char* p, int flags, ...) {
    if (is_maps_path(p))   { int fd = filtered_maps_fd(); if (fd >= 0) return fd; }
    if (is_status_path(p)) { int fd = filtered_status_fd(); if (fd >= 0) return fd; }
    int mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    if (!g_orig_openat) { errno = ENOSYS; return -1; }
    return g_orig_openat(dirfd, p, flags, mode);
}

static DIR* hook_opendir(const char* p) {
    if (is_map_files_dir(p)) { errno = ENOENT; return nullptr; }
    return g_orig_opendir ? g_orig_opendir(p) : nullptr;
}

// -------- GOT patching --------

struct GotPatchCtx {
    uintptr_t target;
    void* hook;
    int count;
};

static int got_patch_cb(struct dl_phdr_info* info, size_t, void* d) {
    auto* c = (GotPatchCtx*) d;
    const ElfW(Dyn)* dyn = nullptr;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        if (info->dlpi_phdr[i].p_type == PT_DYNAMIC) {
            dyn = (const ElfW(Dyn)*)(info->dlpi_addr + info->dlpi_phdr[i].p_vaddr);
            break;
        }
    }
    if (!dyn) return 0;
    const ElfW(Rela)* jmprel = nullptr;
    size_t jmprel_count = 0;
    const ElfW(Rela)* rela = nullptr;
    size_t rela_count = 0;
    for (const ElfW(Dyn)* dd = dyn; dd->d_tag != DT_NULL; dd++) {
        switch (dd->d_tag) {
            case DT_JMPREL:
                jmprel = (const ElfW(Rela)*)(info->dlpi_addr + dd->d_un.d_ptr);
                break;
            case DT_PLTRELSZ:
                jmprel_count = dd->d_un.d_val / sizeof(ElfW(Rela));
                break;
            case DT_RELA:
                rela = (const ElfW(Rela)*)(info->dlpi_addr + dd->d_un.d_ptr);
                break;
            case DT_RELASZ:
                rela_count = dd->d_un.d_val / sizeof(ElfW(Rela));
                break;
        }
    }
    auto try_patch = [&](const ElfW(Rela)* rel, size_t count) {
        if (!rel) return;
        for (size_t i = 0; i < count; i++) {
            uintptr_t slot_addr = info->dlpi_addr + rel[i].r_offset;
            uintptr_t* slot = (uintptr_t*) slot_addr;
            if (*slot != c->target) continue;
            uintptr_t page = slot_addr & ~0xFFFULL;
            if (mprotect((void*) page, 0x1000, PROT_READ | PROT_WRITE) != 0) continue;
            *slot = (uintptr_t) c->hook;
            mprotect((void*) page, 0x1000, PROT_READ);
            c->count++;
        }
    };
    try_patch(jmprel, jmprel_count);
    try_patch(rela, rela_count);
    return 0;
}

static int patch_got_for(uintptr_t target, void* hook) {
    if (target == 0) return 0;
    GotPatchCtx ctx{ target, hook, 0 };
    dl_iterate_phdr(got_patch_cb, &ctx);
    return ctx.count;
}

// -------- inline hook for dl_iterate_phdr only --------

static int (*g_orig_dl_iterate)(int(*)(struct dl_phdr_info*, size_t, void*), void*) = nullptr;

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
    prctl(PR_SET_VMA, PR_SET_VMA_ANON_NAME, mem, 0x1000, "jit-cache");
    return mem;
}

static bool install_branch(void* target, void* hook) {
    int64_t dh = (int64_t) (uintptr_t) hook - (int64_t) (uintptr_t) target;
    if (dh < -(1LL << 27) || dh > (1LL << 27)) return false;
    uintptr_t t_page = (uintptr_t) target & ~0xFFFULL;
    if (mprotect((void*) t_page, 0x2000, PROT_READ | PROT_WRITE) != 0) return false;
    *(uint32_t*) target = 0x14000000 | ((uint32_t) ((dh >> 2) & 0x03FFFFFF));
    __builtin___clear_cache((char*) target, (char*) ((uintptr_t) target + 4));
    mprotect((void*) t_page, 0x2000, PROT_READ | PROT_EXEC);
    return true;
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
    if (!g_orig_dl_iterate) return 0;
    DlCtx c{ cb, data };
    return g_orig_dl_iterate(dl_wrap, &c);
}

// -------- install --------

extern "C" void stealth_hooks_install() {
    g_orig_fopen      = (FILE*(*)(const char*, const char*)) dlsym(RTLD_DEFAULT, "fopen");
    g_orig_fopen64    = (FILE*(*)(const char*, const char*)) dlsym(RTLD_DEFAULT, "fopen64");
    g_orig_open       = (int(*)(const char*, int, ...))       dlsym(RTLD_DEFAULT, "open");
    g_orig_open64     = (int(*)(const char*, int, ...))       dlsym(RTLD_DEFAULT, "open64");
    g_orig_openat     = (int(*)(int, const char*, int, ...))  dlsym(RTLD_DEFAULT, "openat");
    g_orig_opendir    = (DIR*(*)(const char*))                dlsym(RTLD_DEFAULT, "opendir");
    g_orig_dl_iterate = (int(*)(int(*)(struct dl_phdr_info*, size_t, void*), void*))
                        dlsym(RTLD_DEFAULT, "dl_iterate_phdr");

    if (g_orig_fopen)   patch_got_for((uintptr_t) g_orig_fopen,   (void*) hook_fopen);
    if (g_orig_fopen64) patch_got_for((uintptr_t) g_orig_fopen64, (void*) hook_fopen64);
    if (g_orig_open)    patch_got_for((uintptr_t) g_orig_open,    (void*) hook_open);
    if (g_orig_open64)  patch_got_for((uintptr_t) g_orig_open64,  (void*) hook_open64);
    if (g_orig_openat)  patch_got_for((uintptr_t) g_orig_openat,  (void*) hook_openat);
    if (g_orig_opendir) patch_got_for((uintptr_t) g_orig_opendir, (void*) hook_opendir);

    if (g_orig_dl_iterate) {
        void* orig_dl = (void*) g_orig_dl_iterate;
        void* tramp = build_trampoline(orig_dl);
        if (tramp) {
            g_orig_dl_iterate = (int(*)(int(*)(struct dl_phdr_info*, size_t, void*), void*)) tramp;
            install_branch(orig_dl, (void*) hook_dl);
        }
    }
}
