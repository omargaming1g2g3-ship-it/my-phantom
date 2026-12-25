// language: C++, file: app/src/main/cpp/ue.cpp
#include "phantom_shm.h"
#include "safe_mem.h"
#include "str_enc.h"
#include <cstring>
#include <cmath>
#include <cstdio>
#include <vector>
#include <algorithm>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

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

static uint64_t g_off_uworld   = 0x10D1B788ULL;
static uint64_t g_off_gnames   = 0x89750B0ULL;
static uint64_t g_off_guobject = 0xEB04D00ULL;

static uintptr_t g_base = 0, g_gnames = 0, g_guobj = 0;
static uintptr_t g_blocks_cache = 0;
static uint32_t  g_stride_cache = 0;
static uintptr_t g_pc_cache  = 0;
static uintptr_t g_cam_cache = 0;

extern "C" uintptr_t ue_base() { return g_base; }
extern "C" uintptr_t ue_camera_of(uintptr_t pc);
extern "C" uintptr_t ue_find_pc();

extern "C" void ue_set_globals(uint64_t uw, uint64_t gn, uint64_t go) {
    if (uw > 0 && uw < 0x20000000ULL) g_off_uworld   = uw;
    if (gn > 0 && gn < 0x20000000ULL) g_off_gnames   = gn;
    if (go > 0 && go < 0x20000000ULL) g_off_guobject = go;
    if (g_base) {
        g_gnames = g_base + g_off_gnames;
        g_guobj  = g_base + g_off_guobject;
    }
    g_blocks_cache = 0; g_stride_cache = 0;
    g_pc_cache = 0; g_cam_cache = 0;
}

extern "C" void ue_set_base(uintptr_t b) {
    g_base = b;
    g_gnames = b + g_off_gnames;
    g_guobj  = b + g_off_guobject;
    g_blocks_cache = 0; g_stride_cache = 0;
    g_pc_cache = 0; g_cam_cache = 0;
}

template <typename T>
static T rdv(uintptr_t a, T def = T{}) {
    T v{};
    return phantom_safe_read(a, &v, sizeof(T)) ? v : def;
}

static bool valid_ptr(uintptr_t p) {
    return p >= 0x10000000ULL && p < 0x800000000000ULL && (p & 7) == 0;
}

static uintptr_t get_gnames_blocks() {
    if (g_blocks_cache) return g_blocks_cache;
    if (!g_gnames) return 0;
    uintptr_t blocks = rdv<uintptr_t>(g_gnames + 8);
    if (valid_ptr(blocks)) { g_blocks_cache = blocks; return blocks; }
    uintptr_t pool = rdv<uintptr_t>(g_gnames);
    if (valid_ptr(pool)) {
        blocks = rdv<uintptr_t>(pool + 8);
        if (valid_ptr(blocks)) { g_blocks_cache = blocks; return blocks; }
    }
    return 0;
}

static bool fname_decode(uintptr_t entry, char* out, int max) {
    uint16_t hdr = rdv<uint16_t>(entry, 0);
    bool wide = (hdr & 1) != 0;
    int len = hdr >> 1;
    if (len <= 0 || len > 64) return false;
    if (wide) {
        uint16_t w[64]{};
        if (!phantom_safe_read(entry + 2, w, (size_t) len * 2)) return false;
        int n = std::min(len, max - 1);
        for (int i = 0; i < n; i++) out[i] = (char) (w[i] & 0xFF);
        out[n] = 0;
    } else {
        uint8_t b[64]{};
        if (!phantom_safe_read(entry + 2, b, (size_t) len)) return false;
        int n = std::min(len, max - 1);
        memcpy(out, b, (size_t) n);
        out[n] = 0;
    }
    return true;
}

static bool object_name(uintptr_t obj, char* out, int max) {
    uintptr_t cls = rdv<uintptr_t>(obj + 0x10);
    if (!valid_ptr(cls)) return false;
    uint32_t idx = rdv<uint32_t>(cls + 0x18);
    uintptr_t blocks = get_gnames_blocks();
    if (!valid_ptr(blocks)) return false;
    uint32_t ci = idx >> 16, off = (idx & 0xFFFF) * 2;
    if (ci > 4095) return false;
    uintptr_t blk = rdv<uintptr_t>(blocks + ci * 8);
    if (!valid_ptr(blk)) return false;
    return fname_decode(blk + off, out, max);
}

template <typename F>
static void for_each_object(F fn) {
    uintptr_t chunks = rdv<uintptr_t>(g_guobj);
    uint32_t  num    = rdv<uint32_t>(g_guobj + 12);
    if (num == 0 || num > 1000000) num = rdv<uint32_t>(g_guobj + 8);
    if (!valid_ptr(chunks) || !num) return;
    if (!g_stride_cache) {
        uintptr_t c0 = rdv<uintptr_t>(chunks);
        if (valid_ptr(c0)) {
            auto has = [&](uint32_t st) -> bool {
                for (int i = 0; i < 4; i++) {
                    uintptr_t o = rdv<uintptr_t>(c0 + i * st);
                    if (!valid_ptr(o)) continue;
                    uintptr_t c = rdv<uintptr_t>(o + 0x10);
                    if (valid_ptr(c)) return true;
                }
                return false;
            };
            if (has(0x10))      g_stride_cache = 0x10;
            else if (has(0x18)) g_stride_cache = 0x18;
            else if (has(0x20)) g_stride_cache = 0x20;
            else                g_stride_cache = 0x10;
        } else g_stride_cache = 0x10;
    }
    const uint32_t stride = g_stride_cache;
    const uint32_t CH = 4096;
    uint32_t nch = (num + CH - 1) / CH;
    if (nch > 256) nch = 256;
    for (uint32_t c = 0; c < nch; c++) {
        uintptr_t chunk = rdv<uintptr_t>(chunks + c * 8);
        if (!valid_ptr(chunk)) continue;
        uint32_t n = (c == nch - 1) ? (num - c * CH) : CH;
        std::vector<uint8_t> buf((size_t) n * stride);
        if (phantom_safe_read(chunk, buf.data(), buf.size())) {
            for (uint32_t i = 0; i < n; i++) {
                uintptr_t o;
                memcpy(&o, buf.data() + i * stride, 8);
                if (valid_ptr(o)) fn(o);
            }
        } else {
            for (uint32_t i = 0; i < n; i++) {
                uintptr_t o = rdv<uintptr_t>(chunk + i * stride);
                if (valid_ptr(o)) fn(o);
            }
        }
    }
}

static uintptr_t g_cls_char = 0, g_cls_pc = 0, g_cls_weapon = 0, g_cls_veh = 0, g_cls_crate = 0, g_cls_egg = 0;

// exact=true  → strcmp only (for Lv4 egg — must NOT match EggShell etc.)
// exact=false → prefix match (for characters, weapons — allow subclass names)
static void collect_class(uintptr_t& cache, const char* want, std::vector<uintptr_t>& out, bool exact) {
    const size_t wlen = strlen(want);
    for_each_object([&](uintptr_t o) {
        uintptr_t cls = rdv<uintptr_t>(o + 0x10);
        if (!valid_ptr(cls)) return;
        if (cache && cls == cache) { out.push_back(o); return; }
        char nm[64];
        if (!object_name(o, nm, sizeof(nm))) return;
        bool match = exact ? (strcmp(nm, want) == 0)
                           : (strncmp(nm, want, wlen) == 0);
        if (match) { cache = cls; out.push_back(o); }
    });
}

static void collect_class_any(uintptr_t& cache, const char* const* wants,
                              std::vector<uintptr_t>& out, bool exact) {
    for (int i = 0; wants[i]; ++i) {
        collect_class(cache, wants[i], out, exact);
        if (!out.empty()) return;
    }
}

static bool valid_cam(uintptr_t c) {
    if (!valid_ptr(c)) return false;
    float fov = rdv<float>(c + 0x444ULL, 0);
    if (fov < 20.f || fov > 130.f) return false;
    float x = rdv<float>(c + 0x454ULL, 0);
    float y = rdv<float>(c + 0x458ULL, 0);
    float z = rdv<float>(c + 0x45CULL, 0);
    if (x == 0 && y == 0 && z == 0) return false;
    return fabsf(x) < 1e7f && fabsf(y) < 1e7f && fabsf(z) < 1e7f;
}

extern "C" uintptr_t ue_find_pc() {
    const char* kPc[] = {
        DSTR("ASTExtraPlayerController"),
        DSTR("STExtraPlayerController"),
        DSTR("PlayerController"),
        nullptr
    };
    std::vector<uintptr_t> pcs;
    collect_class_any(g_cls_pc, kPc, pcs, false);
    const uintptr_t cands[] = { 0x548ULL, 0x4E8ULL, 0x498ULL };
    for (uintptr_t pc : pcs)
        for (uintptr_t off : cands) {
            uintptr_t c = rdv<uintptr_t>(pc + off);
            if (valid_cam(c)) return pc;
        }
    return 0;
}

extern "C" uintptr_t ue_find_pc_cached() {
    if (g_pc_cache && valid_ptr(g_pc_cache)) {
        uintptr_t c = ue_camera_of(g_pc_cache);
        if (valid_cam(c)) { g_cam_cache = c; return g_pc_cache; }
    }
    uintptr_t pc = ue_find_pc();
    g_pc_cache = pc;
    g_cam_cache = pc ? ue_camera_of(pc) : 0;
    return pc;
}

extern "C" uintptr_t ue_cam_cached() { return g_cam_cache; }

extern "C" uintptr_t ue_camera_of(uintptr_t pc) {
    const uintptr_t cands[] = { 0x548ULL, 0x4E8ULL, 0x498ULL };
    for (uintptr_t off : cands) {
        uintptr_t c = rdv<uintptr_t>(pc + off);
        if (valid_cam(c)) return c;
    }
    return 0;
}

extern "C" int ue_local_team(uintptr_t pc) {
    const uintptr_t cands[] = { 0x528ULL, 0x4C0ULL, 0x488ULL };
    for (uintptr_t off : cands) {
        uintptr_t p = rdv<uintptr_t>(pc + off);
        if (valid_ptr(p)) {
            int t = rdv<int32_t>(p + 0x998ULL, 0);
            if (t > 0 && t < 1000) return t;
        }
    }
    return 0;
}

extern "C" bool ue_validate_globals() {
    if (!g_gnames || !g_guobj) return false;
    uintptr_t blocks = get_gnames_blocks();
    if (!valid_ptr(blocks)) return false;
    uintptr_t b0 = rdv<uintptr_t>(blocks, 0);
    if (!valid_ptr(b0)) return false;
    char s[64];
    if (!fname_decode(b0, s, sizeof(s))) return false;
    if (strcmp(s, DSTR("None")) != 0
        && strcmp(s, DSTR("ByteProperty")) != 0
        && strcmp(s, DSTR("IntProperty")) != 0)
        return false;
    uintptr_t chunks = rdv<uintptr_t>(g_guobj, 0);
    if (!valid_ptr(chunks)) return false;
    uintptr_t c0 = rdv<uintptr_t>(chunks, 0);
    if (!valid_ptr(c0)) return false;
    uintptr_t obj0 = rdv<uintptr_t>(c0, 0);
    if (!valid_ptr(obj0)) return false;
    uintptr_t cls = rdv<uintptr_t>(obj0 + 0x10, 0);
    if (!valid_ptr(cls)) return false;
    uint32_t ni = rdv<uint32_t>(cls + 0x18, 0);
    uint32_t ci = ni >> 16, off = (ni & 0xFFFF) * 2;
    uintptr_t blk = rdv<uintptr_t>(blocks + ci * 8, 0);
    if (!valid_ptr(blk)) return false;
    char nm[64];
    if (!fname_decode(blk + off, nm, sizeof(nm))) return false;
    return strcmp(nm, DSTR("Class")) == 0
        || strcmp(nm, DSTR("Object")) == 0
        || strncmp(nm, DSTR("Default__"), 9) == 0;
}

static bool w2s(const float* w, const float* cp, const float* cr, float fov,
                int sw, int sh, float* out) {
    float dx = w[0] - cp[0], dy = w[1] - cp[1], dz = w[2] - cp[2];
    float yaw = cr[1] * (float) M_PI / 180.f;
    float pitch = cr[0] * (float) M_PI / 180.f;
    float cy = cosf(yaw), sy = sinf(yaw), cpp = cosf(pitch), sp = sinf(pitch);
    float fwdH = dx * cy + dy * sy;
    float right = -dx * sy + dy * cy;
    float upW = dz;
    float depth = fwdH * cpp + upW * sp;
    float up = -fwdH * sp + upW * cpp;
    if (depth <= 1.f) return false;
    float aspect = (float) sw / (float) sh;
    float f = 1.f / tanf(fov * (float) M_PI / 360.f);
    float ndcX = (right / depth) * f;
    float ndcY = (up / depth) * f * aspect;
    out[0] = (ndcX * 0.5f + 0.5f) * sw;
    out[1] = (0.5f - ndcY * 0.5f) * sh;
    return true;
}

static void aim_delta(const float* rot, const float* tgt, const float* cam,
                      float* dYaw, float* dPitch) {
    float dx = tgt[0] - cam[0], dy = tgt[1] - cam[1], dz = tgt[2] - cam[2];
    float horiz = sqrtf(dx * dx + dy * dy);
    float yaw = atan2f(dy, dx) * 180.f / (float) M_PI;
    float pitch = atan2f(dz, horiz) * 180.f / (float) M_PI;
    float a = yaw - rot[1], b = pitch - rot[0];
    while (a > 180.f) a -= 360.f;
    while (a < -180.f) a += 360.f;
    *dYaw = a;
    *dPitch = b;
}

static float read_fstring(uintptr_t a, char* out, int max) {
    out[0] = 0;
    uintptr_t ptr = rdv<uintptr_t>(a);
    int len = rdv<int32_t>(a + 8);
    if (!valid_ptr(ptr) || len <= 0 || len > 64) return 0;
    uint16_t w[64]{};
    if (phantom_safe_read(ptr, w, (size_t) len * 2)) {
        int n = std::min(len, max - 1), k = 0;
        for (int i = 0; i < n; i++) {
            char c = (char) (w[i] & 0xFF);
            if (c == 0) break;
            out[k++] = c;
        }
        out[k] = 0;
        return 1;
    }
    return 0;
}

// Stronger bot detection:
// - empty name = bot
// - "Bot_" prefix = bot (PUBG standard)
// - "_Bot" suffix = bot
// - "Bot" as whole name = bot
static int detect_bot(const char* name) {
    if (!name || name[0] == 0) return 1;
    if (strncmp(name, "Bot_", 4) == 0) return 1;
    if (strncmp(name, "Bot", 3) == 0 && (name[3] == 0 || name[3] == '_' || name[3] == '1' || name[3] == '0')) return 1;
    size_t n = strlen(name);
    if (n >= 4 && strcmp(name + n - 4, "_Bot") == 0) return 1;
    if (strstr(name, "_Bot_") != nullptr) return 1;
    return 0;
}

extern "C" int ue_fill_players(const float* camPos, const float* camRot, float fov,
                               int sw, int sh, int localTeam, float maxDist,
                               PhantomPlayer* out, int maxOut) {
    const char* kChars[] = {
        DSTR("ASTExtraPlayerCharacter"),
        DSTR("STExtraPlayerCharacter"),
        DSTR("ASTExtraBaseCharacter"),
        DSTR("STExtraBaseCharacter"),
        nullptr
    };
    std::vector<uintptr_t> chs;
    collect_class_any(g_cls_char, kChars, chs, false);
    int n = 0;
    for (uintptr_t ch : chs) {
        if (n >= maxOut) break;
        if (rdv<uint8_t>(ch + 0xA59ULL, 0)) continue;
        if (rdv<uint8_t>(ch + 0xE7CULL, 0)) continue;
        float hp = rdv<float>(ch + 0xE60ULL, 0);
        if (hp <= 0.f) continue;
        int team = rdv<int32_t>(ch + 0x998ULL, 0);
        if (localTeam && team == localTeam) continue;
        uintptr_t root = rdv<uintptr_t>(ch + 0x208ULL);
        if (!valid_ptr(root)) continue;
        float pos[3];
        if (!phantom_safe_read(root + 0x1E4ULL, pos, 12)) continue;
        if (pos[0] == 0 && pos[1] == 0 && pos[2] == 0) continue;
        float head[3]  = { pos[0], pos[1], pos[2] };
        float chest[3] = { pos[0], pos[1], pos[2] };
        uintptr_t mesh = rdv<uintptr_t>(ch + 0x510ULL);
        if (valid_ptr(mesh)) {
            uintptr_t bones = rdv<uintptr_t>(mesh + 0xAD8ULL);
            if (valid_ptr(bones)) {
                float b[3];
                if (phantom_safe_read(bones + 8 * 0x0C, b, 12) && (b[0] || b[1] || b[2])) {
                    head[0] = b[0]; head[1] = b[1]; head[2] = b[2];
                }
                if (phantom_safe_read(bones + 5 * 0x0C, b, 12) && (b[0] || b[1] || b[2])) {
                    chest[0] = b[0]; chest[1] = b[1]; chest[2] = b[2];
                }
            }
        }
        float dx = pos[0] - camPos[0], dy = pos[1] - camPos[1], dz = pos[2] - camPos[2];
        float dist = sqrtf(dx * dx + dy * dy + dz * dz) / 100.f;
        if (dist > maxDist) continue;
        float hs[2], fs[2];
        if (!w2s(head, camPos, camRot, fov, sw, sh, hs)) continue;
        if (!w2s(pos,  camPos, camRot, fov, sw, sh, fs)) continue;
        PhantomPlayer& p = out[n];
        memset(&p, 0, sizeof(p));
        p.headX = hs[0]; p.headY = hs[1];
        p.footX = fs[0]; p.footY = fs[1];
        p.screenX = hs[0]; p.screenY = hs[1];
        p.worldX = head[0]; p.worldY = head[1]; p.worldZ = head[2];
        p.distance = dist;
        p.health = (int32_t) hp;
        p.teamId = team;
        read_fstring(ch + 0x960ULL, p.name, 63);
        p.isBot = detect_bot(p.name);
        float dY, dP;
        aim_delta(camRot, head, camPos, &dY, &dP);
        p.deltaX = dY; p.deltaY = dP;
        p.angle = sqrtf(dY * dY + dP * dP);
        p.visible = 1;
        aim_delta(camRot, chest, camPos, &dY, &dP);
        p.chestDX = dY; p.chestDY = dP;
        p.chestWX = chest[0]; p.chestWY = chest[1]; p.chestWZ = chest[2];
        n++;
    }
    return n;
}

extern "C" int ue_fill_loot(const float* camPos, const float* camRot, float fov,
                            int sw, int sh, float maxDist,
                            PhantomLoot* out, int maxOut) {
    const char* kWeapons[] = {
        DSTR("STExtraWeapon"),
        DSTR("STExtraWeaponBase"),
        DSTR("WeaponBase"),
        nullptr
    };
    const char* kCrates[] = {
        DSTR("STExtraPickUpWrapperActor"),
        DSTR("PickUpListWrapperActor"),
        DSTR("PickUpWrapperActor"),
        nullptr
    };
    // Lv4 ONLY — exact match, no plain "Egg" (which would match EggShell etc.)
    const char* kEggsLv4[] = {
        DSTR("Lv4Egg"),
        DSTR("Level4Egg"),
        DSTR("Lv4ArmorEgg"),
        DSTR("ArmorEggLv4"),
        DSTR("Level4ArmorEgg"),
        DSTR("EggLv4"),
        DSTR("Lv4EggActor"),
        nullptr
    };
    struct Entry { uintptr_t obj; const char* label; int type; };
    std::vector<Entry> entries;
    std::vector<uintptr_t> objs;

    collect_class_any(g_cls_egg, kEggsLv4, objs, true);   // exact match — Lv4 only
    for (auto& o : objs) entries.push_back({o, "LV4 EGG", 1});

    objs.clear();
    collect_class_any(g_cls_weapon, kWeapons, objs, false);  // prefix — allow subclasses
    for (auto& o : objs) entries.push_back({o, "weapon", 0});

    objs.clear();
    collect_class_any(g_cls_crate, kCrates, objs, false);
    for (auto& o : objs) entries.push_back({o, "crate", 0});

    int n = 0;
    for (auto& e : entries) {
        if (n >= maxOut) break;
        uintptr_t o = e.obj;
        uintptr_t root = rdv<uintptr_t>(o + 0x208ULL);
        if (!valid_ptr(root)) continue;
        float pos[3];
        if (!phantom_safe_read(root + 0x1E4ULL, pos, 12)) continue;
        if (pos[0] == 0 && pos[1] == 0 && pos[2] == 0) continue;
        float dx = pos[0] - camPos[0], dy = pos[1] - camPos[1], dz = pos[2] - camPos[2];
        float dist = sqrtf(dx * dx + dy * dy + dz * dz) / 100.f;
        if (dist > maxDist) continue;
        float s[2];
        if (!w2s(pos, camPos, camRot, fov, sw, sh, s)) continue;
        PhantomLoot& l = out[n];
        memset(&l, 0, sizeof(l));
        l.screenX = s[0]; l.screenY = s[1];
        l.distance = dist;
        l.type = e.type;
        strcpy(l.label, e.label);
        n++;
    }
    return n;
}

extern "C" int ue_fill_vehicles(const float* camPos, const float* camRot, float fov,
                                int sw, int sh, float maxDist,
                                PhantomVehicle* out, int maxOut) {
    const char* kVehs[] = {
        DSTR("STExtraVehicleBase"),
        DSTR("STExtraWheeledVehicle"),
        DSTR("VehicleBase"),
        DSTR("Vehicle"),
        nullptr
    };
    std::vector<uintptr_t> objs;
    collect_class_any(g_cls_veh, kVehs, objs, false);
    int n = 0;
    for (uintptr_t o : objs) {
        if (n >= maxOut) break;
        uintptr_t root = rdv<uintptr_t>(o + 0x208ULL);
        if (!valid_ptr(root)) continue;
        float pos[3];
        if (!phantom_safe_read(root + 0x1E4ULL, pos, 12)) continue;
        if (pos[0] == 0 && pos[1] == 0 && pos[2] == 0) continue;
        float dx = pos[0] - camPos[0], dy = pos[1] - camPos[1], dz = pos[2] - camPos[2];
        float dist = sqrtf(dx * dx + dy * dy + dz * dz) / 100.f;
        if (dist > maxDist) continue;
        float s[2];
        if (!w2s(pos, camPos, camRot, fov, sw, sh, s)) continue;
        PhantomVehicle& v = out[n];
        memset(&v, 0, sizeof(v));
        v.screenX = s[0]; v.screenY = s[1];
        v.distance = dist;
        strcpy(v.label, "vehicle");
        n++;
    }
    return n;
}
