// SPDX-License-Identifier: MIT
#pragma warning(disable: 4244)

#include "sample.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numeric>

#define CHECK(test) do { if (!(test)) { std::cerr << "Failed on line " << __LINE__ << " " #test "\n"; return 1; } } while (false)

int main()
{
    using namespace ss256;
    SampleSpec spec;
    CHECK(parseLength(L"2305843009213693951", spec.size) && spec.size == maxSampleBytes);
    CHECK(!parseLength(L"2305843009213693952", spec.size));
    CHECK(!parseLength(L"", spec.size) && !parseLength(L"-1", spec.size));
    CHECK(!parseLength(L"5.5", spec.size) && !parseLength(L"123x", spec.size));
    CHECK(parseSeed(L"Ff", spec.seed) && spec.seed == 255);
    CHECK(!parseSeed(L"0", spec.seed) && !parseSeed(L"123456789", spec.seed));
    CHECK(!parseSeed(L"xy", spec.seed));
    CHECK(parsePattern(L"00 aaFF 55", spec.pattern));
    CHECK(spec.pattern == std::vector<unsigned char>({0, 170, 255, 85}));
    for (auto invalid : {L"0", L" ", L"1 2", L"GG", L"11@"})
        CHECK(!parsePattern(invalid, spec.pattern));

    spec.seed = 1;
    spec.pattern = {0, 0xff, 0x42};
    for (auto n : {0, 1, 2, 3, 55, 56, 63, 64, 65, 127, 128, 129, 65535, 65536, 65537, 65549, 1048589}) {
        for (auto kind : {SampleKind::Fill, SampleKind::Random}) {
            spec.size = n;
            spec.kind = kind;
            spec.storage = SampleStorage::RetainAll;
            Digest baseline{};
            SampleStats a;
            CHECK(generate(spec, InputMode::Normal, baseline, [&](const SampleStats& s){ a = s; return true; })
                  == SampleResult::Success);
            CHECK(a.size == spec.size);
            // Check both generator tabs against the one-shot digest and stats.
            for (auto storage : {SampleStorage::RetainAll, SampleStorage::StreamIntermediate}) {
                spec.storage = storage;
                for (auto mode : {InputMode::Normal, InputMode::Intermediate}) {
                    if (storage == SampleStorage::RetainAll && mode == InputMode::Normal) continue;
                    Digest actual{};
                    SampleStats b;
                    CHECK(generate(spec, mode, actual, [&](const SampleStats& s){ b = s; return true; })
                          == SampleResult::Success);
                    CHECK(actual == baseline);
                    CHECK(a.size == b.size && a.first == b.first && a.counts == b.counts);
                    CHECK(a.entropy() == b.entropy());
                }
            }
            CHECK(std::accumulate(a.counts.begin(), a.counts.end(), uint64_t{0}) == spec.size);
            CHECK(a.entropy().has_value() == (n != 0));
            if (n == 0) CHECK(baseline == digest(""));
            if (kind == SampleKind::Fill) {
                std::string raw;
                for (int i = 0; i < n; ++i) raw.push_back(static_cast<char>(spec.pattern[i % 3]));
                CHECK(baseline == digest(raw));
            } else if (n == 65549) {
                CHECK(hex(baseline) == "f77bb765b18f02505e8505830f78b8b0fd1041782a502c4439a8cd1fee00ef9f");
            }
        }
    }
    // The initial GUI settings are also a reproducible sample.
    spec.kind = SampleKind::Random;
    spec.seed = 0x12345678;
    spec.size = 4096;
    SampleStats initial;
    Digest firstDigest{};
    CHECK(generate(spec, InputMode::Normal, firstDigest, [&](const SampleStats& s) {
        initial = s;
        return true;
    }) == SampleResult::Success);
    CHECK(hex(firstDigest) == "56289d0e35f8f92467314c240e03dda1e54d316eaea404f7c552c8ff99ff2f93");
    CHECK(std::abs(initial.entropy().value() - 7.9501) < 0.00005);
    spec.kind = SampleKind::Fill;
    spec.size = 256;
    Digest result{};
    for (int symbols : {1, 2, 4, 256}) {
        spec.pattern.resize(symbols);
        std::iota(spec.pattern.begin(), spec.pattern.end(), 0);
        SampleStats stats;
        CHECK(generate(spec, InputMode::Intermediate, result, [&](const SampleStats& s){ stats = s; return true; })
              == SampleResult::Success);
        CHECK(std::abs(stats.entropy().value() - std::log2(symbols)) < 1e-12);
    }
    const auto before = result;
    spec.size = 1000000;
    for (auto mode : {InputMode::Normal, InputMode::Intermediate}) {
        uint64_t stoppedAt = 0;
        CHECK(generate(spec, mode, result, [&](const SampleStats& s) {
            stoppedAt = s.size;
            return s.size == 0;
        }) == SampleResult::Cancelled);
        CHECK(stoppedAt > 0 && stoppedAt < spec.size);
        CHECK(result == before);
    }
    // A streaming run can start even if the requested length could never fit
    // in RAM. Stop at the first progress update, without publishing a digest.
    spec.storage = SampleStorage::StreamIntermediate;
    spec.size = maxSampleBytes;
    uint64_t processed = 0;
    CHECK(generate(spec, InputMode::Intermediate, result, [&](const SampleStats& s) {
        processed = s.size;
        return s.size == 0;
    }) == SampleResult::Cancelled);
    CHECK(processed > 0 && processed < spec.size);
    CHECK(result == before);
    spec.pattern.clear();
    CHECK(generate(spec, InputMode::Intermediate, result) == SampleResult::InvalidInput);
    CHECK(result == before);
    return 0;
}
