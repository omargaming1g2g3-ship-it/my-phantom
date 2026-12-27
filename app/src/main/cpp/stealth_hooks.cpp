// language: C++, file: app/src/main/cpp/stealth_hooks.cpp
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <dlfcn.h>
#include <fcntl.h>
#include <cstdarg>
#include <cstring>
#include <cstdio>
#include <cstdint>
#include <cstddef>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/ptrace.h>
#include <signal.h>
#include <link.h>
#include <elf.h>
#include <dirent.h>
#include <pthread.h>
#include <cerrno>
#include "safe_mem.h"
#include "syscall_raw.h"

/* ---- hidden tokens ---- */
static bool is_hidden_lib(const char* s) {
    if (!s) return false;
    static const char* const kHidden[] = {
        "libhwui_ext.so", "libguard.so",
        "memfd:", "jit-cache",
        "phantom", ".enc",
        "frida", "gum-js-loop", "gmain", "gdbus", "linjector",
        "gadget", "substrate", "XposedBridge", "LSPosed",
        "riru", "zygisk", "magisk", "kpm",
        "gozinject", "xfinject",
        nullptr
    };
    for (int i = 0; kHidden[i]; ++i)
        if (strstr(s, kHidden[i]) != nullptr) return true;
    return false;
}

static bool is_hidden_path(const char* p) {
    if (!p) return false;
    if (strncmp(p, "/proc/", 6) == 0) {
        if (strstr(p, "/maps") || strstr(p, "/smaps") || strstr(p, "/status")) return false;
    }
    return is_hidden_lib(p);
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
    if (strncmp(p, pid, strlen(pid)) == 0) return true;
    if (strncmp(p, "/proc/self/task/", 16) == 0 && strstr(p, "/status")) return true;
    return false;
}

static bool is_net_unix(const char* p) {
    return p && (strcmp(p, "/proc/net/unix") == 0 ||
                 strcmp(p, "/proc/self/net/unix") == 0);
}

static bool is_fd_dir(const char* p) {
    return p && strstr(p, "/proc/self/fd") != nullptr;
}

static bool is_our_socket_line(const char* line) {
    const char* at = strrchr(line, '@');
    if (!at) return false;
    at++;
    if (*at != 's') return false;
    for (int i = 1; i <= 8; i++) {
        char c = at[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    if (at[9] != '_') return false;
    if (at[10] != 'c' && at[10] != 's') return false;
    return true;
}

/* ---- filters (raw syscall based) ---- */
static FILE* filter_maps_file() {
    int src = (int) raw_syscall4(RS_OPENAT, -100, (long) "/proc/self/maps", O_RDONLY, 0);
    if (src < 0) return nullptr;
    int dst = (int) raw_syscall2(RS_MEMFD_CREATE, (long) "m", 0);
    if (dst < 0) { raw_syscall1(RS_CLOSE, src); return nullptr; }
    FILE* sf = fdopen(src, "r");
    if (!sf) { raw_syscall1(RS_CLOSE, src); raw_syscall1(RS_CLOSE, dst); return nullptr; }
    char line[2048];
    while (fgets(line, sizeof(line), sf)) {
        if (!is_hidden_lib(line)) {
            size_t n = strlen(line);
            if (n > 0) (void)! write(dst, line, n);
        }
    }
    fclose(sf);
    lseek(dst, 0, SEEK_SET);
    return fdopen(dst, "r");
}

static int filter_maps_fd() {
    int src = (int) raw_syscall4(RS_OPENAT, -100, (long) "/proc/self/maps", O_RDONLY, 0);
    if (src < 0) return -1;
    int dst = (int) raw_syscall2(RS_MEMFD_CREATE, (long) "m", 0);
    if (dst < 0) { raw_syscall1(RS_CLOSE, src); return -1; }
    FILE* sf = fdopen(src, "r");
    if (!sf) { raw_syscall1(RS_CLOSE, src); raw_syscall1(RS_CLOSE, dst); return -1; }
    char line[2048];
    while (fgets(line, sizeof(line), sf)) {
        if (!is_hidden_lib(line)) {
            size_t n = strlen(line);
            if (n > 0) (void)! write(dst, line, n);
        }
    }
    fclose(sf);
    lseek(dst, 0, SEEK_SET);
    return dst;
}

static FILE* filter_status_file() {
    int src = (int) raw_syscall4(RS_OPENAT, -100, (long) "/proc/self/status", O_RDONLY, 0);
    if (src < 0) return nullptr;
    int dst = (int) raw_syscall2(RS_MEMFD_CREATE, (long) "m", 0);
    if (dst < 0) { raw_syscall1(RS_CLOSE, src); return nullptr; }
    FILE* sf = fdopen(src, "r");
    if (!sf) { raw_syscall1(RS_CLOSE, src); raw_syscall1(RS_CLOSE, dst); return nullptr; }
    char line[512];
    while (fgets(line, sizeof(line), sf)) {
        if (strncmp(line, "TracerPid:", 10) == 0) {
            (void)! write(dst, "TracerPid:\t0\n", 13);
        } else {
            size_t n = strlen(line);
            if (n > 0) (void)! write(dst, line, n);
        }
    }
    fclose(sf);
    lseek(dst, 0, SEEK_SET);
    return fdopen(dst, "r");
}

static int filter_status_fd() {
    int src = (int) raw_syscall4(RS_OPENAT, -100, (long) "/proc/self/status", O_RDONLY, 0);
    if (src < 0) return -1;
    int dst = (int) raw_syscall2(RS_MEMFD_CREATE, (long) "m", 0);
    if (dst < 0) { raw_syscall1(RS_CLOSE, src); return -1; }
    FILE* sf = fdopen(src, "r");
    if (!sf) { raw_syscall1(RS_CLOSE, src); raw_syscall1(RS_CLOSE, dst); return -1; }
    char line[512];
    while (fgets(line, sizeof(line), sf)) {
        if (strncmp(line, "TracerPid:", 10) == 0) {
            (void)! write(dst, "TracerPid:\t0\n", 13);
        } else {
            size_t n = strlen(line);
            if (n > 0) (void)! write(dst, line, n);
        }
    }
    fclose(sf);
    lseek(dst, 0, SEEK_SET);
    return dst;
}

static FILE* filter_net_unix_file() {
    int src = (int) raw_syscall4(RS_OPENAT, -100, (long) "/proc/net/unix", O_RDONLY, 0);
    if (src < 0) return nullptr;
    int dst = (int) raw_syscall2(RS_MEMFD_CREATE, (long) "m", 0);
    if (dst < 0) { raw_syscall1(RS_CLOSE, src); return nullptr; }
    FILE* sf = fdopen(src, "r");
    if (!sf) { raw_syscall1(RS_CLOSE, src); raw_syscall1(RS_CLOSE, dst); return nullptr; }
    char line[512];
    while (fgets(line, sizeof(line), sf)) {
        if (is_our_socket_line(line)) continue;
        size_t n = strlen(line);
        if (n > 0) (void)! write(dst, line, n);
    }
    fclose(sf);
    lseek(dst, 0, SEEK_SET);
    return fdopen(dst, "r");
}

static int filter_net_unix_fd() {
    int src = (int) raw_syscall4(RS_OPENAT, -100, (long) "/proc/net/unix", O_RDONLY, 0);
    if (src < 0) return -1;
    int dst = (int) raw_syscall2(RS_MEMFD_CREATE, (long) "m", 0);
    if (dst < 0) { raw_syscall1(RS_CLOSE, src); return -1; }
    FILE* sf = fdopen(src, "r");
    if (!sf) { raw_syscall1(RS_CLOSE, src); raw_syscall1(RS_CLOSE, dst); return -1; }
    char line[512];
    while (fgets(line, sizeof(line), sf)) {
        if (is_our_socket_line(line)) continue;
        size_t n = strlen(line);
        if (n > 0) (void)! write(dst, line, n);
    }
    fclose(sf);
    lseek(dst, 0, SEEK_SET);
    return dst;
}

/* ---- originals ---- */
static FILE* (*g_orig_fopen)(const char*, const char*) = nullptr;
static FILE* (*g_orig_fopen64)(const char*, const char*) = nullptr;
static int   (*g_orig_open)(const char*, int, ...) = nullptr;
static int   (*g_orig_open64)(const char*, int, ...) = nullptr;
static int   (*g_orig_openat)(int, const char*, int, ...) = nullptr;
static DIR*  (*g_orig_opendir)(const char*) = nullptr;
static ssize_t (*g_orig_readlinkat)(int, const char*, char*, size_t) = nullptr;
static int   (*g_orig_stat)(const char*, struct stat*) = nullptr;
static int   (*g_orig_lstat)(const char*, struct stat*) = nullptr;
static int   (*g_orig_access)(const char*, int) = nullptr;
static long  (*g_orig_ptrace)(int, ...) = nullptr;
static int   (*g_orig_kill)(pid_t, int) = nullptr;
static int   (*g_orig_tgkill)(pid_t, pid_t, int) = nullptr;
static int   (*g_orig_dl_iterate_phdr)(int (*)(struct dl_phdr_info*, size_t, void*), void*) = nullptr;

/* ---- hooks ---- */
static FILE* hook_fopen(const char* p, const char* m) {
    if (is_maps_path(p))   { FILE* f = filter_maps_file();   if (f) return f; }
    if (is_status_path(p)) { FILE* f = filter_status_file(); if (f) return f; }
    if (is_net_unix(p))    { FILE* f = filter_net_unix_file(); if (f) return f; }
    return g_orig_fopen ? g_orig_fopen(p, m) : nullptr;
}
static FILE* hook_fopen64(const char* p, const char* m) {
    if (is_maps_path(p))   { FILE* f = filter_maps_file();   if (f) return f; }
    if (is_status_path(p)) { FILE* f = filter_status_file(); if (f) return f; }
    if (is_net_unix(p))    { FILE* f = filter_net_unix_file(); if (f) return f; }
    if (g_orig_fopen64) return g_orig_fopen64(p, m);
    return g_orig_fopen ? g_orig_fopen(p, m) : nullptr;
}
static int hook_open(const char* p, int flags, ...) {
    if (is_maps_path(p))   { int fd = filter_maps_fd();   if (fd >= 0) return fd; }
    if (is_status_path(p)) { int fd = filter_status_fd(); if (fd >= 0) return fd; }
    if (is_net_unix(p))    { int fd = filter_net_unix_fd(); if (fd >= 0) return fd; }
    if (is_hidden_path(p)) { errno = ENOENT; return -1; }
    int mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    return g_orig_open ? g_orig_open(p, flags, mode) : -1;
}
static int hook_open64(const char* p, int flags, ...) {
    if (is_maps_path(p))   { int fd = filter_maps_fd();   if (fd >= 0) return fd; }
    if (is_status_path(p)) { int fd = filter_status_fd(); if (fd >= 0) return fd; }
    if (is_net_unix(p))    { int fd = filter_net_unix_fd(); if (fd >= 0) return fd; }
    if (is_hidden_path(p)) { errno = ENOENT; return -1; }
    int mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    return g_orig_open64 ? g_orig_open64(p, flags, mode) : -1;
}
static int hook_openat(int dirfd, const char* p, int flags, ...) {
    if (is_maps_path(p))   { int fd = filter_maps_fd();   if (fd >= 0) return fd; }
    if (is_status_path(p)) { int fd = filter_status_fd(); if (fd >= 0) return fd; }
    if (is_net_unix(p))    { int fd = filter_net_unix_fd(); if (fd >= 0) return fd; }
    if (is_hidden_path(p)) { errno = ENOENT; return -1; }
    int mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    if (!g_orig_openat) { errno = ENOSYS; return -1; }
    return g_orig_openat(dirfd, p, flags, mode);
}
static DIR* hook_opendir(const char* p) {
    if (p && strstr(p, "/map_files")) { errno = ENOENT; return nullptr; }
    if (is_fd_dir(p)) {
        int dst = (int) raw_syscall2(RS_MEMFD_CREATE, (long) "m", 0);
        if (dst >= 0) return fdopendir(dst);
        errno = ENOENT;
        return nullptr;
    }
    return g_orig_opendir ? g_orig_opendir(p) : nullptr;
}
static ssize_t hook_readlinkat(int dirfd, const char* p, char* buf, size_t n) {
    if (p && strstr(p, "/proc/self/fd/")) {
        if (buf && n > 0) { buf[0] = 0; return 0; }
    }
    return g_orig_readlinkat ? g_orig_readlinkat(dirfd, p, buf, n) : -1;
}
static int hook_stat(const char* p, struct stat* st) {
    if (is_hidden_path(p)) { errno = ENOENT; return -1; }
    return g_orig_stat ? g_orig_stat(p, st) : -1;
}
static int hook_lstat(const char* p, struct stat* st) {
    if (is_hidden_path(p)) { errno = ENOENT; return -1; }
    return g_orig_lstat ? g_orig_lstat(p, st) : -1;
}
static int hook_access(const char* p, int mode) {
    if (is_hidden_path(p)) { errno = ENOENT; return -1; }
    return g_orig_access ? g_orig_access(p, mode) : -1;
}
static long hook_ptrace(int req, ...) {
    errno = EPERM;
    return -1;
}
static int hook_kill(pid_t pid, int sig) {
    if (pid == getpid() && (sig == SIGKILL || sig == SIGTERM)) return 0;
    return g_orig_kill ? g_orig_kill(pid, sig) : -1;
}
static int hook_tgkill(pid_t tgid, pid_t tid, int sig) {
    if (tgid == getpid() && (sig == SIGKILL || sig == SIGTERM)) return 0;
    return g_orig_tgkill ? g_orig_tgkill(tgid, tid, sig) : -1;
}

/* ---- dl_iterate_phdr filter ---- */
struct FilterCtx {
    int (*cb)(struct dl_phdr_info*, size_t, void*);
    void* data;
};
static int filtered_cb(struct dl_phdr_info* info, size_t sz, void* d) {
    struct FilterCtx* ctx = (struct FilterCtx*) d;
    if (info && info->dlpi_name && is_hidden_lib(info->dlpi_name)) return 0;
    return ctx->cb(info, sz, ctx->data);
}
static int hook_dl_iterate_phdr(int (*cb)(struct dl_phdr_info*, size_t, void*), void* data) {
    if (!g_orig_dl_iterate_phdr) return 0;
    struct FilterCtx ctx = { cb, data };
    return g_orig_dl_iterate_phdr(filtered_cb, &ctx);
}

/* ---- GOT patching ---- */
static int g_mem_fd = -1;
static bool mem_pwrite(uintptr_t addr, const void* data, size_t n) {
    if (g_mem_fd < 0) {
        g_mem_fd = (int) raw_syscall4(RS_OPENAT, -100, (long) "/proc/self/mem", O_RDWR, 0);
        if (g_mem_fd < 0) return false;
    }
    ssize_t r = pwrite(g_mem_fd, data, n, (off_t) addr);
    return r == (ssize_t) n;
}

struct GotPatchCtx { uintptr_t target; void* hook; int count; };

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
    const ElfW(Rela)* jmprel = nullptr; size_t jmprel_count = 0;
    const ElfW(Rela)* rela = nullptr;   size_t rela_count = 0;
    for (const ElfW(Dyn)* dd = dyn; dd->d_tag != DT_NULL; dd++) {
        switch (dd->d_tag) {
            case DT_JMPREL:   jmprel = (const ElfW(Rela)*)(info->dlpi_addr + dd->d_un.d_ptr); break;
            case DT_PLTRELSZ: jmprel_count = dd->d_un.d_val / sizeof(ElfW(Rela)); break;
            case DT_RELA:     rela = (const ElfW(Rela)*)(info->dlpi_addr + dd->d_un.d_ptr); break;
            case DT_RELASZ:   rela_count = dd->d_un.d_val / sizeof(ElfW(Rela)); break;
        }
    }
    auto try_patch = [&](const ElfW(Rela)* rel, size_t count) {
        if (!rel) return;
        for (size_t i = 0; i < count; i++) {
            uintptr_t slot_addr = info->dlpi_addr + rel[i].r_offset;
            uintptr_t* slot = (uintptr_t*) slot_addr;
            if (*slot != c->target) continue;
            if (mem_pwrite(slot_addr, &c->hook, sizeof(c->hook))) c->count++;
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

/* ---- periodic GOT re-patch thread ---- */
static void* got_repatch_thread(void*) {
    while (1) {
        sleep(2);
        if (g_orig_fopen)   patch_got_for((uintptr_t) g_orig_fopen,   (void*) hook_fopen);
        if (g_orig_fopen64) patch_got_for((uintptr_t) g_orig_fopen64, (void*) hook_fopen64);
        if (g_orig_open)    patch_got_for((uintptr_t) g_orig_open,    (void*) hook_open);
        if (g_orig_open64)  patch_got_for((uintptr_t) g_orig_open64,  (void*) hook_open64);
        if (g_orig_openat)  patch_got_for((uintptr_t) g_orig_openat,  (void*) hook_openat);
        if (g_orig_opendir) patch_got_for((uintptr_t) g_orig_opendir, (void*) hook_opendir);
        if (g_orig_readlinkat) patch_got_for((uintptr_t) g_orig_readlinkat, (void*) hook_readlinkat);
        if (g_orig_stat)    patch_got_for((uintptr_t) g_orig_stat,    (void*) hook_stat);
        if (g_orig_lstat)   patch_got_for((uintptr_t) g_orig_lstat,   (void*) hook_lstat);
        if (g_orig_access)  patch_got_for((uintptr_t) g_orig_access,  (void*) hook_access);
        if (g_orig_ptrace)  patch_got_for((uintptr_t) g_orig_ptrace,  (void*) hook_ptrace);
        if (g_orig_kill)    patch_got_for((uintptr_t) g_orig_kill,    (void*) hook_kill);
        if (g_orig_tgkill)  patch_got_for((uintptr_t) g_orig_tgkill,  (void*) hook_tgkill);
        if (g_orig_dl_iterate_phdr)
            patch_got_for((uintptr_t) g_orig_dl_iterate_phdr, (void*) hook_dl_iterate_phdr);
    }
    return nullptr;
}

extern "C" void stealth_hooks_install() {
    g_orig_fopen          = (FILE*(*)(const char*, const char*)) dlsym(RTLD_DEFAULT, "fopen");
    g_orig_fopen64        = (FILE*(*)(const char*, const char*)) dlsym(RTLD_DEFAULT, "fopen64");
    g_orig_open           = (int(*)(const char*, int, ...))       dlsym(RTLD_DEFAULT, "open");
    g_orig_open64         = (int(*)(const char*, int, ...))       dlsym(RTLD_DEFAULT, "open64");
    g_orig_openat         = (int(*)(int, const char*, int, ...))  dlsym(RTLD_DEFAULT, "openat");
    g_orig_opendir        = (DIR*(*)(const char*))                dlsym(RTLD_DEFAULT, "opendir");
    g_orig_readlinkat     = (ssize_t(*)(int, const char*, char*, size_t)) dlsym(RTLD_DEFAULT, "readlinkat");
    g_orig_stat           = (int(*)(const char*, struct stat*))   dlsym(RTLD_DEFAULT, "stat");
    g_orig_lstat          = (int(*)(const char*, struct stat*))   dlsym(RTLD_DEFAULT, "lstat");
    g_orig_access         = (int(*)(const char*, int))            dlsym(RTLD_DEFAULT, "access");
    g_orig_ptrace         = (long(*)(int, ...))                   dlsym(RTLD_DEFAULT, "ptrace");
    g_orig_kill           = (int(*)(pid_t, int))                  dlsym(RTLD_DEFAULT, "kill");
    g_orig_tgkill         = (int(*)(pid_t, pid_t, int))           dlsym(RTLD_DEFAULT, "tgkill");

    // dl_iterate_phdr fallback: RTLD_DEFAULT → RTLD_NEXT → __dl_iterate_phdr
    g_orig_dl_iterate_phdr =
        (int(*)(int(*)(struct dl_phdr_info*, size_t, void*), void*))
            dlsym(RTLD_DEFAULT, "dl_iterate_phdr");
    if (!g_orig_dl_iterate_phdr) {
        g_orig_dl_iterate_phdr =
            (int(*)(int(*)(struct dl_phdr_info*, size_t, void*), void*))
                dlsym(RTLD_NEXT, "dl_iterate_phdr");
    }
    if (!g_orig_dl_iterate_phdr) {
        g_orig_dl_iterate_phdr =
            (int(*)(int(*)(struct dl_phdr_info*, size_t, void*), void*))
                dlsym(RTLD_DEFAULT, "__dl_iterate_phdr");
    }

    if (g_orig_fopen)   patch_got_for((uintptr_t) g_orig_fopen,   (void*) hook_fopen);
    if (g_orig_fopen64) patch_got_for((uintptr_t) g_orig_fopen64, (void*) hook_fopen64);
    if (g_orig_open)    patch_got_for((uintptr_t) g_orig_open,    (void*) hook_open);
    if (g_orig_open64)  patch_got_for((uintptr_t) g_orig_open64,  (void*) hook_open64);
    if (g_orig_openat)  patch_got_for((uintptr_t) g_orig_openat,  (void*) hook_openat);
    if (g_orig_opendir) patch_got_for((uintptr_t) g_orig_opendir, (void*) hook_opendir);
    if (g_orig_readlinkat) patch_got_for((uintptr_t) g_orig_readlinkat, (void*) hook_readlinkat);
    if (g_orig_stat)    patch_got_for((uintptr_t) g_orig_stat,    (void*) hook_stat);
    if (g_orig_lstat)   patch_got_for((uintptr_t) g_orig_lstat,   (void*) hook_lstat);
    if (g_orig_access)  patch_got_for((uintptr_t) g_orig_access,  (void*) hook_access);
    if (g_orig_ptrace)  patch_got_for((uintptr_t) g_orig_ptrace,  (void*) hook_ptrace);
    if (g_orig_kill)    patch_got_for((uintptr_t) g_orig_kill,    (void*) hook_kill);
    if (g_orig_tgkill)  patch_got_for((uintptr_t) g_orig_tgkill,  (void*) hook_tgkill);
    if (g_orig_dl_iterate_phdr)
        patch_got_for((uintptr_t) g_orig_dl_iterate_phdr, (void*) hook_dl_iterate_phdr);

    pthread_t t;
    pthread_create(&t, nullptr, got_repatch_thread, nullptr);
    pthread_detach(t);
}
