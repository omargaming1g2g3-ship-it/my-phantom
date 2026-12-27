// language: C++, file: app/src/main/cpp/agent.cpp
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <jni.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <dlfcn.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/select.h>
#include <sys/time.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <dirent.h>          // FIX: DIR, opendir, readdir, struct dirent
#include <time.h>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <cmath>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <atomic>
#include <android/log.h>
#include "phantom_shm.h"
#include "safe_mem.h"
#include "syscall_raw.h"
#include "str_enc.h"

#ifndef PHANTOM_DEBUG
#define PHANTOM_DEBUG 0
#endif

#define PHANTOM_ESP_ONLY 0

#if PHANTOM_DEBUG
#define TAG "hwui_ext"
#define PLOG(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#else
#define PLOG(...) ((void)0)
#endif

extern "C" {
    uintptr_t ue_base();
    void ue_set_base(uintptr_t);
    void ue_set_globals(uint64_t, uint64_t, uint64_t);
    bool ue_validate_globals();
    uintptr_t ue_find_pc();
    uintptr_t ue_find_pc_cached();
    uintptr_t ue_cam_cached();
    uintptr_t ue_camera_of(uintptr_t);
    int ue_local_team(uintptr_t);
    int ue_fill_players(const float*, const float*, float, int, int, int, float, PhantomPlayer*, int);
    int ue_fill_loot(const float*, const float*, float, int, int, float, PhantomLoot*, int);
    int ue_fill_vehicles(const float*, const float*, float, int, int, float, PhantomVehicle*, int);
    bool phantom_dump_offsets(uint64_t*, uint64_t*, uint64_t*);
    void stealth_hooks_install();
    void gl_overlay_install();
}

static PhantomShm g_shm_storage;
static PhantomShm* const g_shm = &g_shm_storage;

extern "C" PhantomShm* phantom_get_shm() { return g_shm; }

// ---- ESP feature flags ----
#define F_PLAYERS (1 << 0)
#define F_BOX     (1 << 1)
#define F_NAME    (1 << 2)
#define F_HEALTH  (1 << 3)
#define F_LINES   (1 << 4)
#define F_LOOT    (1 << 5)
#define F_EGG     (1 << 6)
#define F_VEH     (1 << 7)
#define F_RADAR   (1 << 8)
#define F_HIDDEN  (1 << 9)

static volatile int g_esp_flags     = F_PLAYERS | F_BOX | F_NAME | F_HEALTH;
static volatile int g_radar_range_m = 250;

extern "C" int phantom_esp_flags()     { return g_esp_flags; }
extern "C" int phantom_radar_range_m() { return g_radar_range_m; }

static volatile int   g_running      = 1;
static volatile int   g_aim_enabled  = 0;
static volatile int   g_aim_target   = 0;
static volatile float g_aim_fov      = 45.f;
static volatile int   g_aim_sign     = 1;
static volatile float g_loot_dist    = 150.f;
static volatile float g_veh_dist     = 200.f;
static volatile float g_aim_max_dist = 60.f;
static volatile int   g_fov_enabled  = 0;
static volatile float g_fov_target   = 90.f;
static volatile float g_fov_original = 0.f;
static volatile float g_fov_applied  = 0.f;
static uint64_t       g_aim_last_ms  = 0;
static uint64_t       g_aim_track_ms = 0;
static pthread_mutex_t g_state_mutex = PTHREAD_MUTEX_INITIALIZER;
static int  g_state_client = -1;
static char g_sock_ctl[32];
static char g_sock_state[32];
static volatile int g_armed = 0;
static uint64_t g_arm_start_ms = 0;
static int g_arm_target_sec = 0;
static volatile int g_panic = 0;
static uint64_t g_panic_until_ms = 0;
static int g_tracer_count = 0;

static int arm_target_sec() {
    if (g_arm_target_sec == 0) {
        g_arm_target_sec = 5 + (rand() % 26);
        PLOG("arm target = %ds", g_arm_target_sec);
    }
    return g_arm_target_sec;
}

static uint64_t monotonic_ms() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000ULL + (uint64_t) ts.tv_nsec / 1000000ULL;
}

static void check_arm() {
    if (g_armed) return;
    uint64_t now = monotonic_ms();
    if (g_arm_start_ms == 0) { g_arm_start_ms = now; return; }
    if (now - g_arm_start_ms >= (uint64_t) arm_target_sec() * 1000ULL) {
        g_armed = 1;
        PLOG("agent armed");
    }
}

static float rd_f(uintptr_t a, float d = 0) {
    float v = 0;
    return phantom_safe_read(a, &v, 4) ? v : d;
}

static int raw_open_ro(const char* path) {
    return (int) raw_syscall4(RS_OPENAT, -100, (long) path, 0, 0);
}
static long raw_read_fd(int fd, void* buf, size_t sz) {
    return raw_syscall3(RS_READ, fd, (long) buf, (long) sz);
}
static void raw_close_fd(int fd) { raw_syscall1(RS_CLOSE, fd); }

/* ---- enhanced tracer / env checks ---- */

static bool detect_tracer() {
    static constexpr phantom_str::Enc<18> kStatus("/proc/self/status");
    char path[18]; kStatus.decode(path);
    int fd = raw_open_ro(path);
    if (fd < 0) return false;
    char buf[1024];
    long n = raw_read_fd(fd, buf, sizeof(buf) - 1);
    raw_close_fd(fd);
    if (n <= 0) return false;
    buf[n] = 0;
    static constexpr phantom_str::Enc<11> kTracerPid("TracerPid:");
    char tracerKey[11]; kTracerPid.decode(tracerKey);
    const char* tp = strstr(buf, tracerKey);
    if (!tp) return false;
    tp += 10;
    while (*tp == ' ' || *tp == '\t') tp++;
    return atoi(tp) != 0;
}

static bool detect_ptrace_traceme() {
    // FIX: use raw syscall to bypass our own ptrace GOT hook
    long r = raw_syscall4(RS_PTRACE, 0 /*PTRACE_TRACEME*/, 0, 0, 0);
    if (r == -1 && errno == EPERM) return true;
    raw_syscall4(RS_PTRACE, 17 /*PTRACE_DETACH*/, 0, 0, 0);
    return false;
}

static bool detect_frida_threads() {
    // FIX: Enc<15> not Enc<14> — strlen("/proc/self/task") + 1 = 15
    static constexpr phantom_str::Enc<15> kTaskDir("/proc/self/task");
    char dir[15]; kTaskDir.decode(dir);
    DIR* d = opendir(dir);
    if (!d) return false;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char path[128];
        snprintf(path, sizeof(path), "/proc/self/task/%s/comm", e->d_name);
        int fd = raw_open_ro(path);
        if (fd < 0) continue;
        char name[64] = {0};
        long n = raw_read_fd(fd, name, sizeof(name) - 1);
        raw_close_fd(fd);
        if (n <= 0) continue;
        name[n] = 0;
        if (strstr(name, "gmain") || strstr(name, "gum-js-loop") ||
            strstr(name, "pool-frida") || strstr(name, "frida")) {
            closedir(d);
            return true;
        }
    }
    closedir(d);
    return false;
}

static bool detect_magisk_maps() {
    static constexpr phantom_str::Enc<16> kMaps("/proc/self/maps");
    char path[16]; kMaps.decode(path);
    int fd = raw_open_ro(path);
    if (fd < 0) return false;
    char buf[4096];
    long n;
    bool found = false;
    while ((n = raw_read_fd(fd, buf, sizeof(buf) - 1)) > 0) {
        buf[n] = 0;
        if (strstr(buf, "magisk") || strstr(buf, "zygisk") ||
            strstr(buf, "riru") || strstr(buf, "LSPosed") ||
            strstr(buf, "substrate") || strstr(buf, "kpm")) {
            found = true;
            break;
        }
    }
    raw_close_fd(fd);
    return found;
}

static void check_environment() {
    uint64_t now = monotonic_ms();
    if (g_panic) {
        if (now < g_panic_until_ms) return;
        g_panic = 0;
        g_tracer_count = 0;
        PLOG("panic cleared");
    }
    bool bad = false;
    if (detect_tracer())      bad = true;
    if (detect_ptrace_traceme()) bad = true;
    if (detect_frida_threads()) bad = true;
    if (detect_magisk_maps()) bad = true;

    if (bad) {
        g_tracer_count++;
        if (g_tracer_count >= 3) {
            g_panic = 1;
            g_panic_until_ms = now + 60000;
            PLOG("PANIC: environment");
        }
    } else {
        g_tracer_count = 0;
    }
}

/* ---- socket names ---- */

static void build_sock_names() {
    char buf[64] = {0};
    static constexpr phantom_str::Enc<32> kBootId("/proc/sys/kernel/random/boot_id");
    char path[32]; kBootId.decode(path);
    int fd = raw_open_ro(path);
    if (fd >= 0) {
        raw_read_fd(fd, buf, sizeof(buf) - 1);
        raw_close_fd(fd);
    }
    unsigned h = 0;
    for (char* p = buf; *p && *p != '-' && *p != '\n'; p++)
        h = h * 31 + (unsigned char) *p;
    snprintf(g_sock_ctl,   sizeof(g_sock_ctl),   "s%08x_c", h);
    snprintf(g_sock_state, sizeof(g_sock_state), "s%08x_s", h);
}

/* ---- offsets JSON (unchanged) ---- */
static bool json_hex(const char* json, const char* key, uint64_t* out) {
    const char* p = strstr(json, key);
    if (!p) return false;
    p = strchr(p, ':'); if (!p) return false;
    p = strchr(p, '"'); if (!p) return false;
    p++;
    if (strncmp(p, "0x", 2) != 0) return false;
    *out = strtoull(p, nullptr, 16);
    return *out != 0;
}
static void xor_buf(uint8_t* buf, size_t n, uint8_t key) {
    for (size_t i = 0; i < n; i++) buf[i] ^= key;
}
static bool read_offsets_file(uint64_t* uw, uint64_t* gn, uint64_t* go) {
    static constexpr phantom_str::Enc<49> kPath("/data/data/com.phantom.loader/files/offsets.json");
    char path[49]; kPath.decode(path);
    int fd = raw_open_ro(path);
    if (fd < 0) return false;
    char buf[512];
    long n = raw_read_fd(fd, buf, sizeof(buf) - 1);
    raw_close_fd(fd);
    if (n <= 0) return false;
    buf[n] = 0;
    xor_buf((uint8_t*) buf, (size_t) n, 0xA7);
    static constexpr phantom_str::Enc<9>  kUW("\"UWorld\"");
    static constexpr phantom_str::Enc<9>  kGN("\"GNames\"");
    static constexpr phantom_str::Enc<11> kGO("\"GUObject\"");
    char uwKey[9], gnKey[9], goKey[11];
    kUW.decode(uwKey); kGN.decode(gnKey); kGO.decode(goKey);
    bool ok_uw = json_hex(buf, uwKey, uw);
    bool ok_gn = json_hex(buf, gnKey, gn);
    bool ok_go = json_hex(buf, goKey, go);
    return ok_uw || ok_gn || ok_go;
}
static void write_offsets_file(uint64_t uw, uint64_t gn, uint64_t go) {
    char buf[512];
    int n = snprintf(buf, sizeof(buf),
        "{\"UWorld\":\"0x%llx\",\"GNames\":\"0x%llx\",\"GUObject\":\"0x%llx\"}",
        (unsigned long long) uw, (unsigned long long) gn, (unsigned long long) go);
    if (n <= 0) return;
    xor_buf((uint8_t*) buf, (size_t) n, 0xA7);
    static constexpr phantom_str::Enc<49> kPath("/data/data/com.phantom.loader/files/offsets.json");
    char path[49]; kPath.decode(path);
    int fd = (int) raw_syscall4(RS_OPENAT, -100, (long) path, 577, 0600);
    if (fd < 0) return;
    raw_syscall3(RS_WRITE, fd, (long) buf, n);
    raw_close_fd(fd);
}

static const struct { uint64_t uw, gn, go; } kKnown[] = {
    { 0x10D1B788ULL, 0x89750B0ULL,  0xEB04D00ULL  },
    { 0x10D1B788ULL, 0x75992D4ULL,  0x10259580ULL },
};
static void detect_offsets() {
    for (const auto& s : kKnown) {
        ue_set_globals(s.uw, s.gn, s.go);
        if (ue_validate_globals()) {
            PLOG("detected uw=0x%llx gn=0x%llx go=0x%llx",
                 (unsigned long long) s.uw, (unsigned long long) s.gn, (unsigned long long) s.go);
            return;
        }
    }
}
static void load_offsets() {
    uint64_t uw = 0, gn = 0, go = 0;
    if (read_offsets_file(&uw, &gn, &go)) {
        ue_set_globals(uw, gn, go);
        if (ue_validate_globals()) return;
    }
    if (!ue_base()) return;
    detect_offsets();
    if (ue_validate_globals()) return;
    static int s_dumped = 0;
    if (s_dumped) return;
    s_dumped = 1;
    uw = 0; gn = 0; go = 0;
    if (phantom_dump_offsets(&uw, &gn, &go)) {
        ue_set_globals(uw, gn, go);
        write_offsets_file(uw, gn, go);
        PLOG("auto-dumped uw=0x%llx gn=0x%llx go=0x%llx",
             (unsigned long long) uw, (unsigned long long) gn, (unsigned long long) go);
    }
}

/* ---- aim_tick (unchanged) ---- */
#if !PHANTOM_ESP_ONLY
static void aim_tick() {
    if (g_aim_target < 0) return;
    uint64_t now_ms = monotonic_ms();
    int best = -1;
    float bestAng = g_aim_fov;
    float bestDX = 0, bestDY = 0;
    for (int i = 0; i < g_shm->playerCount && i < MAX_PLAYERS; i++) {
        auto& p = g_shm->players[i];
        if (g_shm->aimPlayersOnly && p.isBot) continue;
        if (p.distance > g_aim_max_dist) continue;
        float dX, dY;
        if (g_aim_target == 0) {
            dX = p.deltaX; dY = p.deltaY;
        } else if (g_aim_target == 1) {
            dX = p.chestDX; dY = p.chestDY;
        } else {
            float headAng  = sqrtf(p.deltaX  * p.deltaX  + p.deltaY  * p.deltaY);
            float chestAng = sqrtf(p.chestDX * p.chestDX + p.chestDY * p.chestDY);
            if (headAng < chestAng) { dX = p.deltaX;  dY = p.deltaY;  }
            else                    { dX = p.chestDX; dY = p.chestDY; }
        }
        float ang = sqrtf(dX * dX + dY * dY);
        if (ang < bestAng) { bestAng = ang; best = i; bestDX = dX; bestDY = dY; }
    }
    if (best < 0) { g_aim_last_ms = 0; g_aim_track_ms = 0; return; }
    if (g_aim_last_ms == 0 || now_ms - g_aim_last_ms > 80) {
        g_aim_track_ms = now_ms;
    }
    g_aim_last_ms = now_ms;
    if (now_ms - g_aim_track_ms > 400) return;
    float deltaMag = sqrtf(bestDX * bestDX + bestDY * bestDY);
    float k;
    if      (deltaMag > 25.f) k = 0.18f;
    else if (deltaMag > 8.f)  k = 0.12f;
    else                      k = 0.06f;
    k += (float) (rand() % 100) * 0.0006f;
    uintptr_t cam = (uintptr_t) g_shm->cam;
    float curPitch = rd_f(cam + 0x460ULL);
    float curYaw   = rd_f(cam + 0x464ULL);
    float ny = curYaw   + bestDX * (float) g_aim_sign * k;
    float np = curPitch + bestDY * (float) g_aim_sign * k;
    float sy = ny - curYaw, sp = np - curPitch;
    if (fabsf(sy) > 3.f) ny = curYaw   + (sy > 0 ?  3.f : -3.f);
    if (fabsf(sp) > 3.f) np = curPitch + (sp > 0 ?  3.f : -3.f);
    phantom_safe_write(cam + 0x460ULL, &np, 4);
    phantom_safe_write(cam + 0x464ULL, &ny, 4);
}

static void fov_apply(uintptr_t cam) {
    if (!cam) return;
    const uint64_t kFovHoldMs = 0;
    if (g_fov_original <= 0.f) {
        float orig = rd_f(cam + 0x444ULL, 0.f);
        if (orig > 20.f && orig < 140.f) g_fov_original = orig;
    }
    static uint64_t fov_on_ms = 0;
    if (g_fov_enabled) {
        float tgt = g_fov_target;
        if (tgt < 80.f || tgt > 110.f) tgt = 110.f;
        float cur = rd_f(cam + 0x444ULL, 0.f);
        if (cur != tgt) {
            phantom_safe_write(cam + 0x444ULL, &tgt, 4);
        }
        if (tgt != g_fov_applied) {
            g_fov_applied = tgt;
            fov_on_ms = monotonic_ms();
        }
        if (kFovHoldMs > 0 && fov_on_ms && monotonic_ms() - fov_on_ms > kFovHoldMs) {
            if (g_fov_original > 0.f) {
                float orig = g_fov_original;
                phantom_safe_write(cam + 0x444ULL, &orig, 4);
                g_fov_applied = 0.f;
                g_fov_enabled = 0;
            }
        }
    } else {
        if (g_fov_applied != 0.f && g_fov_original > 0.f) {
            float orig = g_fov_original;
            phantom_safe_write(cam + 0x444ULL, &orig, 4);
            g_fov_applied = 0.f;
        }
    }
}
#endif

/* ---- thread renamer (unchanged) ---- */
static void* thread_renamer(void*) {
    static const char* names[] = {
        "GameThread", "RHIThread", "RenderThread", "AsyncLoading",
        "TaskGraphThr", "GPU_Thread", "AudioThread", "Binder:2_1",
        "FinalizerDea", "Signal Catch", "perfetto_hpr"
    };
    const int n = (int) (sizeof(names) / sizeof(names[0]));
    while (g_running) {
        usleep((15 + (rand() % 45)) * 1000000);
        int idx = rand() % n;
        pthread_setname_np(pthread_self(), names[idx]);
    }
    return nullptr;
}

static void* hook_check_thread(void*) {
    while (g_running) {
        usleep((20 + (rand() % 30)) * 1000000);
        void* p = dlsym(RTLD_DEFAULT, "openat");
        if (p) {
            uint32_t insn = *(uint32_t*) p;
            if ((insn & 0x7C000000u) != 0x14000000u) {
                PLOG("hook openat missing");
            }
        }
    }
    return nullptr;
}

static void* socket_loop(void*);
static uintptr_t find_ue4() {
    static constexpr phantom_str::Enc<10> kName("libUE4.so");
    char name[10]; kName.decode(name);
    return phantom_find_module(name);
}

/* ---- main loop (unchanged except check_environment) ---- */
static void* main_loop(void*) {
    pthread_setname_np(pthread_self(), "GPU_Thread");
    usleep(2000000);
    uint64_t last_fill_ms = 0;
    bool socks_started = false;
    bool offsets_ready = false;
    uint64_t last_env_check_ms = 0;

    while (g_running) {
        check_arm();
        uint64_t now = monotonic_ms();
        if (now - last_env_check_ms > 5000) {
            last_env_check_ms = now;
            check_environment();
        }

        if (g_panic) {
            g_shm->playerCount = 0;
            g_shm->lootCount = 0;
            g_shm->vehicleCount = 0;
            uint64_t remaining = g_panic_until_ms > now ? (g_panic_until_ms - now) / 1000ULL : 0;
            snprintf(g_shm->stage, sizeof(g_shm->stage), "panic:%llus", (unsigned long long) remaining);
            __sync_synchronize();
            pthread_mutex_lock(&g_state_mutex);
            int fd = g_state_client;
            if (fd >= 0) {
                ssize_t n = send(fd, g_shm, sizeof(PhantomShm), MSG_NOSIGNAL | MSG_DONTWAIT);
                if (n < 0 || n != (ssize_t) sizeof(PhantomShm)) {
                    close(fd);
                    g_state_client = -1;
                }
            }
            pthread_mutex_unlock(&g_state_mutex);
            usleep(500000);
            continue;
        }

        uintptr_t base = ue_base();
        if (!base) {
            base = find_ue4();
            if (!base) { usleep(200000); continue; }
            ue_set_base(base);
        }
        if (!socks_started) {
            socks_started = true;
            pthread_t ts;
            pthread_create(&ts, nullptr, socket_loop, nullptr);
        }

        __sync_fetch_and_add(&g_shm->seq, 1);
        __sync_synchronize();
        g_shm->attached = 1;
        g_shm->agentPid = getpid();
        g_shm->moduleBase = base;

        if (!g_armed) {
            uint64_t el = g_arm_start_ms ? (monotonic_ms() - g_arm_start_ms) / 1000ULL : 0;
            snprintf(g_shm->stage, sizeof(g_shm->stage), "arming:%llus", (unsigned long long) el);
            __sync_synchronize();
            __sync_fetch_and_add(&g_shm->seq, 1);
            pthread_mutex_lock(&g_state_mutex);
            int fd = g_state_client;
            if (fd >= 0) {
                ssize_t n = send(fd, g_shm, sizeof(PhantomShm), MSG_NOSIGNAL | MSG_DONTWAIT);
                if (n < 0 || n != (ssize_t) sizeof(PhantomShm)) {
                    close(fd);
                    g_state_client = -1;
                }
            }
            pthread_mutex_unlock(&g_state_mutex);
            usleep(500000);
            continue;
        }

        if (!offsets_ready) { load_offsets(); offsets_ready = true; }

        uintptr_t pc  = ue_find_pc_cached();
        uintptr_t cam = ue_cam_cached();
        g_shm->pc = pc;

        if (pc && cam) {
            g_shm->cam = cam;
            phantom_safe_read(cam + 0x454ULL, g_shm->camPos, 12);
            phantom_safe_read(cam + 0x460ULL, g_shm->camRot, 12);
            g_shm->fov       = rd_f(cam + 0x444ULL, 90.f);
            g_shm->localTeam = ue_local_team(pc);
#if !PHANTOM_ESP_ONLY
            fov_apply(cam);
#endif
        } else {
            g_shm->cam = 0;
        }

        uint64_t now_ms = monotonic_ms();
        if (cam && (now_ms - last_fill_ms >= 50)) {
            last_fill_ms = now_ms;
            int sw = g_shm->screenW > 0 ? g_shm->screenW : 1920;
            int sh = g_shm->screenH > 0 ? g_shm->screenH : 1080;
            float maxD = g_shm->maxDist > 10.f ? g_shm->maxDist : 150.f;
            g_shm->playerCount  = ue_fill_players(g_shm->camPos, g_shm->camRot, g_shm->fov,
                                                  sw, sh, g_shm->localTeam, maxD,
                                                  g_shm->players, MAX_PLAYERS);
            g_shm->lootCount    = ue_fill_loot(g_shm->camPos, g_shm->camRot, g_shm->fov,
                                               sw, sh, g_loot_dist, g_shm->loot, MAX_LOOT);
            g_shm->vehicleCount = ue_fill_vehicles(g_shm->camPos, g_shm->camRot, g_shm->fov,
                                                   sw, sh, g_veh_dist, g_shm->vehicles, MAX_VEH);
        }
        if (!cam) {
            g_shm->playerCount = g_shm->lootCount = g_shm->vehicleCount = 0;
        }
        snprintf(g_shm->stage, sizeof(g_shm->stage), "%s",
                 pc ? (cam ? "ok" : "no-cam") : "no-pc");
        __sync_synchronize();
        __sync_fetch_and_add(&g_shm->seq, 1);

        pthread_mutex_lock(&g_state_mutex);
        int fd = g_state_client;
        if (fd >= 0) {
            ssize_t n = send(fd, g_shm, sizeof(PhantomShm), MSG_NOSIGNAL | MSG_DONTWAIT);
            if (n < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK) { close(fd); g_state_client = -1; }
            } else if (n != (ssize_t) sizeof(PhantomShm)) {
                close(fd);
                g_state_client = -1;
            }
        }
        pthread_mutex_unlock(&g_state_mutex);

#if !PHANTOM_ESP_ONLY
        if (g_aim_enabled && cam && g_shm->playerCount > 0) aim_tick();
#endif
        usleep(16000 + (rand() & 0x1FFF));
    }
    return nullptr;
}

/* ---- apply_command (unchanged) ---- */
static void apply_command(int32_t cmd, float val) {
#if PHANTOM_ESP_ONLY
    switch (cmd) {
        case 1: case 2: case 3: case 5: case 7: case 10: case 14: case 15: case 16:
            return;
        default:
            break;
    }
#endif
    switch (cmd) {
        case 1:  g_aim_enabled = (val > 0.5f) ? 1 : 0; break;
        case 2:  g_aim_enabled = 0; break;
        case 3:  g_aim_fov = (val > 1.f && val < 360.f) ? val : 45.f; break;
        case 4:  if (val > 10.f && val < 250.f) g_shm->maxDist = val; break;
        case 5:  g_aim_sign = -g_aim_sign; break;
        case 6: {
            uint64_t uw = 0, gn = 0, go = 0;
            if (phantom_dump_offsets(&uw, &gn, &go)) {
                ue_set_globals(uw, gn, go);
                write_offsets_file(uw, gn, go);
                snprintf(g_shm->stage, sizeof(g_shm->stage), "dumped");
            } else {
                snprintf(g_shm->stage, sizeof(g_shm->stage), "dump-failed");
            }
            break;
        }
        case 7: {
            if (val < 80.f || val > 110.f) break;
            g_fov_target = val;
            break;
        }
        case 8:  if (val > 100.f && val < 10000.f) g_shm->screenW = (int) val; break;
        case 9:  if (val > 100.f && val < 10000.f) g_shm->screenH = (int) val; break;
        case 10: {
            int t = (int) val;
            if (t < -1) t = -1;
            if (t > 2) t = 2;
            g_aim_target = t;
            break;
        }
        case 11: g_shm->aimPlayersOnly = (val > 0.5f) ? 1 : 0; break;
        case 12: if (val > 10.f && val < 250.f) g_loot_dist = val; break;
        case 13: if (val > 10.f && val < 250.f) g_veh_dist = val; break;
        case 15: if (val > 10.f && val < 400.f) g_aim_max_dist = val; break;
        case 16: g_fov_enabled = (val > 0.5f) ? 1 : 0; break;

        case 20: if (val > 0.5f) g_esp_flags |=  F_PLAYERS; else g_esp_flags &= ~F_PLAYERS; break;
        case 21: if (val > 0.5f) g_esp_flags |=  F_BOX;     else g_esp_flags &= ~F_BOX;     break;
        case 22: if (val > 0.5f) g_esp_flags |=  F_NAME;    else g_esp_flags &= ~F_NAME;    break;
        case 23: if (val > 0.5f) g_esp_flags |=  F_HEALTH;  else g_esp_flags &= ~F_HEALTH;  break;
        case 24: if (val > 0.5f) g_esp_flags |=  F_LINES;   else g_esp_flags &= ~F_LINES;   break;
        case 25: if (val > 0.5f) g_esp_flags |=  F_LOOT;    else g_esp_flags &= ~F_LOOT;    break;
        case 26: if (val > 0.5f) g_esp_flags |=  F_EGG;     else g_esp_flags &= ~F_EGG;     break;
        case 27: if (val > 0.5f) g_esp_flags |=  F_VEH;     else g_esp_flags &= ~F_VEH;     break;
        case 28: if (val > 0.5f) g_esp_flags |=  F_RADAR;   else g_esp_flags &= ~F_RADAR;   break;
        case 29: if (val >= 50.f && val <= 800.f) g_radar_range_m = (int) val; break;
        case 30: if (val > 0.5f) g_esp_flags |=  F_HIDDEN;  else g_esp_flags &= ~F_HIDDEN;  break;

        default: break;
    }
}

/* ---- socket_loop (unchanged) ---- */
static int bind_unix(const char* name) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_un a{};
    a.sun_family = AF_UNIX;
    a.sun_path[0] = '\0';
    strcpy(a.sun_path + 1, name);
    socklen_t len = offsetof(struct sockaddr_un, sun_path) + 1 + strlen(name);
    if (bind(fd, (struct sockaddr*) &a, len) < 0) { close(fd); return -1; }
    listen(fd, 4);
    return fd;
}

static void* ctl_worker(void* arg) {
    int c = (int) (intptr_t) arg;
    while (g_running) {
        int32_t cmd = 0; float val = 0;
        if (read(c, &cmd, 4) != 4) break;
        if (read(c, &val, 4) != 4) break;
        apply_command(cmd, val);
    }
    close(c);
    return nullptr;
}

static void* socket_loop(void*) {
    pthread_setname_np(pthread_self(), "RHIThread");
    usleep((1000 + (rand() % 4000)) * 1000);
    int ctl = bind_unix(g_sock_ctl);
    int st  = bind_unix(g_sock_state);
    if (ctl < 0 || st < 0) {
        PLOG("bind failed ctl=%d st=%d", ctl, st);
        close(ctl); close(st);
        return nullptr;
    }
    int maxfd = ctl > st ? ctl : st;
    while (g_running) {
        fd_set rf;
        FD_ZERO(&rf);
        FD_SET(ctl, &rf);
        FD_SET(st, &rf);
        struct timeval tv{ 0, 200000 };
        if (select(maxfd + 1, &rf, nullptr, nullptr, &tv) <= 0) continue;
        if (FD_ISSET(ctl, &rf)) {
            int c = accept(ctl, nullptr, nullptr);
            if (c >= 0) {
                pthread_t t;
                if (pthread_create(&t, nullptr, ctl_worker, (void*) (intptr_t) c) == 0)
                    pthread_detach(t);
                else
                    close(c);
            }
        }
        if (FD_ISSET(st, &rf)) {
            int c = accept(st, nullptr, nullptr);
            if (c >= 0) {
                pthread_mutex_lock(&g_state_mutex);
                if (g_state_client >= 0) close(g_state_client);
                g_state_client = c;
                pthread_mutex_unlock(&g_state_mutex);
            }
        }
    }
    close(ctl);
    close(st);
    return nullptr;
}

/* ---- constructor (unchanged except includes ptrace check) ---- */
__attribute__((constructor))
static void agent_ctor() {
    {
        struct timespec _ts;
        clock_gettime(CLOCK_MONOTONIC, &_ts);
        unsigned _seed = (unsigned)(_ts.tv_nsec ^ (_ts.tv_sec * 2654435761u))
                         ^ (unsigned) getpid() ^ (unsigned)(uintptr_t) &_ts;
        srand(_seed);
    }
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    build_sock_names();
    memset(g_shm, 0, sizeof(PhantomShm));
    g_shm->magic    = PHANTOM_SHM_MAGIC;
    g_shm->agentPid = getpid();
    g_shm->screenW  = 1920;
    g_shm->screenH  = 1080;
    g_shm->maxDist  = 150.f;
    phantom_install_guard();
    stealth_hooks_install();
    gl_overlay_install();
    pthread_t t1;
    pthread_create(&t1, nullptr, main_loop, nullptr);
    pthread_t t2;
    pthread_create(&t2, nullptr, thread_renamer, nullptr);
    pthread_t t3;
    pthread_create(&t3, nullptr, hook_check_thread, nullptr);
    pthread_setname_np(t3, "Signal Catch");
}

extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM*, void*) {
    return JNI_VERSION_1_6;
}
