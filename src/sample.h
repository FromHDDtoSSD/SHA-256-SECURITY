// SPDX-License-Identifier: MIT
#pragma once
#include "hash_input.h"

#include <array>
#include <functional>
#include <vector>

namespace ss256 {
constexpr uint64_t maxSampleBytes = UINT64_MAX / 8;
enum class SampleKind { Random, Fill };
// Normal input always retains the full sample and makes a single Write call.
enum class SampleStorage { RetainAll, StreamIntermediate };
struct SampleSpec {
    uint64_t size = 0;
    SampleKind kind = SampleKind::Random;
    uint32_t seed = 1;
    std::vector<unsigned char> pattern;
    SampleStorage storage = SampleStorage::RetainAll;
};

struct SampleStats {
    std::array<uint64_t, 256> counts{};
    std::array<unsigned char, 16> first{};
    uint64_t size = 0;
    // Empirical Shannon entropy over individual byte values (bits per byte).
    std::optional<double> entropy() const;
};

bool parseLength(std::wstring_view text, uint64_t& size);
bool parseSeed(std::wstring_view text, uint32_t& seed);
bool parsePattern(std::wstring_view text, std::vector<unsigned char>& pattern);

enum class SampleResult { Success, InvalidInput, NoMemory, Cancelled, Mismatch };
// A false callback result cancels the operation. Only publish a final digest
// after successful completion. Stats include a fixed-size preview in both modes.
using SampleProgress = std::function<bool(const SampleStats&)>;
SampleResult generate(const SampleSpec& spec, InputMode mode, Digest& result,
                      const SampleProgress& progress = {});
SampleResult generate2(const SampleSpec& spec, InputMode mode, Digest& result,
                      const SampleProgress& progress = {});
} // namespace ss256
