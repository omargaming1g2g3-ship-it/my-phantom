// language: C++, file: app/src/main/cpp/stealth_hooks.cpp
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
#include <elf.h>
#include "safe_mem.h"

// ---- GOT hook implementation ----
// Based on ur::plthook (smlc666/urhook) and elf-got-patcher (LeoChen-CoreMind)
// Key: modify GOT pointers only, never .text. Avoids libc hash detection.

static void** find_got_slot(const char* module_name, const char* symbol) {
    void* handle = dlopen(module_name, RTLD_NOLOAD | RTLD_NOW);
    if (!handle) return nullptr;

    struct link_map* lm = nullptr;
    if (dlinfo(handle, RTLD_DI_LINKMAP, &lm) != 0 || !lm) {
        dlclose(handle);
        return nullptr;
    }

    Elf64_Ehdr* ehdr = (Elf64_Ehdr*)lm->l_addr;
    if (ehdr->e_ident[EI_MAG0] != ELFMAG0) { dlclose(handle); return nullptr; }

    Elf64_Phdr* phdr = (Elf64_Phdr*)(lm->l_addr + ehdr->e_phoff);
    Elf64_Dyn* dyn = nullptr;
    for (int i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type == PT_DYNAMIC) {
            dyn = (Elf64_Dyn*)(lm->l_addr + phdr[i].p_vaddr);
            break;
        }
    }
    if (!dyn) { dlclose(handle); return nullptr; }

    Elf64_Sym* symtab = nullptr;
    const char* strtab = nullptr;
    Elf64_Rela* rela = nullptr;
    size_t rela_count = 0;

    for (Elf64_Dyn* d = dyn; d->d_tag != DT_NULL; d++) {
        switch (d->d_tag) {
            case DT_SYMTAB: symtab = (Elf64_Sym*)(lm->l_addr + d->d_un.d_ptr); break;
            case DT_STRTAB: strtab = (const char*)(lm->l_addr + d->d_un.d_ptr); break;
            case DT_JMPREL: rela = (Elf64_Rela*)(lm->l_addr + d->d_un.d_ptr); break;
            case DT_PLTRELSZ: rela_count = d->d_un.d_val / sizeof(Elf64_Rela); break;
        }
    }
    if (!symtab || !strtab || !rela) { dlclose(handle); return nullptr; }

    for (size_t i = 0; i < rela_count; i++) {
        uint32_t sym_idx = ELF64_R_SYM(rela[i].r_info);
        if (sym_idx == 0) continue;
        const char* name = strtab + symtab[sym_idx].st_name;
        if (strcmp(name, symbol) == 0) {
            void** slot = (void**)(lm->l_addr + rela[i].r_offset);
            dlclose(handle);
            return slot;
        }
    }
    dlclose(handle);
    return nullptr;
}

static void* got_hook_symbol(const char* module_name, const char* symbol, void* hook) {
    void** slot = find_got_slot(module_name, symbol);
    if (!slot) return nullptr;

    uintptr_t page = (uintptr_t)slot & ~0xFFFULL;
    if (mprotect((void*)page, 0x2000, PROT_READ | PROT_WRITE) != 0) return nullptr;

    void* orig = *slot;
    *slot = hook;

    mprotect((void*)page, 0x2000, PROT_READ);
    return orig;
}

// ---- /proc filtering ----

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

static FILE* filtered_maps_file() {
    int src = (int)syscall(__NR_openat, -100, "/proc/self/maps", 0, 0);
    if (src < 0) return nullptr;
    int dst = (int)syscall(__NR_memfd_create, "m", 0);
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

static FILE* filtered_status_file() {
    int src = (int)syscall(__NR_openat, -100, "/proc/self/status", 0, 0);
    if (src < 0) return nullptr;
    int dst = (int)syscall(__NR_memfd_create, "m", 0);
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
    int src = (int)syscall(__NR_openat, -100, "/proc/self/net/unix", 0, 0);
    if (src < 0) return nullptr;
    int dst = (int)syscall(__NR_memfd_create, "m", 0);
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

// ---- Hook wrappers ----

static FILE* (*orig_fopen)(const char*, const char*) = nullptr;
static FILE* (*orig_fopen64)(const char*, const char*) = nullptr;
static int (*orig_open)(const char*, int, ...) = nullptr;
static int (*orig_open64)(const char*, int, ...) = nullptr;
static int (*orig_openat)(int, const char*, int, ...) = nullptr;

static FILE* hook_fopen(const char* p, const char* m) {
    if (is_maps_path(p))   { FILE* f = filtered_maps_file(); if (f) return f; }
    if (is_status_path(p)) { FILE* f = filtered_status_file(); if (f) return f; }
    if (is_net_unix_path(p)) { FILE* f = filtered_net_unix_file(); if (f) return f; }
    if (!orig_fopen) return nullptr;
    return orig_fopen(p, m);
}

static FILE* hook_fopen64(const char* p, const char* m) {
    if (is_maps_path(p))   { FILE* f = filtered_maps_file(); if (f) return f; }
    if (is_status_path(p)) { FILE* f = filtered_status_file(); if (f) return f; }
    if (is_net_unix_path(p)) { FILE* f = filtered_net_unix_file(); if (f) return f; }
    if (!orig_fopen64) return nullptr;
    return orig_fopen64(p, m);
}

static int hook_open(const char* p, int flags, ...) {
    if (is_maps_path(p))   { FILE* f = filtered_maps_file(); if (f) return fileno(f); }
    if (is_status_path(p)) { FILE* f = filtered_status_file(); if (f) return fileno(f); }
    if (is_net_unix_path(p)) { FILE* f = filtered_net_unix_file(); if (f) return fileno(f); }
    int mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    if (!orig_open) { errno = ENOSYS; return -1; }
    return orig_open(p, flags, mode);
}

static int hook_open64(const char* p, int flags, ...) {
    if (is_maps_path(p))   { FILE* f = filtered_maps_file(); if (f) return fileno(f); }
    if (is_status_path(p)) { FILE* f = filtered_status_file(); if (f) return fileno(f); }
    if (is_net_unix_path(p)) { FILE* f = filtered_net_unix_file(); if (f) return fileno(f); }
    int mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    if (!orig_open64) { errno = ENOSYS; return -1; }
    return orig_open64(p, flags, mode);
}

static int hook_openat(int dirfd, const char* p, int flags, ...) {
    if (is_maps_path(p))   { FILE* f = filtered_maps_file(); if (f) return fileno(f); }
    if (is_status_path(p)) { FILE* f = filtered_status_file(); if (f) return fileno(f); }
    if (is_net_unix_path(p)) { FILE* f = filtered_net_unix_file(); if (f) return fileno(f); }
    int mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    if (!orig_openat) { errno = ENOSYS; return -1; }
    return orig_openat(dirfd, p, flags, mode);
}

extern "C" void stealth_hooks_install() {
    const char* targets[] = { "libUE4.so", "libc.so", nullptr };
    for (int i = 0; targets[i]; i++) {
        if (!orig_fopen) {
            orig_fopen = (FILE*(*)(const char*, const char*))got_hook_symbol(
                targets[i], "fopen", (void*)hook_fopen);
        }
        if (!orig_fopen64) {
            orig_fopen64 = (FILE*(*)(const char*, const char*))got_hook_symbol(
                targets[i], "fopen64", (void*)hook_fopen64);
        }
        if (!orig_open) {
            orig_open = (int(*)(const char*, int, ...))got_hook_symbol(
                targets[i], "open", (void*)hook_open);
        }
        if (!orig_open64) {
            orig_open64 = (int(*)(const char*, int, ...))got_hook_symbol(
                targets[i], "open64", (void*)hook_open64);
        }
        if (!orig_openat) {
            orig_openat = (int(*)(int, const char*, int, ...))got_hook_symbol(
                targets[i], "openat", (void*)hook_openat);
        }
    }
}
