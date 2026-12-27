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
#include <dirent.h>
#include <dlfcn.h>
#include <cstdint>
#include <string>
#include "syscall_raw.h"

extern "C" void* phantom_dlopen_mem(const uint8_t* enc, size_t sz, const char* name);

/* ---- raw helpers ---- */
static int raw_open_ro(const char* path) {
    return (int) raw_syscall4(RS_OPENAT, -100, (long) path, 0, 0);
}
static long raw_read_fd(int fd, void* buf, size_t sz) {
    return raw_syscall3(RS_READ, fd, (long) buf, (long) sz);
}
static void raw_close_fd(int fd) {
    raw_syscall1(RS_CLOSE, fd);
}
static bool raw_faccessat(const char* path) {
    long r = raw_syscall4(269, -100, (long) path, 0, 0);
    return r == 0;
}

/* ---- 1. TracerPid (raw syscall) ---- */
static bool tracer_pid() {
    int fd = raw_open_ro("/proc/self/status");
    if (fd < 0) return false;
    char buf[1024];
    long nread = raw_read_fd(fd, buf, sizeof(buf) - 1);
    raw_close_fd(fd);
    if (nread <= 0) return false;
    buf[nread] = 0;
    const char* tp = strstr(buf, "TracerPid:");
    if (!tp) return false;
    tp += 10;
    while (*tp == ' ' || *tp == '\t') tp++;
    return atoi(tp) != 0;
}

/* ---- 2. ptrace(PTRACE_TRACEME) via raw syscall ---- */
static bool ptrace_traceme_check() {
    long r = raw_syscall4(RS_PTRACE, 0 /*PTRACE_TRACEME*/, 0, 0, 0);
    if (r == -1) return true;
    raw_syscall4(RS_PTRACE, 17 /*PTRACE_DETACH*/, 0, 0, 0);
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
    for (int i = 0; p[i]; ++i)
        if (raw_faccessat(p[i])) return true;
    return false;
}

/* ---- 4. Frida maps ---- */
static bool frida_maps() {
    int fd = raw_open_ro("/proc/self/maps");
    if (fd < 0) return false;
    char buf[4096];
    long nread = raw_read_fd(fd, buf, sizeof(buf) - 1);
    raw_close_fd(fd);
    if (nread <= 0) return false;
    buf[nread] = 0;

    const char* patterns[] = {
        "frida-agent", "frida-agent-32", "frida-agent-64",
        "gum-js-loop", "gmain", "gdbus", "linjector",
        "frida-gadget", "gadget.so", "libfrida", nullptr
    };
    for (int i = 0; patterns[i]; ++i)
        if (strstr(buf, patterns[i])) return true;
    return false;
}

/* ---- 5. Frida threads (raw getdents64) ---- */
struct LinuxDirent64 {
    uint64_t d_ino;
    int64_t  d_off;
    unsigned short d_reclen;
    unsigned char  d_type;
    char d_name[];
};

static bool frida_threads() {
    int fd = (int) raw_syscall4(RS_OPENAT, -100, (long) "/proc/self/task", 0x10000, 0);
    if (fd < 0) return false;

    char buf[4096];
    bool found = false;
    long nread;
    while ((nread = raw_syscall3(RS_GETDENTS64, fd, (long) buf, sizeof(buf))) > 0) {
        long pos = 0;
        while (pos < nread) {
            auto* d = (LinuxDirent64*)(buf + pos);
            if (d->d_name[0] >= '0' && d->d_name[0] <= '9') {
                char path[128];
                snprintf(path, sizeof(path), "/proc/self/task/%s/comm", d->d_name);
                int tfd = raw_open_ro(path);
                if (tfd >= 0) {
                    char name[64] = {0};
                    long tn = raw_read_fd(tfd, name, sizeof(name) - 1);
                    raw_close_fd(tfd);
                    if (tn > 0) {
                        name[tn] = 0;
                        if (strstr(name, "gmain") || strstr(name, "gum-js-loop") ||
                            strstr(name, "pool-frida") || strstr(name, "frida")) {
                            found = true;
                            break;
                        }
                    }
                }
            }
            pos += d->d_reclen;
        }
        if (found) break;
    }
    raw_close_fd(fd);
    return found;
}

/* ---- 6. Xposed / LSPosed / Riru / Zygisk / Magisk maps ---- */
static bool xposed_maps() {
    int fd = raw_open_ro("/proc/self/maps");
    if (fd < 0) return false;
    char buf[4096];
    long nread = raw_read_fd(fd, buf, sizeof(buf) - 1);
    raw_close_fd(fd);
    if (nread <= 0) return false;
    buf[nread] = 0;
    if (strstr(buf, "XposedBridge") || strstr(buf, "xposed") ||
        strstr(buf, "substrate") || strstr(buf, "LSPosed") ||
        strstr(buf, "riru") || strstr(buf, "zygisk") ||
        strstr(buf, "magisk") || strstr(buf, "kpm")) return true;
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
    for (int i = 0; files[i]; ++i)
        if (raw_faccessat(files[i])) return true;
    return false;
}

/* ---- 8. Task tracer (raw getdents64) ---- */
static bool task_tracer() {
    int fd = (int) raw_syscall4(RS_OPENAT, -100, (long) "/proc/self/task", 0x10000, 0);
    if (fd < 0) return false;

    char buf[4096];
    bool found = false;
    long nread;
    while ((nread = raw_syscall3(RS_GETDENTS64, fd, (long) buf, sizeof(buf))) > 0) {
        long pos = 0;
        while (pos < nread) {
            auto* d = (LinuxDirent64*)(buf + pos);
            if (d->d_name[0] >= '0' && d->d_name[0] <= '9') {
                char path[128];
                snprintf(path, sizeof(path), "/proc/self/task/%s/status", d->d_name);
                int sfd = raw_open_ro(path);
                if (sfd >= 0) {
                    char sbuf[512];
                    long sn = raw_read_fd(sfd, sbuf, sizeof(sbuf) - 1);
                    raw_close_fd(sfd);
                    if (sn > 0) {
                        sbuf[sn] = 0;
                        const char* tp = strstr(sbuf, "TracerPid:");
                        if (tp) {
                            tp += 10;
                            while (*tp == ' ' || *tp == '\t') tp++;
                            if (atoi(tp) != 0) { found = true; break; }
                        }
                    }
                }
            }
            pos += d->d_reclen;
        }
        if (found) break;
    }
    raw_close_fd(fd);
    return found;
}

/* ---- 9. Inline hook detection ---- */
static bool is_branch(uint32_t insn) {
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
    int fd = raw_open_ro("/proc/sys/kernel/random/boot_id");
    if (fd >= 0) {
        long n = raw_read_fd(fd, buf, sizeof(buf) - 1);
        raw_close_fd(fd);
        if (n > 0) { buf[n] = 0; fp += buf; }
    }
    fp += "|";
    fd = raw_open_ro("/system/build.prop");
    if (fd >= 0) {
        char b2[1024];
        long n = raw_read_fd(fd, b2, sizeof(b2) - 1);
        raw_close_fd(fd);
        if (n > 0) {
            b2[n] = 0;
            char* line = strtok(b2, "\n");
            while (line) {
                if (!strncmp(line, "ro.product.model=", 17)) { fp += line; break; }
                line = strtok(nullptr, "\n");
            }
        }
    }
    return env->NewStringUTF(fp.c_str());
}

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
