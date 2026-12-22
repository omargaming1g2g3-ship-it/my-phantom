#pragma once
#include <cstdint>
#include <cstddef>
extern "C" {
    uintptr_t phantom_find_module(const char* name);
    bool phantom_safe_read(uintptr_t addr, void* out, size_t n);
    bool phantom_safe_write(uintptr_t addr, const void* in, size_t n);
    void phantom_install_guard();
    void stealth_hooks_install();
}
