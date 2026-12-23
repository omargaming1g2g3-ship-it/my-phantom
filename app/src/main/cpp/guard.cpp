#include <jni.h>
#include <android/log.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <sys/stat.h>
#include <dirent.h>
#include <string>
#include <cstdint>

// from memfd_loader.cpp
extern "C" void* phantom_dlopen_mem(const uint8_t* enc, size_t sz, const char* name);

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

static bool frida_paths() {
    const char* p[] = {
        "/data/local/tmp/frida-server",
        "/data/local/tmp/re.frida.server",
        "/data/local/tmp/frida",
        "/sdcard/frida-server",
        "/system/bin/frida-server",
        "/system/xbin/frida-server",
        nullptr
    };
    for (int i = 0; p[i]; ++i) if (access(p[i], F_OK) == 0) return true;
    return false;
}

static bool frida_maps() {
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) return false;
    char line[512];
    const char* n[] = {
        "frida-agent", "frida-agent-32", "frida-agent-64",
        "gum-js-loop", "gmain", "gdbus", "linjector",
        "frida-gadget", nullptr
    };
    while (fgets(line, sizeof(line), f)) {
        for (int i = 0; n[i]; ++i) if (strstr(line, n[i])) { fclose(f); return true; }
    }
    fclose(f);
    return false;
}

static bool xposed_maps() {
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) return false;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, "XposedBridge") || strstr(line, "xposed")
            || strstr(line, "substrate") || strstr(line, "LSPosed")) {
            fclose(f); return true;
        }
    }
    fclose(f);
    return false;
}

static bool emulator_check() {
    const char* files[] = {
        "/dev/qemu_pipe", "/dev/socket/qemud",
        "/system/lib/libc_malloc_debug_qemu.so",
        "/sys/qemu_trace", "/system/bin/qemu-props", nullptr
    };
    for (int i = 0; files[i]; ++i) if (access(files[i], F_OK) == 0) return true;
    return false;
}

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

extern "C" JNIEXPORT void JNICALL Java_com_phantom_loader_NativeGuard_init(JNIEnv*, jclass) {}

extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_isSafe(JNIEnv*, jclass) {
    if (tracer_pid())     return JNI_FALSE;
    if (frida_paths())    return JNI_FALSE;
    if (frida_maps())     return JNI_FALSE;
    if (xposed_maps())    return JNI_FALSE;
    if (emulator_check()) return JNI_FALSE;
    if (task_tracer())    return JNI_FALSE;
    return JNI_TRUE;
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_hasFrida(JNIEnv*, jclass) {
    return (frida_paths() || frida_maps()) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_hasDebugger(JNIEnv*, jclass) {
    return tracer_pid() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_hasXposed(JNIEnv*, jclass) {
    return xposed_maps() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_hasEmulator(JNIEnv*, jclass) {
    return emulator_check() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_phantom_loader_NativeGuard_libcHooked(JNIEnv*, jclass) {
    return JNI_FALSE;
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
