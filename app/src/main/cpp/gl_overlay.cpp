// language: C++, file: app/src/main/cpp/gl_overlay.cpp
// GLES2 overlay drawn inside the game EGL frame (no WindowManager window).
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <dlfcn.h>
#include <link.h>
#include <elf.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <ctime>
#include "phantom_shm.h"

extern "C" PhantomShm* phantom_get_shm();
extern "C" int phantom_esp_flags();
extern "C" int phantom_radar_range_m();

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

static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static volatile int g_ready = 0;   // 0=init 1=ok -1=failed
static EGLBoolean (*orig_swap)(EGLDisplay, EGLSurface) = nullptr;
static EGLBoolean (*orig_swap_damage)(EGLDisplay, EGLSurface, EGLint*, EGLint) = nullptr;
static GLuint g_prog = 0, g_vbo = 0;
static GLint g_aPos = -1, g_aCol = -1;
static int g_sw = 1920, g_sh = 1080;
static uint64_t g_last_draw_ms = 0;

struct V { float x, y, r, g, b, a; };
static const int MAXV = 32768;
static V g_buf[MAXV];
static int g_n = 0;

static uint64_t mono_ms() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000ULL + (uint64_t) ts.tv_nsec / 1000000ULL;
}

static inline void vtx(float px, float py, float r, float g, float b, float a) {
    if (g_n >= MAXV) return;
    float nx = (px / g_sw) * 2.f - 1.f;
    float ny = 1.f - (py / g_sh) * 2.f;
    g_buf[g_n++] = { nx, ny, r, g, b, a };
}
static inline void line(float x1, float y1, float x2, float y2,
                        float r, float g, float b, float a) {
    vtx(x1, y1, r, g, b, a); vtx(x2, y2, r, g, b, a);
}
static inline void rect(float x1, float y1, float x2, float y2,
                        float r, float g, float b, float a) {
    line(x1, y1, x2, y1, r, g, b, a);
    line(x2, y1, x2, y2, r, g, b, a);
    line(x2, y2, x1, y2, r, g, b, a);
    line(x1, y2, x1, y1, r, g, b, a);
}
static inline void circle(float cx, float cy, float rad,
                          float r, float g, float b, float a) {
    const int N = 20;
    for (int i = 0; i < N; i++) {
        float a1 = (float)i * 6.2831853f / N;
        float a2 = (float)(i + 1) * 6.2831853f / N;
        line(cx + cosf(a1) * rad, cy + sinf(a1) * rad,
             cx + cosf(a2) * rad, cy + sinf(a2) * rad, r, g, b, a);
    }
}

/* 3x5 bitmap font: 0-9 A-Z - _ space : */
static const char kGChars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-_ :";
static const unsigned char kGlyph[39][5] = {
    {7,5,5,5,7}, {2,6,2,2,7}, {7,1,7,4,7}, {7,1,7,1,7}, {5,5,7,1,1},
    {7,4,7,1,7}, {7,4,7,5,7}, {7,1,1,1,1}, {7,5,7,5,7}, {7,5,7,1,7},
    {7,5,7,5,5}, {6,5,6,5,6}, {7,4,4,4,7}, {6,5,5,5,6}, {7,4,7,4,7},
    {7,4,7,4,4}, {7,4,5,5,7}, {5,5,7,5,5}, {7,2,2,2,7}, {1,1,1,5,7},
    {5,5,6,5,5}, {4,4,4,4,7}, {5,7,7,5,5}, {6,5,5,5,5}, {7,5,5,5,7},
    {7,5,7,4,4}, {7,5,5,7,1}, {7,5,6,5,5}, {7,4,7,1,7}, {7,2,2,2,2},
    {5,5,5,5,7}, {5,5,5,5,2}, {5,5,7,7,5}, {5,5,2,5,5}, {5,5,2,2,2},
    {7,1,2,4,7}, {0,0,7,0,0}, {0,0,0,0,7}, {0,0,0,0,0}, {0,0,0,0,0}
};
static int gidx(char c) {
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    for (int i = 0; kGChars[i]; i++) if (kGChars[i] == c) return i;
    return 38;   // space
}
static void draw_text(const char* s, float x, float y, float sc,
                      float r, float g, float b, float a) {
    if (!s) return;
    float cx = x;
    int guard = 0;
    for (const char* p = s; *p && guard < 24; p++, guard++) {
        const unsigned char* rows = kGlyph[gidx(*p)];
        for (int rr = 0; rr < 5; rr++)
            for (int cc = 0; cc < 3; cc++)
                if (rows[rr] & (1 << (2 - cc))) {
                    float px = cx + cc * sc;
                    float py = y + rr * sc;
                    rect(px, py, px + sc * 0.9f, py + sc * 0.9f, r, g, b, a);
                }
        cx += 4.f * sc;
    }
}

static const char* kVS =
    "attribute vec2 aPos; attribute vec4 aCol; varying vec4 vCol;"
    "void main(){ gl_Position=vec4(aPos,0.0,1.0); vCol=aCol; }";
static const char* kFS =
    "precision mediump float; varying vec4 vCol;"
    "void main(){ gl_FragColor=vCol; }";

static GLuint mk_shader(GLenum t, const char* src) {
    GLuint s = glCreateShader(t);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { glDeleteShader(s); return 0; }
    return s;
}
static bool init_gl() {
    int r = g_ready;
    if (r == 1) return true;
    if (r == -1) return false;

    GLuint vs = mk_shader(GL_VERTEX_SHADER, kVS);
    GLuint fs = mk_shader(GL_FRAGMENT_SHADER, kFS);
    if (!vs || !fs) { g_ready = -1; return false; }

    g_prog = glCreateProgram();
    glAttachShader(g_prog, vs);
    glAttachShader(g_prog, fs);
    glLinkProgram(g_prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint linked = 0;
    glGetProgramiv(g_prog, GL_LINK_STATUS, &linked);
    if (!linked) {
        glDeleteProgram(g_prog);
        g_prog = 0;
        g_ready = -1;
        return false;
    }
    g_aPos = glGetAttribLocation(g_prog, "aPos");
    g_aCol = glGetAttribLocation(g_prog, "aCol");
    if (g_aPos < 0 || g_aCol < 0) {
        glDeleteProgram(g_prog);
        g_prog = 0;
        g_ready = -1;
        return false;
    }
    glGenBuffers(1, &g_vbo);
    g_ready = 1;
    return true;
}

static void draw_overlay(EGLDisplay dpy, EGLSurface surf) {
    PhantomShm* s = phantom_get_shm();
    if (!s || !s->attached || !s->cam) return;

    int flags = phantom_esp_flags();
    if (flags & F_HIDDEN) return;

    EGLint w = 0, h = 0;
    eglQuerySurface(dpy, surf, EGL_WIDTH, &w);
    eglQuerySurface(dpy, surf, EGL_HEIGHT, &h);
    if (w <= 0 || h <= 0) return;
    g_sw = w; g_sh = h;
    g_n = 0;

    // --- players ---
    if (flags & F_PLAYERS) {
        int nameBudget = 12;   // limit heavy text on busy screens
        for (int i = 0; i < s->playerCount && i < MAX_PLAYERS; i++) {
            const PhantomPlayer& p = s->players[i];
            if (p.health <= 0) continue;
            float bh = p.footY - p.headY;
            if (bh < 3.f) continue;
            float hw = bh * 0.22f;
            float x1 = p.headX - hw;
            float x2 = p.headX + hw;

            if (flags & F_BOX)
                rect(x1, p.headY, x2, p.footY, 1.f, 0.2f, 0.2f, 0.9f);

            if (flags & F_HEALTH) {
                float hp = p.health / 100.f;
                if (hp < 0.f) hp = 0.f;
                if (hp > 1.f) hp = 1.f;
                float bhh = bh * hp;
                line(x1 - 6.f, p.footY, x1 - 6.f, p.footY - bhh,
                     0.2f, 1.f, 0.2f, 0.9f);
            }

            if (flags & F_LINES)
                line(w * 0.5f, h * 0.5f, p.headX, p.headY,
                     1.f, 1.f, 0.2f, 0.5f);

            if ((flags & F_NAME) && nameBudget > 0 && p.distance <= 150.f &&
                g_n < MAXV - 2000) {
                char nb[48];
                snprintf(nb, sizeof(nb), "%.14s %dm",
                         p.name, (int) p.distance);
                draw_text(nb, x1, p.headY - 13.f, 2.f,
                          1.f, 1.f, 1.f, 0.95f);
                nameBudget--;
            }
        }
    }

    // --- loot + lv4 egg ---
    if ((flags & F_LOOT) || (flags & F_EGG)) {
        for (int i = 0; i < s->lootCount && i < MAX_LOOT; i++) {
            const PhantomLoot& l = s->loot[i];
            if (l.type == 1) {
                if (!(flags & F_EGG)) continue;
                circle(l.screenX, l.screenY, 16.f, 1.f, 0.85f, 0.f, 0.95f);
                circle(l.screenX, l.screenY, 7.f,  1.f, 0.85f, 0.f, 0.95f);
            } else {
                if (!(flags & F_LOOT)) continue;
                circle(l.screenX, l.screenY, 8.f, 0.f, 0.9f, 1.f, 0.9f);
            }
        }
    }

    // --- vehicles ---
    if (flags & F_VEH) {
        for (int i = 0; i < s->vehicleCount && i < MAX_VEH; i++) {
            const PhantomVehicle& v = s->vehicles[i];
            rect(v.screenX - 20.f, v.screenY - 20.f,
                 v.screenX + 20.f, v.screenY + 20.f,
                 1.f, 0.65f, 0.f, 0.9f);
        }
    }

    // --- radar (top-right) ---
    if (flags & F_RADAR) {
        int rm = phantom_radar_range_m();
        if (rm < 50) rm = 50;
        if (rm > 800) rm = 800;
        float rangeCm = (float) rm * 100.f;
        float rc = 120.f;
        float rcx = w - rc - 20.f, rcy = rc + 20.f;
        circle(rcx, rcy, rc, 0.f, 0.9f, 1.f, 0.8f);

        float yaw = s->camRot[1] * 0.017453292f;   // FIX: camRot[1] = yaw
        float ca = cosf(yaw), sa = sinf(yaw);
        for (int i = 0; i < s->playerCount && i < MAX_PLAYERS; i++) {
            const PhantomPlayer& p = s->players[i];
            float dx = p.worldX - s->camPos[0];   // FIX: camPos[0] = x
            float dy = p.worldY - s->camPos[1];   // FIX: camPos[1] = y
            float rx = dx * ca + dy * sa;
            float ry = -dx * sa + dy * ca;
            float px = rcx + (rx / rangeCm) * rc;
            float py = rcy - (ry / rangeCm) * rc;
            float dpx = px - rcx, dpy = py - rcy;
            if (dpx * dpx + dpy * dpy <= rc * rc)
                rect(px - 3.f, py - 3.f, px + 3.f, py + 3.f,
                     1.f, 0.2f, 0.2f, 1.f);
        }
    }

    if (g_n == 0) return;

    // --- save GL state ---
    GLint p_prog, p_vbo, p_vp[4];
    glGetIntegerv(GL_CURRENT_PROGRAM, &p_prog);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &p_vbo);
    glGetIntegerv(GL_VIEWPORT, p_vp);
    GLboolean b_blend   = glIsEnabled(GL_BLEND);
    GLboolean b_depth   = glIsEnabled(GL_DEPTH_TEST);
    GLboolean b_scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLboolean b_cull    = glIsEnabled(GL_CULL_FACE);

    glViewport(0, 0, w, h);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(g_prog);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, g_n * (GLsizeiptr) sizeof(V),
                 g_buf, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray((GLuint) g_aPos);
    glEnableVertexAttribArray((GLuint) g_aCol);
    glVertexAttribPointer((GLuint) g_aPos, 2, GL_FLOAT, GL_FALSE,
                          sizeof(V), (void*) 0);
    glVertexAttribPointer((GLuint) g_aCol, 4, GL_FLOAT, GL_FALSE,
                          sizeof(V), (void*)(2 * sizeof(float)));
    glDrawArrays(GL_LINES, 0, g_n);
    glDisableVertexAttribArray((GLuint) g_aPos);
    glDisableVertexAttribArray((GLuint) g_aCol);

    glBindBuffer(GL_ARRAY_BUFFER, (GLuint) p_vbo);
    glUseProgram((GLuint) p_prog);
    glViewport(p_vp[0], p_vp[1], p_vp[2], p_vp[3]);
    if (b_blend)   glEnable(GL_BLEND);   else glDisable(GL_BLEND);
    if (b_depth)   glEnable(GL_DEPTH_TEST);   else glDisable(GL_DEPTH_TEST);
    if (b_scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (b_cull)    glEnable(GL_CULL_FACE);    else glDisable(GL_CULL_FACE);
}

static void draw_once(EGLDisplay d, EGLSurface s) {
    uint64_t now = mono_ms();
    if (now - g_last_draw_ms < 5) return;   // dedup if both swap hooks fire
    g_last_draw_ms = now;
    pthread_mutex_lock(&g_m);
    if (init_gl()) draw_overlay(d, s);
    pthread_mutex_unlock(&g_m);
}

static EGLBoolean hook_swap(EGLDisplay dpy, EGLSurface surf) {
    draw_once(dpy, surf);
    return orig_swap ? orig_swap(dpy, surf) : EGL_TRUE;
}
static EGLBoolean hook_swap_damage(EGLDisplay dpy, EGLSurface surf,
                                   EGLint* rects, EGLint n) {
    draw_once(dpy, surf);
    return orig_swap_damage ? orig_swap_damage(dpy, surf, rects, n) : EGL_TRUE;
}

/* ---------- GOT patch ---------- */
static void** find_got_slot_at(uintptr_t base, const char* symbol) {
    if (!base) return nullptr;
    const Elf64_Ehdr* eh = (const Elf64_Ehdr*) base;
    if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0) return nullptr;
    if (eh->e_ident[EI_CLASS] != ELFCLASS64 || !eh->e_phoff || !eh->e_phnum)
        return nullptr;
    const Elf64_Phdr* ph = (const Elf64_Phdr*)(base + eh->e_phoff);
    const Elf64_Dyn* dyn = nullptr;
    for (int i = 0; i < eh->e_phnum; i++)
        if (ph[i].p_type == PT_DYNAMIC) {
            dyn = (const Elf64_Dyn*)(base + ph[i].p_vaddr);
            break;
        }
    if (!dyn) return nullptr;
    const Elf64_Sym*  symtab = nullptr;
    const char*       strtab = nullptr;
    const Elf64_Rela* rela   = nullptr;
    size_t rela_count = 0;
    for (const Elf64_Dyn* d = dyn; d->d_tag != DT_NULL; d++) {
        switch (d->d_tag) {
            case DT_SYMTAB:   symtab = (const Elf64_Sym*)(base + d->d_un.d_ptr); break;
            case DT_STRTAB:   strtab = (const char*)(base + d->d_un.d_ptr);      break;
            case DT_JMPREL:   rela   = (const Elf64_Rela*)(base + d->d_un.d_ptr); break;
            case DT_PLTRELSZ: rela_count = d->d_un.d_val / sizeof(Elf64_Rela);   break;
            default: break;
        }
    }
    if (!symtab || !strtab || !rela || !rela_count) return nullptr;
    for (size_t i = 0; i < rela_count; i++) {
        uint32_t si = ELF64_R_SYM(rela[i].r_info);
        if (!si) continue;
        const char* nm = strtab + symtab[si].st_name;
        if (nm && strcmp(nm, symbol) == 0)
            return (void**)(base + rela[i].r_offset);
    }
    return nullptr;
}

static int page_prot(uintptr_t a) {
    int fd = (int) syscall(__NR_openat, -100, "/proc/self/maps", O_RDONLY, 0);
    if (fd < 0) return PROT_READ;
    char buf[4096];
    char ln[512];
    size_t ll = 0;
    ssize_t n;
    int prot = PROT_READ;
    bool found = false;
    while (!found && (n = read(fd, buf, sizeof(buf))) > 0) {
        for (ssize_t i = 0; i < n && !found; i++) {
            char c = buf[i];
            if (c == '\n') {
                ln[ll < sizeof(ln) - 1 ? ll : sizeof(ln) - 1] = 0;
                unsigned long lo = 0, hi = 0;
                char pm[8] = {0};
                if (sscanf(ln, "%lx-%lx %7s", &lo, &hi, pm) == 3 &&
                    a >= lo && a < hi) {
                    prot = 0;
                    if (pm[0] == 'r') prot |= PROT_READ;
                    if (pm[1] == 'w') prot |= PROT_WRITE;
                    if (pm[2] == 'x') prot |= PROT_EXEC;
                    found = true;
                }
                ll = 0;
            } else {
                if (ll < sizeof(ln) - 1) ln[ll++] = c;
            }
        }
    }
    close(fd);
    return found ? prot : PROT_READ;
}

static void patch_one(uintptr_t base, const char* sym, void* hook) {
    void** slot = find_got_slot_at(base, sym);
    if (!slot || *slot == hook) return;
    long ps = sysconf(_SC_PAGESIZE);
    if (ps < 4096) ps = 4096;
    uintptr_t pg = (uintptr_t) slot & ~(uintptr_t)(ps - 1);
    int pr = page_prot(pg);
    if (mprotect((void*) pg, (size_t) ps, PROT_READ | PROT_WRITE) == 0) {
        *slot = hook;
        __builtin___clear_cache((char*) slot, (char*) slot + sizeof(void*));
        mprotect((void*) pg, (size_t) ps, pr);
    }
}

static void patch_mod(uintptr_t base) {
    if (base < 0x10000000ULL) return;
    patch_one(base, "eglSwapBuffers", (void*) hook_swap);
    if (orig_swap_damage)
        patch_one(base, "eglSwapBuffersWithDamageKHR", (void*) hook_swap_damage);
}

static int cb(struct dl_phdr_info* info, size_t, void*) {
    if (info && info->dlpi_addr) patch_mod((uintptr_t) info->dlpi_addr);
    return 0;
}

static void* rescan_thread(void*) {
    pthread_setname_np(pthread_self(), "hwuiTask4");
    for (int i = 0; i < 45; i++) {
        usleep(2000 * 1000);
        dl_iterate_phdr(cb, nullptr);
    }
    for (;;) {
        usleep(15000 * 1000);
        dl_iterate_phdr(cb, nullptr);
    }
    return nullptr;
}

extern "C" void gl_overlay_install() {
    static volatile int started = 0;
    if (__sync_lock_test_and_set(&started, 1)) return;

    orig_swap = (EGLBoolean(*)(EGLDisplay, EGLSurface))
        dlsym(RTLD_DEFAULT, "eglSwapBuffers");
    if (!orig_swap) return;
    orig_swap_damage = (EGLBoolean(*)(EGLDisplay, EGLSurface, EGLint*, EGLint))
        dlsym(RTLD_DEFAULT, "eglSwapBuffersWithDamageKHR");

    dl_iterate_phdr(cb, nullptr);

    pthread_t t;
    if (pthread_create(&t, nullptr, rescan_thread, nullptr) == 0)
        pthread_detach(t);
}
