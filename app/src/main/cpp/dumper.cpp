// language: C++, file: app/src/main/cpp/dumper.cpp
#define _GNU_SOURCE
#include <link.h>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <algorithm>
#include <elf.h>
#include "safe_mem.h"
#include "str_enc.h"

#define DSTR(lit) ([]{ \
    static char _b[sizeof(lit)]; \
    static bool _i = false; \
    if (!_i) { \
        constexpr phantom_str::Enc<sizeof(lit)> _e(lit); \
        _e.decode(_b); \
        _i = true; \
    } \
    return _b; \
}())

struct Seg { uintptr_t s, e; bool exec; };
static std::vector<Seg> g_segs;

static int phdr_cb(struct dl_phdr_info* info, size_t, void*) {
    if (!info->dlpi_name || !strstr(info->dlpi_name, DSTR("libUE4.so"))) return 0;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const auto& ph = info->dlpi_phdr[i];
        if (ph.p_type != PT_LOAD) continue;
        if (!(ph.p_flags & PF_R)) continue;
        uintptr_t s = (uintptr_t)info->dlpi_addr + ph.p_vaddr;
        uintptr_t e = s + ph.p_memsz;
        g_segs.push_back({s, e, (ph.p_flags & PF_X) != 0});
    }
    return 1;
}

static uintptr_t module_base() {
    struct Ctx { uintptr_t base; } c{0};
    dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* d) -> int {
        auto* x = static_cast<Ctx*>(d);
        if (info->dlpi_name && strstr(info->dlpi_name, DSTR("libUE4.so"))) {
            x->base = (uintptr_t)info->dlpi_addr;
            return 1;
        }
        return 0;
    }, &c);
    return c.base;
}

static bool plausible(uintptr_t p) {
    return p >= 0x10000000ULL && p < 0x800000000000ULL && (p & 7) == 0;
}

static bool decode_fname_entry(uintptr_t entry, char* out, int max) {
    uint16_t hdr = 0;
    if (!phantom_safe_read(entry, &hdr, 2)) return false;
    bool wide = (hdr & 1) != 0;
    int len = hdr >> 1;
    if (len <= 0 || len > 64) return false;
    if (wide) {
        uint16_t w[64]{};
        if (!phantom_safe_read(entry + 2, w, (size_t)len * 2)) return false;
        int n = std::min(len, max - 1);
        for (int i = 0; i < n; i++) out[i] = (char)(w[i] & 0xFF);
        out[n] = 0;
    } else {
        uint8_t b[64]{};
        if (!phantom_safe_read(entry + 2, b, (size_t)len)) return false;
        int n = std::min(len, max - 1);
        memcpy(out, b, (size_t)n);
        out[n] = 0;
    }
    return true;
}

static bool gnames_blocks(uintptr_t g, uintptr_t* out) {
    uintptr_t b = 0;
    if (phantom_safe_read(g + 8, &b, 8) && plausible(b)) { *out = b; return true; }
    uintptr_t pool = 0;
    if (phantom_safe_read(g, &pool, 8) && plausible(pool)) {
        if (phantom_safe_read(pool + 8, &b, 8) && plausible(b)) { *out = b; return true; }
    }
    return false;
}

static bool looks_like_gnames(uintptr_t g) {
    uintptr_t blocks = 0;
    if (!gnames_blocks(g, &blocks)) return false;
    uintptr_t b0 = 0;
    if (!phantom_safe_read(blocks, &b0, 8) || !plausible(b0)) return false;
    char s[64];
    if (!decode_fname_entry(b0, s, sizeof(s))) return false;
    return strcmp(s, DSTR("None")) == 0
        || strcmp(s, DSTR("ByteProperty")) == 0
        || strcmp(s, DSTR("IntProperty")) == 0;
}

static bool looks_like_guobject(uintptr_t g, uintptr_t gnames_addr) {
    uintptr_t chunks = 0;
    if (!phantom_safe_read(g, &chunks, 8) || !plausible(chunks)) return false;
    uintptr_t c0 = 0;
    if (!phantom_safe_read(chunks, &c0, 8) || !plausible(c0)) return false;
    uintptr_t obj0 = 0;
    if (!phantom_safe_read(c0, &obj0, 8) || !plausible(obj0)) return false;
    uintptr_t cls = 0;
    if (!phantom_safe_read(obj0 + 0x10, &cls, 8) || !plausible(cls)) return false;
    uint32_t ni = 0;
    if (!phantom_safe_read(cls + 0x18, &ni, 4)) return false;
    uintptr_t blocks = 0;
    if (!gnames_blocks(gnames_addr, &blocks)) return false;
    uint32_t ci = ni >> 16, off = (ni & 0xFFFF) * 2;
    if (ci > 4095) return false;
    uintptr_t blk = 0;
    if (!phantom_safe_read(blocks + ci * 8, &blk, 8) || !plausible(blk)) return false;
    char nm[64];
    if (!decode_fname_entry(blk + off, nm, sizeof(nm))) return false;
    return strcmp(nm, DSTR("Class")) == 0
        || strcmp(nm, DSTR("Object")) == 0
        || strncmp(nm, DSTR("Default__"), 9) == 0;
}

static void scan_adrp_ldr(const uint8_t* buf, size_t n, uintptr_t pcBase, std::vector<uintptr_t>& out) {
    for (size_t i = 0; i + 16 <= n; i += 4) {
        uint32_t in1;
        memcpy(&in1, buf + i, 4);
        if ((in1 & 0x9F000000u) != 0x90000000u) continue;
        int rd = in1 & 0x1F;
        uint32_t immlo = (in1 >> 29) & 3;
        uint32_t immhi = (in1 >> 5) & 0x7FFFF;
        int64_t imm = ((int64_t)((immhi << 2) | immlo) << 43) >> 31;
        uintptr_t page = ((pcBase + i) & ~0xFFFULL) + (uintptr_t)imm;
        for (int k = 1; k <= 3; k++) {
            if (i + (k + 1) * 4 > n) break;
            uint32_t in2;
            memcpy(&in2, buf + i + k * 4, 4);
            if ((in2 & 0xFFC00000u) != 0xF9400000u) continue;
            int rn = (in2 >> 5) & 0x1F;
            if (rn != rd) continue;
            uint32_t imm12 = (in2 >> 10) & 0xFFF;
            out.push_back(page + (uintptr_t)imm12 * 8);
            break;
        }
    }
}

extern "C" bool phantom_dump_offsets(uint64_t* out_uw, uint64_t* out_gn, uint64_t* out_go) {
    g_segs.clear();
    uintptr_t base = module_base();
    if (!base) return false;
    dl_iterate_phdr(phdr_cb, nullptr);
    if (g_segs.empty()) return false;

    std::vector<uintptr_t> targets;
    const size_t CHUNK = 4 * 1024 * 1024;
    for (const Seg& sg : g_segs) {
        if (!sg.exec) continue;
        for (uintptr_t a = sg.s; a < sg.e; a += CHUNK) {
            size_t n = (size_t)std::min<uintptr_t>(CHUNK, sg.e - a);
            uint8_t* buf = (uint8_t*)malloc(n);
            if (!buf) continue;
            if (phantom_safe_read(a, buf, n)) scan_adrp_ldr(buf, n, a, targets);
            free(buf);
        }
    }

    std::sort(targets.begin(), targets.end());
    targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
    if (targets.size() > 300000) targets.resize(300000);

    uintptr_t gnames_addr = 0, guobject_addr = 0, world_addr = 0;
    for (uintptr_t t : targets) {
        if (looks_like_gnames(t)) { gnames_addr = t; break; }
    }

    if (gnames_addr) {
        for (uintptr_t t : targets) {
            if (looks_like_guobject(t, gnames_addr)) { guobject_addr = t; break; }
        }
    }

    for (uintptr_t t : targets) {
        uintptr_t w = 0;
        if (!phantom_safe_read(t, &w, 8) || !plausible(w)) continue;
        uintptr_t gs = 0;
        if (phantom_safe_read(w + 0x428, &gs, 8) && plausible(gs)) {
            world_addr = t;
            break;
        }
    }

    *out_gn = gnames_addr   ? (uint64_t)(gnames_addr   - base) : 0;
    *out_go = guobject_addr ? (uint64_t)(guobject_addr - base) : 0;
    *out_uw = world_addr    ? (uint64_t)(world_addr    - base) : 0;

    return (*out_gn != 0 && *out_go != 0);
}
