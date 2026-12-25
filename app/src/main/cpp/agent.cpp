// language: C++, file: app/src/main/cpp/agent.cpp, target: Android arm64-v8a
#define _GNU_SOURCE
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

#define TAG "hwui_ext"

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
}

static PhantomShm g_shm_storage;
static PhantomShm* const g_shm = &g_shm_storage;

static volatile int   g_running      = 1;
static volatile int   g_aim_enabled  = 0;
static volatile int   g_aim_target   = 0;
static volatile float g_aim_fov      = 15.f;      // FIX: was 120 — half the screen
static volatile int   g_aim_sign     = 1;
static volatile float g_loot_dist    = 200.f;
static volatile float g_veh_dist     = 300.f;
static volatile float g_aim_max_dist = 60.f;
static volatile int   g_fov_enabled  = 0;
static volatile float g_cam_fov_set  = 90.f;

static pthread_mutex_t g_state_mutex = PTHREAD_MUTEX_INITIALIZER;
static int g_state_client = -1;
static char g_sock_ctl[32];
static char g_sock_state[32];

// Neutral thread-name pool — matches real Android patterns, nothing specific
static const char* const kThreadNames[] = {
    "Binder:1_1", "Binder:2_1", "Binder:3_1", "Binder:1_2",
    "pool-1-thread-1", "pool-1-thread-2", "pool-1-thread-3",
    "pool-2-thread-1", "pool-2-thread-2",
    "AsyncTask #1", "AsyncTask #2", "AsyncTask #3",
};
static const int kThreadNamesN = (int) (sizeof(kThreadNames) / sizeof(kThreadNames[0]));
static void pick_thread_name() {
    int i = (int)((uintptr_t)&i ^ (uintptr_t)time(nullptr)) % kThreadNamesN;
    pthread_setname_np(pthread_self(), kThreadNames[i]);
}

static uint64_t monotonic_ms() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000ULL + (uint64_t) ts.tv_nsec / 1000000ULL;
}

static float rd_f(uintptr_t a, float d = 0) {
    float v = 0;
    return phantom_safe_read(a, &v, 4) ? v : d;
}

static void build_sock_names() {
    char buf[40] = {0};
    FILE* f = fopen("/proc/sys/kernel/random/boot_id", "r");
    if (f) { fgets(buf, sizeof(buf), f); fclose(f); }
    unsigned h = 0;
    for (char* p = buf; *p && *p != '-' && *p != '\n'; p++)
        h = h * 31 + (unsigned char) *p;
    snprintf(g_sock_ctl,   sizeof(g_sock_ctl),   "s%08x_c", h);
    snprintf(g_sock_state, sizeof(g_sock_state), "s%08x_s", h);
}

static const struct { uint64_t uw, gn, go; } kKnown[] = {
    { 0x10D1B788ULL, 0x89750B0ULL,  0xEB04D00ULL  },
    { 0x10D1B788ULL, 0x75992D4ULL,  0x10259580ULL },
};

static volatile int g_off_injected = 0;
static char g_stage_override[64] = {0};
static std::atomic<uint64_t> g_stage_until_ms{0};

static void set_stage_override(const char* fmt, ...) {
    char buf[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    memcpy(g_stage_override, buf, sizeof(g_stage_override));
    g_stage_until_ms.store(monotonic_ms() + 3000, std::memory_order_release);
}

static void detect_offsets() {
    for (const auto& s : kKnown) {
        ue_set_globals(s.uw, s.gn, s.go);
        if (ue_validate_globals()) {
            __android_log_print(ANDROID_LOG_INFO, TAG,
                "known-offsets uw=0x%llx gn=0x%llx go=0x%llx",
                (unsigned long long) s.uw, (unsigned long long) s.gn, (unsigned long long) s.go);
            return;
        }
    }
    __android_log_print(ANDROID_LOG_WARN, TAG, "no known offset set validated");
}

static void load_offsets() {
    if (!ue_base()) return;
    if (ue_validate_globals()) return;
    detect_offsets();
    if (ue_validate_globals()) return;
    static int s_dumped = 0;
    if (s_dumped) return;
    s_dumped = 1;
    uint64_t uw = 0, gn = 0, go = 0;
    if (phantom_dump_offsets(&uw, &gn, &go)) {
        ue_set_globals(uw, gn, go);
        if (ue_validate_globals()) {
            set_stage_override("dumped:%llx:%llx:%llx",
                               (unsigned long long) uw,
                               (unsigned long long) gn,
                               (unsigned long long) go);
            __android_log_print(ANDROID_LOG_INFO, TAG,
                "auto-dumped uw=0x%llx gn=0x%llx go=0x%llx",
                (unsigned long long) uw, (unsigned long long) gn, (unsigned long long) go);
        }
    }
}

static uint64_t g_aim_acquire_ms = 0;
static uint64_t g_aim_pause_until = 0;
static int      g_aim_target_idx = -1;
static float    g_aim_smooth_dx = 0;
static float    g_aim_smooth_dy = 0;

static void aim_tick() {
    if (g_aim_target < 0) return;
    uint64_t now = monotonic_ms();
    if (now < g_aim_pause_until) return;

    int best = -1;
    float bestAng = g_aim_fov;
    float bestDX = 0, bestDY = 0;
    float bestDist = 0;
    const float sgn = (float) g_aim_sign;   // FIX: sign now actually used

    for (int i = 0; i < g_shm->playerCount && i < MAX_PLAYERS; i++) {
        auto& p = g_shm->players[i];
        if (g_shm->aimPlayersOnly && p.isBot) continue;
        if (p.distance > g_aim_max_dist) continue;
        if (!p.visible) continue;           // FIX: gate on visibility flag
        float dX, dY;
        if (g_aim_target == 0) {
            dX = p.deltaX; dY = p.deltaY;
        } else if (g_aim_target == 1) {
            dX = p.chestDX; dY = p.chestDY;
        } else {
            float hA = sqrtf(p.deltaX * p.deltaX + p.deltaY * p.deltaY);
            float cA = sqrtf(p.chestDX * p.chestDX + p.chestDY * p.chestDY);
            if (hA < cA) { dX = p.deltaX;  dY = p.deltaY;  }
            else         { dX = p.chestDX; dY = p.chestDY; }
        }
        float ang = sqrtf(dX * dX + dY * dY);
        if (ang < bestAng) {
            bestAng = ang; best = i;
            bestDX = dX; bestDY = dY;
            bestDist = p.distance;
        }
    }
    if (best < 0) {
        g_aim_target_idx = -1;
        g_aim_acquire_ms = 0;
        g_aim_smooth_dx = 0;
        g_aim_smooth_dy = 0;
        return;
    }
    if (best != g_aim_target_idx) {
        g_aim_target_idx = best;
        g_aim_acquire_ms = now;
        g_aim_smooth_dx = bestDX * 0.5f;
        g_aim_smooth_dy = bestDY * 0.5f;
        return;
    }
    uint64_t reaction = 100 + (rand() % 150);
    if (now - g_aim_acquire_ms < reaction) return;

    float dist_factor = 1.0f;
    if (bestDist > 100.f) dist_factor = 0.7f;
    if (bestDist > 200.f) dist_factor = 0.5f;
    if (bestDist > 300.f) dist_factor = 0.3f;
    float k = 0.15f * dist_factor;
    g_aim_smooth_dx = g_aim_smooth_dx * (1.f - k) + bestDX * k;
    g_aim_smooth_dy = g_aim_smooth_dy * (1.f - k) + bestDY * k;

    float tx = ((rand() % 200) - 100) * 0.0015f;
    float ty = ((rand() % 200) - 100) * 0.0015f;
    float step_x = g_aim_smooth_dx + tx;
    float step_y = g_aim_smooth_dy + ty;
    float max_step = 2.5f;
    if (fabsf(step_x) > max_step) step_x = (step_x > 0 ? max_step : -max_step);
    if (fabsf(step_y) > max_step) step_y = (step_y > 0 ? max_step : -max_step);

    uintptr_t cam = (uintptr_t) g_shm->cam;
    float curPitch = rd_f(cam + 0x460ULL);
    float curYaw   = rd_f(cam + 0x464ULL);
    float newPitch = curPitch + step_y * sgn;   // FIX: sign applied
    float newYaw   = curYaw   + step_x * sgn;
    bool ok1 = phantom_safe_write(cam + 0x460ULL, &newPitch, 4);
    bool ok2 = phantom_safe_write(cam + 0x464ULL, &newYaw, 4);
    if (!ok1 || !ok2) {
        g_aim_pause_until = now + 500;
        g_aim_acquire_ms = now;
        return;
    }
    if (now - g_aim_acquire_ms > 350) {
        g_aim_pause_until = now + 120 + (rand() % 200);
        g_aim_acquire_ms = now;
        g_aim_smooth_dx = 0;
        g_aim_smooth_dy = 0;
    }
}

// Removed: thread_renamer — it rotated to ART thread names every 30s, itself a signal.
// Removed: hook_check_thread — logs only, no defense.
// Threads now get one stable name from pick_thread_name() at creation.

static void* socket_loop(void*);

static void* main_loop(void*) {
    pick_thread_name();
    usleep(2000000);
    uint64_t last_fill_ms = 0;
    bool socks_started = false;
    while (g_running) {
        uintptr_t base = ue_base();
        if (!base) {
            base = phantom_find_module("libUE4.so");
            if (!base) { usleep(200000); continue; }
            ue_set_base(base);
            load_offsets();
        }
        if (!socks_started) {
            socks_started = true;
            pthread_t ts;
            pthread_create(&ts, nullptr, socket_loop, nullptr);
        }
        __sync_fetch_and_add(&g_shm->seq, 1);
        __sync_synchronize();
        g_shm->attached   = 1;
        g_shm->agentPid   = getpid();
        g_shm->moduleBase = base;
        uintptr_t pc  = ue_find_pc_cached();
        uintptr_t cam = ue_cam_cached();
        g_shm->pc = pc;
        if (pc && cam) {
            g_shm->cam = cam;
            phantom_safe_read(cam + 0x454ULL, g_shm->camPos, 12);
            phantom_safe_read(cam + 0x460ULL, g_shm->camRot, 12);
            if (g_fov_enabled && g_cam_fov_set > 1.f) {
                float fv = g_cam_fov_set;
                phantom_safe_write(cam + 0x444ULL, &fv, 4);
                g_shm->fov = fv;
            } else {
                g_shm->fov = rd_f(cam + 0x444ULL, 90.f);
            }
            g_shm->localTeam = ue_local_team(pc);
        } else {
            g_shm->cam = 0;
        }
        uint64_t now_ms = monotonic_ms();
        if (cam && (now_ms - last_fill_ms >= 50)) {
            last_fill_ms = now_ms;
            int sw = g_shm->screenW > 0 ? g_shm->screenW : 1920;
            int sh = g_shm->screenH > 0 ? g_shm->screenH : 1080;
            float maxD = g_shm->maxDist > 10.f ? g_shm->maxDist : 400.f;
            g_shm->playerCount  = ue_fill_players(g_shm->camPos, g_shm->camRot, g_shm->fov,
                                                  sw, sh, g_shm->localTeam, maxD,
                                                  g_shm->players, MAX_PLAYERS);
            g_shm->lootCount    = ue_fill_loot(g_shm->camPos, g_shm->camRot, g_shm->fov,
                                               sw, sh, g_loot_dist, g_shm->loot, MAX_LOOT);
            g_shm->vehicleCount = ue_fill_vehicles(g_shm->camPos, g_shm->camRot, g_shm->fov,
                                                   sw, sh, g_veh_dist, g_shm->vehicles, MAX_VEH);
        }
        if (!cam) {
            g_shm->playerCount  = 0;
            g_shm->lootCount    = 0;
            g_shm->vehicleCount = 0;
        }
        uint64_t until = g_stage_until_ms.load(std::memory_order_acquire);
        if (g_stage_override[0] && monotonic_ms() < until) {
            snprintf(g_shm->stage, sizeof(g_shm->stage), "%s", g_stage_override);
        } else {
            g_stage_override[0] = 0;
            snprintf(g_shm->stage, sizeof(g_shm->stage), "%s",
                     pc ? (cam ? "ok" : "no-cam") : "no-pc");
        }
        __sync_synchronize();
        __sync_fetch_and_add(&g_shm->seq, 1);
        pthread_mutex_lock(&g_state_mutex);
        int fd = g_state_client;
        if (fd >= 0) {
            ssize_t n = send(fd, g_shm, sizeof(PhantomShm), MSG_NOSIGNAL | MSG_DONTWAIT);
            if (n < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK) {
                    close(fd);
                    g_state_client = -1;
                }
            } else if (n != (ssize_t) sizeof(PhantomShm)) {
                close(fd);
                g_state_client = -1;
            }
        }
        pthread_mutex_unlock(&g_state_mutex);
        if (g_aim_enabled && cam && g_shm->playerCount > 0) aim_tick();
        usleep(16000 + (rand() & 0x1FFF));
    }
    return nullptr;
}

static void apply_command(int32_t cmd, float val) {
    switch (cmd) {
        case 1:  g_aim_enabled = (val > 0.5f) ? 1 : 0; break;
        case 2:  g_aim_enabled = 0; break;
        case 3:  if (val >= 1.f && val <= 90.f) g_aim_fov = val; else g_aim_fov = 15.f; break;
        case 4:  if (val > 10.f && val < 1000.f) g_shm->maxDist = val; break;
        case 5:  g_aim_sign = -g_aim_sign; break;
        case 6: {
            uint64_t uw = 0, gn = 0, go = 0;
            if (phantom_dump_offsets(&uw, &gn, &go)) {
                ue_set_globals(uw, gn, go);
                if (ue_validate_globals()) {
                    set_stage_override("dumped:%llx:%llx:%llx",
                                       (unsigned long long) uw,
                                       (unsigned long long) gn,
                                       (unsigned long long) go);
                } else {
                    set_stage_override("dump-invalid");
                }
            } else {
                set_stage_override("dump-failed");
            }
            break;
        }
        case 7:  if (val >= 80.f && val <= 110.f) g_cam_fov_set = val; break;  // FIX: clamp 80..110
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
        case 12: if (val > 10.f && val < 1000.f) g_loot_dist = val; break;
        case 13: if (val > 10.f && val < 1000.f) g_veh_dist = val; break;
        case 15: if (val > 10.f && val < 1000.f) g_aim_max_dist = val; break;  // FIX: actual aim distance
        case 16: g_fov_enabled = (val > 0.5f) ? 1 : 0; break;                   // FIX: FOV enable flag
        default: break;
    }
}

static bool read_full(int fd, void* buf, size_t n) {
    uint8_t* p = (uint8_t*) buf;
    size_t got = 0;
    while (got < n) {
        ssize_t r = read(fd, p + got, n - got);
        if (r <= 0) return false;
        got += (size_t) r;
    }
    return true;
}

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
    pick_thread_name();
    int c = (int) (intptr_t) arg;
    while (g_running) {
        int32_t cmd = 0;
        if (!read_full(c, &cmd, 4)) break;
        if (cmd == 14) {
            uint64_t v[3] = {0, 0, 0};
            if (!read_full(c, &v[0], 8)) break;
            if (!read_full(c, &v[1], 8)) break;
            if (!read_full(c, &v[2], 8)) break;
            if (v[0] == 0 || v[0] >= 0x20000000ULL) continue;
            if (v[1] == 0 || v[1] >= 0x20000000ULL) continue;
            if (v[2] == 0 || v[2] >= 0x20000000ULL) continue;
            if (!ue_validate_globals()) {
                ue_set_globals(v[0], v[1], v[2]);
                if (ue_validate_globals()) {
                    g_off_injected = 1;
                    __android_log_print(ANDROID_LOG_INFO, TAG, "offsets from UI accepted");
                }
            }
        } else {
            float val = 0;
            if (!read_full(c, &val, 4)) break;
            apply_command(cmd, val);
        }
    }
    close(c);
    return nullptr;
}

static void* socket_loop(void*) {
    pick_thread_name();
    int ctl = bind_unix(g_sock_ctl);
    int st  = bind_unix(g_sock_state);
    if (ctl < 0 || st < 0) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "bind failed ctl=%d st=%d", ctl, st);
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

__attribute__((constructor))
static void agent_ctor() {
    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    prctl(PR_SET_NAME, "hwuiTask", 0, 0, 0);
    build_sock_names();
    memset(g_shm, 0, sizeof(PhantomShm));
    g_shm->magic    = PHANTOM_SHM_MAGIC;
    g_shm->agentPid = getpid();
    g_shm->screenW  = 1920;
    g_shm->screenH  = 1080;
    g_shm->maxDist  = 400.f;
    phantom_install_guard();
    stealth_hooks_install();
    load_offsets();
    pthread_t t1;
    pthread_create(&t1, nullptr, main_loop, nullptr);
    pthread_detach(t1);
}

extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM*, void*) {
    return JNI_VERSION_1_6;
}
