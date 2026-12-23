// SPDX-License-Identifier: MIT
#include "hash_input.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <iostream>
#include <vector>

#define CHECK(test) do { if (!(test)) { std::cerr << "Failed at line " << __LINE__ << ": " #test "\n"; return 1; } } while (false)

int main()
{
    using namespace ss256;
    std::vector<unsigned char> data(1048589);
    for (size_t i = 0; i < data.size(); ++i) data[i] = static_cast<unsigned char>(i);

    // Exercise the optional outputs individually, including a no-op Write.
    uint32_t words[8]{}, separate[8]{};
    unsigned char block[64]{}, bufferOnly[64]{};
    CSHA256 h;
    h.Write(data.data(), 67, words, block);
    h.Write(nullptr, 0, separate, nullptr).Write(nullptr, 0, nullptr, bufferOnly);
    CHECK(std::memcmp(words, separate, sizeof(words)) == 0);
    CHECK(std::memcmp(block, bufferOnly, sizeof(block)) == 0);
    CHECK(std::memcmp(block, data.data() + 64, 3) == 0);
    CSHA256 resumed(words, 67, block);
    std::memset(words, 0, sizeof(words));
    std::memset(block, 0, sizeof(block));
    resumed.Write(data.data() + 67, 62, nullptr, nullptr);
    CHECK(hex(finish(resumed)) == "5099c6a56203f9687f7d33f4bfdf576d31dc91f6b695ecea38b2770c87631135");

    // Export after each possible split. The unused buffer tail can contain
    // bytes from an earlier block, and must never be included in the digest.
    for (size_t split = 0; split <= 257; ++split) {
        h.Reset().Write(data.data(), split, words, block);
        CSHA256 restart(words, split, block);
        restart.Write(data.data() + split, 257 - split);
        CSHA256 direct;
        direct.Write(data.data(), 257);
        CHECK(finish(restart) == finish(direct));
    }

    // Feed identical bytes using both GUI paths with varying read sizes.
    for (size_t n = 0; n <= 257; ++n) {
        const auto expected = digest({reinterpret_cast<const char*>(data.data()), n});
        for (size_t chunk : {1, 7, 63, 64, 65, 1024}) {
            for (auto mode : {InputMode::Normal, InputMode::Intermediate}) {
                HashInput input(mode);
                input.write(nullptr, 0);
                for (size_t pos = 0; pos < n; pos += chunk)
                    input.write(data.data() + pos, std::min(chunk, n - pos));
                Digest result{};
                CHECK(input.finalize(result));
                CHECK(result == expected);
            }
        }
    }
    HashInput file(InputMode::Intermediate);
    file.write(data.data(), 1048576);
    file.write(data.data() + 1048576, 13);
    Digest result{};
    CHECK(file.finalize(result));
    CHECK(hex(result) == "5a0fe938ec406409eab0d9c8703b4d8e17171660bd3d58d1c90493d2ab72016f");
    std::cout << "Checkpoint, bytewise and read-boundary tests passed.\n";
    return 0;
}
