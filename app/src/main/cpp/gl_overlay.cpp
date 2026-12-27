// language: C++, file: app/src/main/cpp/gl_overlay.cpp
// GLES2 overlay drawn inside the game frame (no WindowManager window).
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
#include <sys/mman.h>
#include <cstdint>
#include <cstring>
#include <cmath>
#include "phantom_shm.h"

extern "C" PhantomShm* phantom_get_shm();

static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static volatile int g_ready = 0;
static EGLBoolean (*orig_swap)(EGLDisplay, EGLSurface) = nullptr;
static GLuint g_prog = 0, g_vbo = 0;
static GLint g_aPos = -1, g_aCol = -1;
static int g_sw = 1920, g_sh = 1080;

struct V { float x, y, r, g, b, a; };
static V g_buf[8192];
static int g_n = 0;

static inline void vtx(float px, float py, float r, float g, float b, float a) {
    if (g_n >= (int)(sizeof(g_buf) / sizeof(g_buf[0]))) return;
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

static const char* VS =
    "attribute vec2 aPos; attribute vec4 aCol; varying vec4 vCol;"
    "void main(){ gl_Position=vec4(aPos,0.0,1.0); vCol=aCol; }";
static const char* FS =
    "precision mediump float; varying vec4 vCol;"
    "void main(){ gl_FragColor=vCol; }";

static GLuint mk_shader(GLenum t, const char* src) {
    GLuint s = glCreateShader(t);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    return s;
}
static bool init_gl() {
    if (g_ready) return true;
    GLuint vs = mk_shader(GL_VERTEX_SHADER, VS);
    GLuint fs = mk_shader(GL_FRAGMENT_SHADER, FS);
    g_prog = glCreateProgram();
    glAttachShader(g_prog, vs);
    glAttachShader(g_prog, fs);
    glLinkProgram(g_prog);
    glDeleteShader(vs); glDeleteShader(fs);
    g_aPos = glGetAttribLocation(g_prog, "aPos");
    g_aCol = glGetAttribLocation(g_prog, "aCol");
    if (g_aPos < 0 || g_aCol < 0) return false;
    glGenBuffers(1, &g_vbo);
    g_ready = 1;
    return true;
}

static void draw_overlay(EGLDisplay dpy, EGLSurface surf) {
    PhantomShm* s = phantom_get_shm();
    if (!s || !s->attached || !s->cam || s->playerCount <= 0) return;
    EGLint w = 0, h = 0;
    eglQuerySurface(dpy, surf, EGL_WIDTH, &w);
    eglQuerySurface(dpy, surf, EGL_HEIGHT, &h);
    if (w <= 0 || h <= 0) return;
    g_sw = w; g_sh = h;
    g_n = 0;

    // players: box + health bar + snag line
    for (int i = 0; i < s->playerCount && i < MAX_PLAYERS; i++) {
        const PhantomPlayer& p = s->players[i];
        if (p.health <= 0) continue;
        float x1 = p.headX - (p.footY - p.headY) * 0.22f;
        float x2 = p.headX + (p.footY - p.headY) * 0.22f;
        if (x2 - x1 < 4.f) continue;
        rect(x1, p.headY, x2, p.footY, 1.f, 0.2f, 0.2f, 0.9f);
        float hp = p.health / 100.f;
        if (hp < 0.f) hp = 0.f;
        if (hp > 1.f) hp = 1.f;
        float bh = (p.footY - p.headY) * hp;
        line(x1 - 6.f, p.footY, x1 - 6.f, p.footY - bh, 0.2f, 1.f, 0.2f, 0.9f);
        line(w * 0.5f, h * 0.5f, p.headX, p.headY, 1.f, 1.f, 0.2f, 0.5f);
    }
    // radar top-right
    float rc = 120.f;
    float rcx = w - rc - 20.f, rcy = rc + 20.f;
    circle(rcx, rcy, rc, 0.f, 0.9f, 1.f, 0.8f);
    float yaw = s->cameraRot.y * 0.017453292f;
    float ca = cosf(yaw), sa = sinf(yaw);
    for (int i = 0; i < s->playerCount && i < MAX_PLAYERS; i++) {
        const PhantomPlayer& p = s->players[i];
        float dx = p.worldX - s->cameraPos.x;
        float dy = p.worldY - s->cameraPos.y;
        float rx = dx * ca + dy * sa;
        float ry = -dx * sa + dy * ca;
        float px = rcx + (rx / 15000.f) * rc;
        float py = rcy - (ry / 15000.f) * rc;
        if ((px - rcx) * (px - rcx) + (py - rcy) * (py - rcy) <= rc * rc)
            rect(px - 3.f, py - 3.f, px + 3.f, py + 3.f, 1.f, 0.2f, 0.2f, 1.f);
    }
    if (g_n == 0) return;

    // save state
    GLint p_prog, p_vbo, p_vp[4];
    glGetIntegerv(GL_CURRENT_PROGRAM, &p_prog);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &p_vbo);
    glGetIntegerv(GL_VIEWPORT, p_vp);
    GLboolean b_blend = glIsEnabled(GL_BLEND);
    GLboolean b_depth = glIsEnabled(GL_DEPTH_TEST);
    GLboolean b_scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLboolean b_cull = glIsEnabled(GL_CULL_FACE);

    glViewport(0, 0, w, h);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(g_prog);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, g_n * sizeof(V), g_buf, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(g_aPos);
    glEnableVertexAttribArray(g_aCol);
    glVertexAttribPointer(g_aPos, 2, GL_FLOAT, GL_FALSE, sizeof(V), (void*)0);
    glVertexAttribPointer(g_aCol, 4, GL_FLOAT, GL_FALSE, sizeof(V), (void*)(2 * sizeof(float)));
    glDrawArrays(GL_LINES, 0, g_n);
    glDisableVertexAttribArray(g_aPos);
    glDisableVertexAttribArray(g_aCol);

    // restore
    glBindBuffer(GL_ARRAY_BUFFER, p_vbo);
    glUseProgram(p_prog);
    glViewport(p_vp[0], p_vp[1], p_vp[2], p_vp[3]);
    if (b_blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (b_depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (b_scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (b_cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
}

static EGLBoolean hook_swap(EGLDisplay dpy, EGLSurface surf) {
    pthread_mutex_lock(&g_m);
    if (init_gl()) draw_overlay(dpy, surf);
    pthread_mutex_unlock(&g_m);
    return orig_swap ? orig_swap(dpy, surf) : EGL_TRUE;
}

// ---- GOT patch ----
static void** find_got_slot_at(uintptr_t base, const char* symbol) {
    if (!base) return nullptr;
    const Elf64_Ehdr* eh = (const Elf64_Ehdr*) base;
    if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0) return nullptr;
    if (eh->e_ident[EI_CLASS] != ELFCLASS64 || !eh->e_phoff || !eh->e_phnum) return nullptr;
    const Elf64_Phdr* ph = (const Elf64_Phdr*)(base + eh->e_phoff);
    const Elf64_Dyn* dyn = nullptr;
    for (int i = 0; i < eh->e_phnum; i++)
        if (ph[i].p_type == PT_DYNAMIC) { dyn = (const Elf64_Dyn*)(base + ph[i].p_vaddr); break; }
    if (!dyn) return nullptr;
    const Elf64_Sym* symtab = nullptr; const char* strtab = nullptr;
    const Elf64_Rela* rela = nullptr; size_t rela_count = 0;
    for (const Elf64_Dyn* d = dyn; d->d_tag != DT_NULL; d++) {
        switch (d->d_tag) {
            case DT_SYMTAB: symtab = (const Elf64_Sym*)(base + d->d_un.d_ptr); break;
            case DT_STRTAB: strtab = (const char*)(base + d->d_un.d_ptr); break;
            case DT_JMPREL: rela = (const Elf64_Rela*)(base + d->d_un.d_ptr); break;
            case DT_PLTRELSZ: rela_count = d->d_un.d_val / sizeof(Elf64_Rela); break;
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
    char b[4096], ln[512]; size_t ll = 0; ssize_t n; int prot = PROT_READ; bool f = false;
    while (!f && (n = read(fd, b, sizeof(b))) > 0) {
        for (ssize_t i = 0; i < n && !f; i++) {
            ln[ll < sizeof(ln) - 1 ? ll++ : ll] = b[i];
            if (b[i] == '\n') {
                ln[ll] = 0; unsigned long lo, hi; char pm[8] = {0};
                if (sscanf(ln, "%lx-%lx %7s", &lo, &hi, pm) == 3 && a >= lo && a < hi) {
                    prot = 0;
                    if (pm[0] == 'r') prot |= PROT_READ;
                    if (pm[1] == 'w') prot |= PROT_WRITE;
                    if (pm[2] == 'x') prot |= PROT_EXEC;
                    f = true;
                }
                ll = 0;
            }
        }
    }
    close(fd);
    return f ? prot : PROT_READ;
}
static void patch_mod(uintptr_t base) {
    if (base < 0x10000000ULL) return;
    void** slot = find_got_slot_at(base, "eglSwapBuffers");
    if (!slot || *slot == (void*) hook_swap) return;
    uintptr_t pg = (uintptr_t) slot & ~0xFFFULL;
    int pr = page_prot(pg);
    if (mprotect((void*) pg, 0x1000, PROT_READ | PROT_WRITE) == 0) {
        *slot = (void*) hook_swap;
        mprotect((void*) pg, 0x1000, pr);
    }
}
static int cb(struct dl_phdr_info* info, size_t, void*) {
    if (info && info->dlpi_addr) patch_mod((uintptr_t) info->dlpi_addr);
    return 0;
}
static void* rescan_thread(void*) {
    pthread_setname_np(pthread_self(), "hwuiTask4");
    for (int i = 0; i < 45; i++) { usleep(2000 * 1000); dl_iterate_phdr(cb, nullptr); }
    for (;;) { usleep(15000 * 1000); dl_iterate_phdr(cb, nullptr); }
    return nullptr;
}
extern "C" void gl_overlay_install() {
    static volatile int started = 0;
    if (__sync_lock_test_and_set(&started, 1)) return;
    orig_swap = (EGLBoolean(*)(EGLDisplay, EGLSurface)) dlsym(RTLD_DEFAULT, "eglSwapBuffers");
    dl_iterate_phdr(cb, nullptr);
    pthread_t t;
    if (pthread_create(&t, nullptr, rescan_thread, nullptr) == 0) pthread_detach(t);
}
