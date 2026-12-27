// language: C++, file: app/src/main/cpp/guard.cpp
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <jni.h>
#include <android/log.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <dirent.h>
#include <dlfcn.h>
#include <cstdint>
#include <string>
#include <vector>
#include <algorithm>

// from memfd_loader.cpp
extern "C" void* phantom_dlopen_mem(const uint8_t* enc, size_t sz, const char* name);

/* ---- 1. TracerPid (ptrace attach) ---- */
static bool tracer_pid() {
    FILE* f = fopen("/proc/self/status", "r");
    if (!f) return false;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        if (!strncmp(line, "TracerPid:", 10)) {
            int pid = atoi(line + 10);
            fclose(f);
            return pid != 0;
        }
    }
    fclose(f);
    return false;
}

/* ---- 2. ptrace(PTRACE_TRACEME) — already traced? ---- */
static bool ptrace_traceme_check() {
    // If we are already traced, PTRACE_TRACEME returns -1 with EPERM.
    long r = ptrace(PTRACE_TRACEME, 0, nullptr, nullptr);
    if (r == -1 && errno == EPERM) return true;
    // Detach if we succeeded (some anti-debug may check if traceme works)
    ptrace(PTRACE_DETACH, 0, nullptr, nullptr);
    return false;
}

/* ---- 3. Frida paths ---- */
static bool frida_paths() {
    const char* p[] = {
        "/data/local/tmp/frida-server",
        "/data/local/tmp/re.frida.server",
        "/data/local/tmp/frida",
        "/sdcard/frida-server",
        "/system/bin/frida-server",
        "/system/xbin/frida-server",
        "/data/local/tmp/frida-gadget",
        "/data/local/tmp/libfrida-gadget.so",
        nullptr
    };
    for (int i = 0; p[i]; ++i) if (access(p[i], F_OK) == 0) return true;
    return false;
}

/* ---- 4. Frida maps ---- */
static bool frida_maps() {
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) return false;
    char line[512];
    const char* n[] = {
        "frida-agent", "frida-agent-32", "frida-agent-64",
        "gum-js-loop", "gmain", "gdbus", "linjector",
        "frida-gadget", "gadget.so", "libfrida", nullptr
    };
    while (fgets(line, sizeof(line), f)) {
        for (int i = 0; n[i]; ++i) if (strstr(line, n[i])) { fclose(f); return true; }
    }
    fclose(f);
    return false;
}

/* ---- 5. Frida threads (gmain, gum-js-loop, pool-frida) ---- */
static bool frida_threads() {
    DIR* d = opendir("/proc/self/task");
    if (!d) return false;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char path[128];
        snprintf(path, sizeof(path), "/proc/self/task/%s/comm", e->d_name);
        FILE* f = fopen(path, "r");
        if (!f) continue;
        char name[64] = {0};
        if (fgets(name, sizeof(name), f)) {
            name[strcspn(name, "\n")] = 0;
            if (strstr(name, "gmain") || strstr(name, "gum-js-loop") ||
                strstr(name, "pool-frida") || strstr(name, "frida")) {
                fclose(f); closedir(d); return true;
            }
        }
        fclose(f);
    }
    closedir(d);
    return false;
}

/* ---- 6. Xposed / LSPosed / Riru / Zygisk / Magisk maps ---- */
static bool xposed_maps() {
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) return false;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, "XposedBridge") || strstr(line, "xposed") ||
            strstr(line, "substrate") || strstr(line, "LSPosed") ||
            strstr(line, "riru") || strstr(line, "zygisk") ||
            strstr(line, "magisk") || strstr(line, "kpm")) {
            fclose(f); return true;
        }
    }
    fclose(f);
    return false;
}

/* ---- 7. Emulator ---- */
static bool emulator_check() {
    const char* files[] = {
        "/dev/qemu_pipe", "/dev/socket/qemud",
        "/system/lib/libc_malloc_debug_qemu.so",
        "/sys/qemu_trace", "/system/bin/qemu-props",
        "/dev/goldfish_pipe", nullptr
    };
    for (int i = 0; files[i]; ++i) if (access(files[i], F_OK) == 0) return true;
    return false;
}

/* ---- 8. Task tracer (per-thread TracerPid) ---- */
static bool task_tracer() {
    DIR* d = opendir("/proc/self/task");
    if (!d) return false;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char path[128];
        snprintf(path, sizeof(path), "/proc/self/task/%s/status", e->d_name);
        FILE* f = fopen(path, "r");
        if (!f) continue;
        char line[256];
        while (fgets(line, sizeof(line), f)) {
            if (!strncmp(line, "TracerPid:", 10)) {
                if (atoi(line + 10) != 0) {
                    fclose(f); closedir(d); return true;
                }
                break;
            }
        }
        fclose(f);
    }
    closedir(d);
    return false;
}

/* ---- 9. Inline hook detection (branch at entry of libc functions) ---- */
static bool is_branch(uint32_t insn) {
    // ARM64: B = 0x14000000, BL = 0x94000000
    uint32_t op = insn & 0xFC000000u;
    return op == 0x14000000u || op == 0x94000000u;
}

static bool hook_detected() {
    const char* syms[] = { "openat", "fopen", "open", "ptrace", "kill", nullptr };
    for (int i = 0; syms[i]; ++i) {
        void* p = dlsym(RTLD_DEFAULT, syms[i]);
        if (!p) continue;
        uint32_t insn = *(uint32_t*) p;
        if (is_branch(insn)) return true;
    }
    return false;
}

/* ---- JNI entry points ---- */

extern "C" JNIEXPORT void JNICALL Java_com_phantom_loader_NativeGuard_init(JNIEnv*, jclass) {}

extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_isSafe(JNIEnv*, jclass) {
    if (tracer_pid())          return JNI_FALSE;
    if (ptrace_traceme_check()) return JNI_FALSE;
    if (frida_paths())         return JNI_FALSE;
    if (frida_maps())          return JNI_FALSE;
    if (frida_threads())       return JNI_FALSE;
    if (xposed_maps())         return JNI_FALSE;
    if (emulator_check())      return JNI_FALSE;
    if (task_tracer())         return JNI_FALSE;
    if (hook_detected())       return JNI_FALSE;
    return JNI_TRUE;
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_hasFrida(JNIEnv*, jclass) {
    return (frida_paths() || frida_maps() || frida_threads()) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_hasDebugger(JNIEnv*, jclass) {
    return (tracer_pid() || ptrace_traceme_check()) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_hasXposed(JNIEnv*, jclass) {
    return xposed_maps() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_hasEmulator(JNIEnv*, jclass) {
    return emulator_check() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_libcHooked(JNIEnv*, jclass) {
    return hook_detected() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_hasTaskTrace(JNIEnv*, jclass) {
    return task_tracer() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jstring JNICALL Java_com_phantom_loader_NativeGuard_deviceFingerprint(JNIEnv* env, jclass) {
    std::string fp;
    char buf[256];
    FILE* f = fopen("/proc/sys/kernel/random/boot_id", "r");
    if (f) { if (fgets(buf, sizeof(buf), f)) fp += buf; fclose(f); }
    fp += "|";
    f = fopen("/system/build.prop", "r");
    if (f) {
        while (fgets(buf, sizeof(buf), f)) {
            if (!strncmp(buf, "ro.product.model=", 17)) { fp += buf; break; }
        }
        fclose(f);
    }
    return env->NewStringUTF(fp.c_str());
}

// --- memfd loader entry point for AgentLoader ---
extern "C" JNIEXPORT jboolean JNICALL
Java_com_phantom_loader_AgentLoader_nLoadEncrypted(
        JNIEnv* env, jclass, jbyteArray data, jstring name) {
    if (!data) return JNI_FALSE;
    jsize sz = env->GetArrayLength(data);
    if (sz < 64) return JNI_FALSE;
    jbyte* bytes = env->GetByteArrayElements(data, nullptr);
    if (!bytes) return JNI_FALSE;
    const char* ns = name ? env->GetStringUTFChars(name, nullptr) : nullptr;
    void* h = phantom_dlopen_mem((const uint8_t*)bytes, (size_t)sz, ns);
    env->ReleaseByteArrayElements(data, bytes, JNI_ABORT);
    if (ns) env->ReleaseStringUTFChars(name, ns);
    return h ? JNI_TRUE : JNI_FALSE;
}
