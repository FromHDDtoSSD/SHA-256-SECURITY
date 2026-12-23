// SPDX-License-Identifier: MIT
#pragma once

#include "crypto/sha256.h"
#include <array>
#include <string>
#include <string_view>

namespace ss256 {
using Digest = std::array<unsigned char, CSHA256::OUTPUT_SIZE>;

inline Digest finish(CSHA256& hash)
{
    Digest out{};
    hash.Finalize(out.data());
    hash.Clean();
    return out;
}

inline Digest digest(std::string_view bytes)
{
    CSHA256 hash;
    hash.Write(reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size());
    return finish(hash);
}

inline std::string hex(const Digest& bytes)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string result(bytes.size() * 2, '0');
    size_t i = 0;
    for (auto b : bytes) {
        result[i++] = digits[b >> 4];
        result[i++] = digits[b & 15];
    }
    return result;
}
} // namespace ss256
