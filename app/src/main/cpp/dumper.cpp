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

// ---- FName decoding ----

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

// ---- GObjects detection (UEAnalyzerKitty-style) ----

static bool looks_like_gobjects(uintptr_t g, int* out_layout) {
    uintptr_t chunks = 0;
    if (!phantom_safe_read(g, &chunks, 8) || !plausible(chunks)) return false;

    // Layout A: Objects +0x10, NumObjects +0x18 (32-bit)
    uintptr_t objs = 0; uint32_t num = 0;
    if (phantom_safe_read(g + 0x10, &objs, 8) && plausible(objs) &&
        phantom_safe_read(g + 0x18, &num, 4) && num > 0 && num < 2000000) {
        int valid = 0;
        for (int i = 0; i < 8; i++) {
            uintptr_t o = 0;
            if (phantom_safe_read(objs + i * 0x10, &o, 8) && plausible(o)) valid++;
        }
        if (valid >= 6) { *out_layout = 0x10; return true; }
    }

    // Layout B: Objects +0x10, NumObjects +0x1C (64-bit)
    if (phantom_safe_read(g + 0x10, &objs, 8) && plausible(objs) &&
        phantom_safe_read(g + 0x1C, &num, 4) && num > 0 && num < 2000000) {
        int valid = 0;
        for (int i = 0; i < 8; i++) {
            uintptr_t o = 0;
            if (phantom_safe_read(objs + i * 0x18, &o, 8) && plausible(o)) valid++;
        }
        if (valid >= 6) { *out_layout = 0x18; return true; }
    }

    return false;
}

// ---- PUBG GNames profile (from MobileDumper-7 PUBG.h) ----

// Pattern: "81 80 52 ? ? ? ? ? 81 80 52 ? 03 1F 2A" (Android)
// Step: 0x1F
static bool find_gnames_pattern(uintptr_t* out_addr) {
    static const uint8_t pattern[] = {
        0x81, 0x80, 0x52, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x81, 0x80, 0x52, 0x00, 0x03, 0x1F, 0x2A
    };
    static const uint8_t mask[] = {
        0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xFF, 0xFF, 0xFF, 0x00, 0xFF, 0xFF, 0xFF
    };
    const size_t pat_len = sizeof(pattern);

    std::vector<uintptr_t> matches;
    for (const Seg& sg : g_segs) {
        if (!sg.exec) continue;
        uintptr_t a = sg.s;
        while (a + pat_len <= sg.e) {
            uint8_t buf[64];
            size_t n = std::min<size_t>(sizeof(buf), sg.e - a);
            if (!phantom_safe_read(a, buf, n)) { a += 4; continue; }

            for (size_t i = 0; i + pat_len <= n; i += 4) {
                bool ok = true;
                for (size_t j = 0; j < pat_len; j++) {
                    if ((buf[i + j] & mask[j]) != (pattern[j] & mask[j])) {
                        ok = false;
                        break;
                    }
                }
                if (ok) {
                    matches.push_back(a + i);
                    if (matches.size() >= 3) break;
                }
            }
            if (matches.size() >= 3) break;
            a += n - pat_len;
        }
        if (matches.size() >= 3) break;
    }

    if (matches.empty()) return false;

    for (uintptr_t m : matches) {
        // Read 10 instructions (40 bytes) after match
        uint32_t insns[10]{};
        if (!phantom_safe_read(m, insns, sizeof(insns))) continue;

        // Find ADRP and compute final address
        // ADRP: bits [31] = 1, [28:24] = 10000, [23:5] = immhi, [30:29] = immlo
        for (int i = 0; i < 10; i++) {
            uint32_t insn = insns[i];
            if ((insn & 0x9F000000u) != 0x90000000u) continue; // ADRP
            int rd = insn & 0x1F;
            uint32_t immlo = (insn >> 29) & 3;
            uint32_t immhi = (insn >> 5) & 0x7FFFF;
            int64_t imm = ((int64_t)((immhi << 2) | immlo) << 43) >> 31;
            uintptr_t page = ((m + i * 4) & ~0xFFFULL) + (uintptr_t)imm;

            // Look for LDR with same register (simplified)
            for (int j = i + 1; j < 10 && j <= i + 3; j++) {
                uint32_t insn2 = insns[j];
                if ((insn2 & 0xFFC00000u) != 0xF9400000u) continue; // LDR
                int rn = (insn2 >> 5) & 0x1F;
                if (rn != rd) continue;
                uint32_t imm12 = (insn2 >> 10) & 0xFFF;
                uintptr_t addr = page + (uintptr_t)imm12 * 8;
                *out_addr = addr;
                return true;
            }
        }
    }
    return false;
}

// DecryptGNames from PUBG.h
static void decrypt_gnames(uintptr_t* names_ptr) {
    uintptr_t p = *names_ptr;
    if (!plausible(p)) return;

    int64_t var_2;
    int64_t var_5[16]{};

    uint64_t val = 0;
    if (!phantom_safe_read(p, &val, 8)) return;
    var_2 = ((int64_t)val - 100) / 3;
    if (var_2 <= 0 || var_2 > 16) return;

    uint64_t next = 0;
    if (!phantom_safe_read(p + 8, &next, 8)) return;
    var_5[var_2 - 1] = (int64_t)next;

    while (var_2 - 2 >= 0) {
        uint64_t cur = 0;
        if (!phantom_safe_read((uintptr_t)var_5[var_2 - 1], &cur, 8)) break;
        var_5[var_2 - 2] = (int64_t)cur;
        --var_2;
    }

    *names_ptr = (uintptr_t)var_5[0];
}

// ---- Scanning ----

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

// ---- Public API ----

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

    uintptr_t gobjects_addr = 0, gnames_addr = 0, world_addr = 0;
    int gobjects_layout = 0;

    // Step 1: find GObjects (unencrypted)
    for (uintptr_t t : targets) {
        if (looks_like_gobjects(t, &gobjects_layout)) {
            gobjects_addr = t;
            break;
        }
    }

    // Step 2: find GNames via PUBG pattern scan
    if (!find_gnames_pattern(&gnames_addr)) {
        // Fallback: try structural chain on targets
        for (uintptr_t t : targets) {
            uintptr_t p1 = 0, p2 = 0, p3 = 0;
            if (!phantom_safe_read(t, &p1, 8) || !plausible(p1)) continue;
            if (!phantom_safe_read(p1, &p2, 8) || !plausible(p2)) continue;
            if (!phantom_safe_read(p2, &p3, 8) || !plausible(p3)) continue;
            char s[64];
            if (decode_fname_entry(p3, s, sizeof(s))) {
                if (strcmp(s, DSTR("None")) == 0 || strcmp(s, DSTR("ByteProperty")) == 0) {
                    gnames_addr = t;
                    break;
                }
            }
        }
    }

    // Step 3: decrypt GNames (PUBG-specific)
    if (gnames_addr) {
        decrypt_gnames(&gnames_addr);
    }

    // Step 4: find UWorld via GObjects scan
    if (gobjects_addr) {
        uintptr_t objs = 0; uint32_t num = 0;
        uintptr_t objects_off = (gobjects_layout == 0x10) ? 0x10 : 0x10;
        uintptr_t num_off = (gobjects_layout == 0x10) ? 0x18 : 0x1C;
        phantom_safe_read(gobjects_addr + objects_off, &objs, 8);
        phantom_safe_read(gobjects_addr + num_off, &num, 4);
        if (plausible(objs) && num > 0 && num < 2000000) {
            for (uint32_t i = 0; i < std::min(num, 20000U); i++) {
                uintptr_t o = 0;
                if (!phantom_safe_read(objs + i * gobjects_layout, &o, 8) || !plausible(o)) continue;
                uintptr_t cls = 0;
                if (!phantom_safe_read(o + 0x10, &cls, 8) || !plausible(cls)) continue;
                uintptr_t gs = 0;
                if (phantom_safe_read(o + 0x428, &gs, 8) && plausible(gs)) {
                    world_addr = o;
                    break;
                }
            }
        }
    }

    *out_gn = gnames_addr   ? (uint64_t)(gnames_addr   - base) : 0;
    *out_go = gobjects_addr ? (uint64_t)(gobjects_addr - base) : 0;
    *out_uw = world_addr    ? (uint64_t)(world_addr    - base) : 0;

    return (*out_gn != 0 && *out_go != 0);
}
