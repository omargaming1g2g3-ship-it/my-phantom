// language: C++, file: app/src/main/cpp/safe_mem.cpp
#define _GNU_SOURCE
#include "safe_mem.h"
#include "syscall_raw.h"
#include <sys/uio.h>
#include <unistd.h>
#include <link.h>
#include <cstring>

bool phantom_safe_read(uintptr_t addr, void* buf, size_t n) {
    if (!addr || !buf || !n) return false;
    if (addr < 0x10000ULL) return false;
    struct iovec local  = { buf, n };
    struct iovec remote = { (void*) addr, n };
    long r = raw_syscall6(RS_PROCESS_VM_READV,
                          0, (long)&local, 1, (long)&remote, 1, 0);
    return r == (long) n;
}

bool phantom_safe_write(uintptr_t addr, const void* buf, size_t n) {
    if (!addr || !buf || !n) return false;
    if (addr < 0x10000ULL) return false;
    struct iovec local  = { (void*) buf, n };
    struct iovec remote = { (void*) addr, n };
    long r = raw_syscall6(RS_PROCESS_VM_WRITEV,
                          0, (long)&local, 1, (long)&remote, 1, 0);
    return r == (long) n;
}

uintptr_t phantom_find_module(const char* name) {
    struct Ctx { uintptr_t base; const char* name; } ctx{ 0, name };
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

void phantom_install_guard() {
    // process_vm_readv/writev return EFAULT instead of SIGSEGV — no handler needed.
}
