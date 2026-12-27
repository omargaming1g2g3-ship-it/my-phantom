// language: C++, file: app/src/main/cpp/memfd_loader.cpp
#define _GNU_SOURCE
#include <unistd.h>
#include <dlfcn.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <android/log.h>
#include <sys/mman.h>
#include <elf.h>
#include "syscall_raw.h"

#define TAG "anon_ldr"

static uint64_t derive_key() {
    return 0x4F2A9C1E5B8D7F33ULL;
}

static inline void splitmix(uint64_t* s) {
    uint64_t z = (*s += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    *s = z ^ (z >> 31);
}

struct LoadedElf {
    uint8_t* base;
    size_t size;
    Elf64_Ehdr* ehdr;
};

static LoadedElf load_elf_anonymous(const uint8_t* data, size_t size) {
    LoadedElf result{nullptr, 0, nullptr};

    if (size < sizeof(Elf64_Ehdr)) return result;
    const Elf64_Ehdr* ehdr = (const Elf64_Ehdr*)data;
    if (memcmp(ehdr->e_ident, ELFMAG, SELFMAG) != 0) return result;
    if (ehdr->e_machine != EM_AARCH64) return result;

    uintptr_t min_vaddr = UINTPTR_MAX, max_vaddr = 0;
    for (int i = 0; i < ehdr->e_phnum; i++) {
        const Elf64_Phdr* ph = (const Elf64_Phdr*)(data + ehdr->e_phoff + i * ehdr->e_phentsize);
        if (ph->p_type != PT_LOAD) continue;
        if (ph->p_vaddr < min_vaddr) min_vaddr = ph->p_vaddr;
        if (ph->p_vaddr + ph->p_memsz > max_vaddr) max_vaddr = ph->p_vaddr + ph->p_memsz;
    }
    if (min_vaddr == UINTPTR_MAX) return result;

    size_t total_size = max_vaddr - min_vaddr;
    total_size = (total_size + 0xFFF) & ~0xFFFULL;

    void* mem = mmap(nullptr, total_size, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) return result;

    uint8_t* base = (uint8_t*)mem;
    uint8_t* image = base - min_vaddr;

    for (int i = 0; i < ehdr->e_phnum; i++) {
        const Elf64_Phdr* ph = (const Elf64_Phdr*)(data + ehdr->e_phoff + i * ehdr->e_phentsize);
        if (ph->p_type != PT_LOAD) continue;
        if (ph->p_filesz > 0) {
            memcpy(image + ph->p_vaddr, data + ph->p_offset, ph->p_filesz);
        }
        if (ph->p_memsz > ph->p_filesz) {
            memset(image + ph->p_vaddr + ph->p_filesz, 0, ph->p_memsz - ph->p_filesz);
        }
    }

    const Elf64_Dyn* dyn = nullptr;
    for (int i = 0; i < ehdr->e_phnum; i++) {
        const Elf64_Phdr* ph = (const Elf64_Phdr*)(data + ehdr->e_phoff + i * ehdr->e_phentsize);
        if (ph->p_type == PT_DYNAMIC) {
            dyn = (const Elf64_Dyn*)(image + ph->p_vaddr);
            break;
        }
    }

    if (dyn) {
        const Elf64_Rela* rela = nullptr;
        size_t rela_count = 0;
        for (const Elf64_Dyn* d = dyn; d->d_tag != DT_NULL; d++) {
            switch (d->d_tag) {
                case DT_RELA: rela = (const Elf64_Rela*)(image + d->d_un.d_ptr); break;
                case DT_RELASZ: rela_count = d->d_un.d_val / sizeof(Elf64_Rela); break;
                default: break;
            }
        }
        for (size_t i = 0; i < rela_count; i++) {
            uint32_t type = ELF64_R_TYPE(rela[i].r_info);
            uintptr_t target = (uintptr_t)(image + rela[i].r_offset);
            if (type == R_AARCH64_RELATIVE) {
                *(uint64_t*)target = (uint64_t)(image + rela[i].r_addend);
            } else if (type == R_AARCH64_ABS64) {
                *(uint64_t*)target = (uint64_t)(image + rela[i].r_addend);
            }
        }
    }

    for (int i = 0; i < ehdr->e_phnum; i++) {
        const Elf64_Phdr* ph = (const Elf64_Phdr*)(data + ehdr->e_phoff + i * ehdr->e_phentsize);
        if (ph->p_type != PT_LOAD) continue;
        int prot = 0;
        if (ph->p_flags & PF_R) prot |= PROT_READ;
        if (ph->p_flags & PF_W) prot |= PROT_WRITE;
        if (ph->p_flags & PF_X) prot |= PROT_EXEC;
        uintptr_t page_start = ((uintptr_t)(image + ph->p_vaddr)) & ~0xFFFULL;
        uintptr_t page_end = ((uintptr_t)(image + ph->p_vaddr + ph->p_memsz) + 0xFFF) & ~0xFFFULL;
        mprotect((void*)page_start, page_end - page_start, prot);
    }

    __builtin___clear_cache((char*)base, (char*)(base + total_size));

    // Wipe ELF header
    memset(base, 0, sizeof(Elf64_Ehdr));
    // Wipe program headers
    if (data && ehdr->e_phoff + (size_t)ehdr->e_phnum * ehdr->e_phentsize <= size) {
        memset(base + ehdr->e_phoff, 0, (size_t)ehdr->e_phnum * ehdr->e_phentsize);
    }
    // Wipe dynamic section
    if (dyn && (uintptr_t)dyn >= (uintptr_t)base &&
        (uintptr_t)dyn + sizeof(Elf64_Dyn) <= (uintptr_t)(base + total_size)) {
        size_t dyn_size = 0;
        for (const Elf64_Dyn* d = dyn; d->d_tag != DT_NULL; d++) dyn_size += sizeof(Elf64_Dyn);
        if (dyn_size > 0) memset((void*)dyn, 0, dyn_size);
    }

    result.base = base;
    result.size = total_size;
    result.ehdr = (Elf64_Ehdr*)base;
    return result;
}

extern "C" void* phantom_dlopen_mem(const uint8_t* enc, size_t sz, const char* name) {
    (void)name;
    if (!enc || sz < 64) return nullptr;

    uint8_t* dec = (uint8_t*)malloc(sz);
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

    LoadedElf le = load_elf_anonymous(dec, sz);
    free(dec);
    if (!le.base) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "ELF load failed");
        return nullptr;
    }

    return le.base;
}
