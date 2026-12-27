// language: C++, file: app/src/main/cpp/stealth_hooks.cpp
//
// GOT-level /proc filtering: fopen / fopen64 / open / open64 / openat.
// Android Bionic has no dlinfo()/RTLD_DI_LINKMAP (glibc-only), so module base
// addresses come from dl_iterate_phdr() (available on Android).
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <dlfcn.h>
#include <link.h>
#include <elf.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <pthread.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <cerrno>

// ---------------------------------------------------------------------------
// /proc path filtering
// ---------------------------------------------------------------------------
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
static bool is_net_unix_path(const char* p) {
    if (!p) return false;
    if (strncmp(p, "/proc/", 6) != 0) return false;
    return strstr(p, "/net/unix") != nullptr;
}

// ---------------------------------------------------------------------------
// Filtered copies — returned as anonymous memfd, the real file is never read
// back by the caller. FD-based (no FILE* leak).
// ---------------------------------------------------------------------------
static int filtered_maps_fd() {
    int src = (int) syscall(__NR_openat, -100, "/proc/self/maps", O_RDONLY, 0);
    if (src < 0) return -1;
    int dst = (int) syscall(__NR_memfd_create, "m", 0);
    if (dst < 0) { close(src); return -1; }
    char buf[4096];
    char line[2048];
    size_t ll = 0;
    ssize_t n;
    while ((n = read(src, buf, sizeof(buf))) > 0) {
        for (ssize_t i = 0; i < n; i++) {
            char c = buf[i];
            if (ll < sizeof(line) - 1) line[ll++] = c;
            if (c == '\n') {
                line[ll] = 0;
                if (!is_hidden(line)) write(dst, line, ll);
                ll = 0;
            }
        }
    }
    if (ll > 0) {
        line[ll] = 0;
        if (!is_hidden(line)) write(dst, line, ll);
    }
    close(src);
    lseek(dst, 0, SEEK_SET);
    return dst;
}

static int filtered_status_fd() {
    int src = (int) syscall(__NR_openat, -100, "/proc/self/status", O_RDONLY, 0);
    if (src < 0) return -1;
    int dst = (int) syscall(__NR_memfd_create, "m", 0);
    if (dst < 0) { close(src); return -1; }
    char buf[4096];
    char line[512];
    size_t ll = 0;
    ssize_t n;
    while ((n = read(src, buf, sizeof(buf))) > 0) {
        for (ssize_t i = 0; i < n; i++) {
            char c = buf[i];
            if (ll < sizeof(line) - 1) line[ll++] = c;
            if (c == '\n') {
                line[ll] = 0;
                if (strncmp(line, "TracerPid:", 10) == 0) {
                    const char* zero = "TracerPid:\t0\n";
                    write(dst, zero, strlen(zero));
                } else {
                    write(dst, line, ll);
                }
                ll = 0;
            }
        }
    }
    if (ll > 0) { line[ll] = 0; write(dst, line, ll); }
    close(src);
    lseek(dst, 0, SEEK_SET);
    return dst;
}

static bool line_has_our_socket(const char* line) {
    size_t ln = strlen(line);
    for (size_t i = 0; i + 12 <= ln; i++) {
        if (line[i] == '@' && line[i + 1] == 's') {
            bool hex_ok = true;
            for (int k = 0; k < 8; k++) {
                char c = line[i + 2 + k];
                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
                    hex_ok = false;
                    break;
                }
            }
            if (hex_ok && line[i + 10] == '_' &&
                (line[i + 11] == 'c' || line[i + 11] == 's'))
                return true;
        }
    }
    return false;
}

static int filtered_net_unix_fd() {
    int src = (int) syscall(__NR_openat, -100, "/proc/self/net/unix", O_RDONLY, 0);
    if (src < 0) return -1;
    int dst = (int) syscall(__NR_memfd_create, "m", 0);
    if (dst < 0) { close(src); return -1; }
    char buf[4096];
    char line[512];
    size_t ll = 0;
    ssize_t n;
    while ((n = read(src, buf, sizeof(buf))) > 0) {
        for (ssize_t i = 0; i < n; i++) {
            char c = buf[i];
            if (ll < sizeof(line) - 1) line[ll++] = c;
            if (c == '\n') {
                line[ll] = 0;
                if (!line_has_our_socket(line)) write(dst, line, ll);
                ll = 0;
            }
        }
    }
    if (ll > 0) { line[ll] = 0; if (!line_has_our_socket(line)) write(dst, line, ll); }
    close(src);
    lseek(dst, 0, SEEK_SET);
    return dst;
}

static FILE* fd_to_file(int fd) {
    if (fd < 0) return nullptr;
    FILE* f = fdopen(fd, "r");
    if (!f) close(fd);
    return f;
}

// ---------------------------------------------------------------------------
// Hook implementations (originals are resolved with dlsym — NOT from the GOT,
// because a lazily-bound GOT slot points to the PLT resolver, not libc).
// ---------------------------------------------------------------------------
static FILE* (*orig_fopen)(const char*, const char*) = nullptr;
static FILE* (*orig_fopen64)(const char*, const char*) = nullptr;
static int   (*orig_open)(const char*, int, ...) = nullptr;
static int   (*orig_open64)(const char*, int, ...) = nullptr;
static int   (*orig_openat)(int, const char*, int, ...) = nullptr;

static FILE* hook_fopen(const char* p, const char* m) {
    if (is_maps_path(p))     { int fd = filtered_maps_fd();     if (fd >= 0) return fd_to_file(fd); }
    if (is_status_path(p))   { int fd = filtered_status_fd();   if (fd >= 0) return fd_to_file(fd); }
    if (is_net_unix_path(p)) { int fd = filtered_net_unix_fd(); if (fd >= 0) return fd_to_file(fd); }
    if (!orig_fopen) return nullptr;
    return orig_fopen(p, m);
}
static FILE* hook_fopen64(const char* p, const char* m) {
    if (is_maps_path(p))     { int fd = filtered_maps_fd();     if (fd >= 0) return fd_to_file(fd); }
    if (is_status_path(p))   { int fd = filtered_status_fd();   if (fd >= 0) return fd_to_file(fd); }
    if (is_net_unix_path(p)) { int fd = filtered_net_unix_fd(); if (fd >= 0) return fd_to_file(fd); }
    if (!orig_fopen64) return nullptr;
    return orig_fopen64(p, m);
}
static int hook_open(const char* p, int flags, ...) {
    if ((flags & O_ACCMODE) == O_RDONLY) {
        if (is_maps_path(p))     { int fd = filtered_maps_fd();     if (fd >= 0) return fd; }
        if (is_status_path(p))   { int fd = filtered_status_fd();   if (fd >= 0) return fd; }
        if (is_net_unix_path(p)) { int fd = filtered_net_unix_fd(); if (fd >= 0) return fd; }
    }
    mode_t mode = 0;
#ifdef O_TMPFILE
    if (flags & (O_CREAT | O_TMPFILE)) {
#else
    if (flags & O_CREAT) {
#endif
        va_list ap; va_start(ap, flags); mode = (mode_t) va_arg(ap, int); va_end(ap);
    }
    if (!orig_open) { errno = ENOSYS; return -1; }
    return orig_open(p, flags, mode);
}
static int hook_open64(const char* p, int flags, ...) {
    if ((flags & O_ACCMODE) == O_RDONLY) {
        if (is_maps_path(p))     { int fd = filtered_maps_fd();     if (fd >= 0) return fd; }
        if (is_status_path(p))   { int fd = filtered_status_fd();   if (fd >= 0) return fd; }
        if (is_net_unix_path(p)) { int fd = filtered_net_unix_fd(); if (fd >= 0) return fd; }
    }
    mode_t mode = 0;
#ifdef O_TMPFILE
    if (flags & (O_CREAT | O_TMPFILE)) {
#else
    if (flags & O_CREAT) {
#endif
        va_list ap; va_start(ap, flags); mode = (mode_t) va_arg(ap, int); va_end(ap);
    }
    if (!orig_open64) { errno = ENOSYS; return -1; }
    return orig_open64(p, flags, mode);
}
static int hook_openat(int dirfd, const char* p, int flags, ...) {
    if ((flags & O_ACCMODE) == O_RDONLY) {
        if (is_maps_path(p))     { int fd = filtered_maps_fd();     if (fd >= 0) return fd; }
        if (is_status_path(p))   { int fd = filtered_status_fd();   if (fd >= 0) return fd; }
        if (is_net_unix_path(p)) { int fd = filtered_net_unix_fd(); if (fd >= 0) return fd; }
    }
    mode_t mode = 0;
#ifdef O_TMPFILE
    if (flags & (O_CREAT | O_TMPFILE)) {
#else
    if (flags & O_CREAT) {
#endif
        va_list ap; va_start(ap, flags); mode = (mode_t) va_arg(ap, int); va_end(ap);
    }
    if (!orig_openat) { errno = ENOSYS; return -1; }
    return orig_openat(dirfd, p, flags, mode);
}

// ---------------------------------------------------------------------------
// GOT patching
// ---------------------------------------------------------------------------
static pthread_mutex_t g_patch_mutex = PTHREAD_MUTEX_INITIALIZER;

static void** find_got_slot_at(uintptr_t base, const char* symbol) {
    if (!base) return nullptr;
    const Elf64_Ehdr* ehdr = (const Elf64_Ehdr*) base;
    if (memcmp(ehdr->e_ident, ELFMAG, SELFMAG) != 0) return nullptr;
    if (ehdr->e_ident[EI_CLASS] != ELFCLASS64) return nullptr;
    if (ehdr->e_phoff == 0 || ehdr->e_phnum == 0) return nullptr;
    const Elf64_Phdr* phdr = (const Elf64_Phdr*)(base + ehdr->e_phoff);
    const Elf64_Dyn* dyn = nullptr;
    for (int i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type == PT_DYNAMIC) {
            dyn = (const Elf64_Dyn*)(base + phdr[i].p_vaddr);
            break;
        }
    }
    if (!dyn) return nullptr;
    const Elf64_Sym* symtab = nullptr;
    const char* strtab = nullptr;
    const Elf64_Rela* rela = nullptr;
    size_t rela_count = 0;
    for (const Elf64_Dyn* d = dyn; d->d_tag != DT_NULL; d++) {
        switch (d->d_tag) {
            case DT_SYMTAB:   symtab = (const Elf64_Sym*)(base + d->d_un.d_ptr); break;
            case DT_STRTAB:   strtab = (const char*)(base + d->d_un.d_ptr); break;
            case DT_JMPREL:   rela   = (const Elf64_Rela*)(base + d->d_un.d_ptr); break;
            case DT_PLTRELSZ: rela_count = d->d_un.d_val / sizeof(Elf64_Rela); break;
            default: break;
        }
    }
    if (!symtab || !strtab || !rela || rela_count == 0) return nullptr;
    for (size_t i = 0; i < rela_count; i++) {
        uint32_t sym_idx = ELF64_R_SYM(rela[i].r_info);
        if (sym_idx == 0) continue;
        const char* name = strtab + symtab[sym_idx].st_name;
        if (name && strcmp(name, symbol) == 0)
            return (void**)(base + rela[i].r_offset);
    }
    return nullptr;
}

// Read the real protection of the page that contains `addr` from /proc/self/maps.
static int page_prot_of(uintptr_t addr) {
    int fd = (int) syscall(__NR_openat, -100, "/proc/self/maps", O_RDONLY, 0);
    if (fd < 0) return PROT_READ;
    char buf[4096];
    char line[512];
    size_t ll = 0;
    ssize_t n;
    int prot = PROT_READ;
    bool found = false;
    while (!found && (n = read(fd, buf, sizeof(buf))) > 0) {
        for (ssize_t i = 0; i < n && !found; i++) {
            char c = buf[i];
            if (ll < sizeof(line) - 1) line[ll++] = c;
            if (c == '\n') {
                line[ll] = 0;
                unsigned long lo = 0, hi = 0;
                char perms[8] = {0};
                if (sscanf(line, "%lx-%lx %7s", &lo, &hi, perms) == 3) {
                    if (addr >= lo && addr < hi) {
                        prot = 0;
                        if (perms[0] == 'r') prot |= PROT_READ;
                        if (perms[1] == 'w') prot |= PROT_WRITE;
                        if (perms[2] == 'x') prot |= PROT_EXEC;
                        found = true;
                    }
                }
                ll = 0;
            }
        }
    }
    close(fd);
    return found ? prot : PROT_READ;
}

static void patch_one(uintptr_t base, const char* sym, void* hook, void** orig_out) {
    if (!orig_out || !*orig_out) return;   // original not resolved -> skip
    void** slot = find_got_slot_at(base, sym);
    if (!slot) return;
    if (*slot == hook) return;             // already patched
    uintptr_t page = (uintptr_t) slot & ~0xFFFULL;
    int prot = page_prot_of(page);
    if (mprotect((void*) page, 0x1000, PROT_READ | PROT_WRITE) != 0) return;
    *slot = hook;
    mprotect((void*) page, 0x1000, prot);
}

static int patch_cb(struct dl_phdr_info* info, size_t, void*) {
    if (!info || info->dlpi_addr == 0) return 0;          // skip main exe
    uintptr_t base = (uintptr_t) info->dlpi_addr;
    if (base < 0x10000000ULL) return 0;
    patch_one(base, "fopen",   (void*) hook_fopen,   (void**) &orig_fopen);
    patch_one(base, "fopen64", (void*) hook_fopen64, (void**) &orig_fopen64);
    patch_one(base, "open",    (void*) hook_open,    (void**) &orig_open);
    patch_one(base, "open64",  (void*) hook_open64,  (void**) &orig_open64);
    patch_one(base, "openat",  (void*) hook_openat,  (void**) &orig_openat);
    return 0;
}

static void ensure_originals() {
    if (!orig_fopen)   orig_fopen   = (FILE*(*)(const char*, const char*)) dlsym(RTLD_DEFAULT, "fopen");
    if (!orig_fopen64) orig_fopen64 = (FILE*(*)(const char*, const char*)) dlsym(RTLD_DEFAULT, "fopen64");
    if (!orig_open)    orig_open    = (int(*)(const char*, int, ...))      dlsym(RTLD_DEFAULT, "open");
    if (!orig_open64)  orig_open64  = (int(*)(const char*, int, ...))      dlsym(RTLD_DEFAULT, "open64");
    if (!orig_openat)  orig_openat  = (int(*)(int, const char*, int, ...)) dlsym(RTLD_DEFAULT, "openat");
}

static void rescan() {
    ensure_originals();
    pthread_mutex_lock(&g_patch_mutex);
    dl_iterate_phdr(patch_cb, nullptr);   // Bionic-safe (no dlinfo)
    pthread_mutex_unlock(&g_patch_mutex);
}

static void* rescan_thread(void*) {
    pthread_setname_np(pthread_self(), "hwuiTask3");
    // fast window right after start (libUE4 / libtersafe load a few seconds later)
    for (int i = 0; i < 45; i++) { usleep(2 * 1000 * 1000); rescan(); }
    for (;;)                     { usleep(15 * 1000 * 1000); rescan(); }
    return nullptr;
}

extern "C" void stealth_hooks_install() {
    static volatile int s_started = 0;
    if (__sync_lock_test_and_set(&s_started, 1)) return;
    rescan();
    pthread_t t;
    if (pthread_create(&t, nullptr, rescan_thread, nullptr) == 0)
        pthread_detach(t);
}
