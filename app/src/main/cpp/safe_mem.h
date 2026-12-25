// language: C++, file: app/src/main/cpp/safe_mem.h
#pragma once
#include <cstdint>
#include <cstddef>

bool phantom_safe_read(uintptr_t addr, void* buf, size_t n);
bool phantom_safe_write(uintptr_t addr, const void* buf, size_t n);
uintptr_t phantom_find_module(const char* name);
void phantom_install_guard();
