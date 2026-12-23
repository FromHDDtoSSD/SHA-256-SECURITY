// SPDX-License-Identifier: MIT
#include "digest.h"

#include <algorithm>
#include <iostream>

namespace {
int failures = 0;
void expect(std::string_view name, const ss256::Digest& d, const char* expected)
{
    if (ss256::hex(d) != expected) {
        std::cerr << name << " expected " << expected << ", got " << ss256::hex(d) << '\n';
        ++failures;
    }
}
}

int main()
{
    static_assert(CSHA256::Size() == 32);
    constexpr auto abc = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    expect("empty", ss256::digest({}), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    expect("abc", ss256::digest("abc"), abc);
    expect("NIST 448", ss256::digest("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
           "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    expect("million a", ss256::digest(std::string(1000000, 'a')),
           "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    expect("UTF-8", ss256::digest("日本語"), "77710aedc74ecfa33685e33a6c7df5cc83004da1bdcef7fb280f5c2b2e97e0a5");
    expect("embedded NUL", ss256::digest({"a\0b", 3}),
           "59b271ae1bbcb1d31d41929817f4b16fb439eb4f31520b5ad1d5ce98920a7138");

    const struct { size_t size; const char* expected; } cases[] = {
        {55,  "463eb28e72f82e0a96c0a4cc53690c571281131f672aa229e0d45ae59b598b59"},
        {56,  "da2ae4d6b36748f2a318f23e7ab1dfdf45acdc9d049bd80e59de82a60895f562"},
        {63,  "29af2686fd53374a36b0846694cc342177e428d1647515f078784d69cdb9e488"},
        {64,  "fdeab9acf3710362bd2658cdc9a29e8f9c757fcf9811603a8c447cd1d9151108"},
        {65,  "4bfd2c8b6f1eec7a2afeb48b934ee4b2694182027e6d0fc075074f2fabb31781"},
        {119, "da18797ed7c3a777f0847f429724a2d8cd5138e6ed2895c3fa1a6d39d18f7ec6"},
        {120, "f52b23db1fbb6ded89ef42a23ce0c8922c45f25c50b568a93bf1c075420bbb7c"},
        {127, "92ca0fa6651ee2f97b884b7246a562fa71250fedefe5ebf270d31c546bfea976"},
        {128, "471fb943aa23c511f6f72f8d1652d9c880cfa392ad80503120547703e56a2be5"},
        {129, "5099c6a56203f9687f7d33f4bfdf576d31dc91f6b695ecea38b2770c87631135"},
    };
    CSHA256 h;
    unsigned char input[130]{};
    for (size_t i = 0; i < 129; ++i) input[i + 1] = static_cast<unsigned char>(i);
    for (auto test : cases) {
        for (size_t step = 1; step <= test.size; ++step) {
            h.Reset().Write(nullptr, 0);
            for (size_t i = 0; i < test.size; i += step)
                h.Write(input + 1 + i, std::min(test.size - i, step));
            expect("chunked " + std::to_string(test.size), ss256::finish(h), test.expected);
        }
    }
    const unsigned char data[] = "abc";
    h.Reset().Write(data, 1);
    h.Reset().Write(data, 2).Write(data + 2, 1);
    expect("reset", ss256::finish(h), abc);
    return failures ? 1 : 0;
}
