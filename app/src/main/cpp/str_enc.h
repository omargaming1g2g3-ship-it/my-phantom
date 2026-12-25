// language: C++, file: app/src/main/cpp/str_enc.h
#pragma once
#include <cstddef>
#include <cstdint>

namespace phantom_str {

template <size_t N>
struct Enc {
    uint8_t data[N];

    constexpr Enc(const char (&s)[N]) : data{} {
        for (size_t i = 0; i < N; ++i) {
            data[i] = static_cast<uint8_t>(static_cast<uint8_t>(s[i]) ^ key(i));
        }
    }

    void decode(char* out) const {
        for (size_t i = 0; i < N; ++i) {
            out[i] = static_cast<char>(data[i] ^ key(i));
        }
        out[N - 1] = 0;
    }

    static constexpr uint8_t key(size_t i) {
        return static_cast<uint8_t>((0x5A + (i * 0x1F)) & 0xFF);
    }
};

}
