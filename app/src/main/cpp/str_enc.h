#pragma once
#include <cstdint>
#include <cstddef>

namespace phantom_str {
static constexpr uint8_t kMask = 0x5A;

template<size_t N>
struct Enc {
    char data[N];
    constexpr Enc(const char (&s)[N]) {
        for (size_t i = 0; i < N; ++i) data[i] = static_cast<char>(s[i] ^ kMask);
    }
    void decode(char (&out)[N]) const {
        for (size_t i = 0; i < N; ++i) out[i] = static_cast<char>(data[i] ^ kMask);
    }
};
}
