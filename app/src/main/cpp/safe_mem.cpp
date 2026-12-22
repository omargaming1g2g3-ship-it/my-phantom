#define _GNU_SOURCE
#include "safe_mem.h"
#include <signal.h>
#include <setjmp.h>
#include <cstring>
#include <link.h>
static __thread sigjmp_buf t_jmp;
static __thread volatile sig_atomic_t t_armed = 0;
static void segv_handler(int sig) {
    if (t_armed) { t_armed = 0; siglongjmp(t_jmp, 1); }
    signal(sig, SIG_DFL);
    raise(sig);
}
void phantom_install_guard() {
    static char alt[65536];
    stack_t ss{ alt, sizeof(alt), 0 };
    sigaltstack(&ss, nullptr);
    struct sigaction sa{};
    sa.sa_handler = segv_handler;
    sa.sa_flags = SA_NODEFER | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, nullptr);
    sigaction(SIGBUS, &sa, nullptr);
}
bool phantom_safe_read(uintptr_t addr, void* out, size_t n) {
    if (addr < 0x10000000ULL || addr > 0x800000000000ULL) return false;
    if (sigsetjmp(t_jmp, 1) != 0) return false;
    t_armed = 1;
    memcpy(out, (const void*) addr, n);
    t_armed = 0;
    return true;
}
bool phantom_safe_write(uintptr_t addr, const void* in, size_t n) {
    if (addr < 0x10000000ULL || addr > 0x800000000000ULL) return false;
    if (sigsetjmp(t_jmp, 1) != 0) return false;
    t_armed = 1;
    memcpy((void*) addr, in, n);
    t_armed = 0;
    return true;
}
uintptr_t phantom_find_module(const char* name) {
    struct Ctx { const char* name; uintptr_t base; } ctx{ name, 0 };
    dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* d) -> int {
        auto* c = static_cast<Ctx*>(d);
        if (info->dlpi_name && strstr(info->dlpi_name, c->name)) {
            c->base = (uintptr_t) info->dlpi_addr;
            return 1;
        }
        return 0;
    }, &ctx);
    return ctx.base;
}
