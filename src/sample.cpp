// SPDX-License-Identifier: MIT
#include "sample.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <new>

namespace ss256 {
namespace {
int hexDigit(wchar_t c)
{
    if (c >= L'0' && c <= L'9') return c - L'0';
    if (c >= L'a' && c <= L'f') return 10 + c - L'a';
    if (c >= L'A' && c <= L'F') return 10 + c - L'A';
    return -1;
}

// Sample generator only. One xorshift32 step per byte, taking the low byte.
// Retain generator state across chunks so both input paths get identical data.
class ByteSource {
    const SampleSpec& spec;
    uint32_t x;
    size_t index = 0;
public:
    explicit ByteSource(const SampleSpec& settings) : spec(settings), x(settings.seed) {}
    unsigned char next()
    {
        if (spec.kind == SampleKind::Fill) {
            const auto value = spec.pattern[index++];
            if (index == spec.pattern.size()) index = 0;
            return value;
        }
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        return static_cast<unsigned char>(x);
    }
};
} // namespace

bool parseLength(std::wstring_view text, uint64_t& size)
{
    if (text.empty()) return false;
    uint64_t n = 0;
    for (auto c : text) {
        if (c < L'0' || c > L'9') return false;
        const auto digit = static_cast<unsigned>(c - L'0');
        if (n > (maxSampleBytes - digit) / 10) return false;
        n = n * 10 + digit;
    }
    size = n;
    return true;
}

bool parseSeed(std::wstring_view text, uint32_t& seed)
{
    if (text.empty() || text.size() > 8) return false;
    uint32_t n = 0;
    for (auto c : text) {
        const auto v = hexDigit(c);
        if (v < 0) return false;
        n = (n << 4) | static_cast<uint32_t>(v);
    }
    if (!n) return false;
    seed = n;
    return true;
}

bool parsePattern(std::wstring_view text, std::vector<unsigned char>& pattern)
{
    std::vector<unsigned char> bytes;
    int high = -1;
    for (auto c : text) {
        if ((c == L' ' || c == L'\t') && high < 0) continue;
        const auto v = hexDigit(c);
        if (v < 0) return false;
        if (high < 0) high = v;
        else {
            bytes.push_back(static_cast<unsigned char>((high << 4) | v));
            high = -1;
        }
    }
    if (high >= 0 || bytes.empty()) return false;
    pattern.swap(bytes);
    return true;
}

std::optional<double> SampleStats::entropy() const
{
    if (!size) return std::nullopt;
    double bits = 0;
    for (auto count : counts) {
        if (count == 0) continue;
        const double p = static_cast<double>(count) / static_cast<double>(size);
        bits -= p * std::log2(p);
    }
    return std::clamp(bits, 0.0, 8.0);
}

SampleResult generate(const SampleSpec& spec, InputMode mode, Digest& result,
                      const SampleProgress& progress)
{
    if (spec.size > maxSampleBytes ||
        (spec.kind == SampleKind::Random ? spec.seed == 0 : spec.pattern.empty()))
        return SampleResult::InvalidInput;

    const bool normal = mode == InputMode::Normal;
    const bool stream = !normal && spec.storage == SampleStorage::StreamIntermediate;
    std::unique_ptr<unsigned char[]> memory;
    if (!stream && spec.size) {
        if (spec.size > static_cast<uint64_t>(PTRDIFF_MAX)) return SampleResult::NoMemory;
        memory.reset(new (std::nothrow) unsigned char[static_cast<size_t>(spec.size)]);
        if (!memory) return SampleResult::NoMemory;
    }

    SampleStats stats;
    ByteSource source(spec);
    HashInput hash(mode);
    if (progress && !progress(stats)) return SampleResult::Cancelled;
    // This interval controls progress reporting and cancellation only.
    constexpr size_t progressInterval = 256 * 1024;
    while (stats.size < spec.size) {
        const auto count = static_cast<size_t>(std::min<uint64_t>(progressInterval, spec.size - stats.size));
        auto* data = stream ? nullptr : memory.get() + static_cast<size_t>(stats.size);
        for (size_t i = 0; i < count; ++i) {
            const auto b = source.next();
            // Generate 2 streams each byte immediately, including to the
            // independent reference in HashInput. There is no staging buffer.
            if (stream) hash.write(&b, 1);
            else data[i] = b;
            ++stats.counts[b];
            if (stats.size + i < stats.first.size())
                stats.first[static_cast<size_t>(stats.size) + i] = b;
        }
        // The original Generate tab keeps its full-buffer behavior.
        if (!normal && !stream) hash.write(data, count);
        stats.size += count;
        if (progress && !progress(stats)) return SampleResult::Cancelled;
    }
    // Exactly one application-level Write for the complete normal input.
    if (normal) hash.write(memory.get(), static_cast<size_t>(spec.size));
    if (progress && !progress(stats)) return SampleResult::Cancelled;
    return hash.finalize(result) ? SampleResult::Success : SampleResult::Mismatch;
}

// SHA-256 Imprint
struct result {
    uint8_t hash[32];
};

class sha256_im {
private:
    sha256_im() { vhash.reserve(300000); };
    std::vector<result> vhash;

public:
    static sha256_im &getinstance() {
        static sha256_im obj;
        return obj;
    }

    void clear() {
        vhash.clear();
    }

    void push(const result &r) {
        vhash.emplace_back(r);
    }

    bool check(size_t size) {
        auto checkhash = [](const uint8_t * a, const uint8_t * b, size_t size) {
            return std::memcmp(a, b, size) == 0;
        };

        if(vhash.size() < 2)
            return false;

        const size_t num = vhash.size();
        for(int i=0;  i < num; ++i) {
            for(int k = i+1; k < num; ++k) {
                if(k == num)
                    break;
                if(checkhash(vhash[i].hash, vhash[k].hash, size))
                    return true;
            }
        }

        return false;
    }
};

SampleResult generate2(const SampleSpec& spec, InputMode mode, Digest& result,
                       const SampleProgress& progress)
{
    if (spec.size > maxSampleBytes ||
        (spec.kind == SampleKind::Random ? spec.seed == 0 : spec.pattern.empty()))
        return SampleResult::InvalidInput;

    const bool normal = mode == InputMode::Normal;
    const bool stream = !normal && spec.storage == SampleStorage::StreamIntermediate;
    std::unique_ptr<unsigned char[]> memory;
    if (!stream && spec.size) {
        if (spec.size > static_cast<uint64_t>(PTRDIFF_MAX)) return SampleResult::NoMemory;
        memory.reset(new (std::nothrow) unsigned char[static_cast<size_t>(spec.size)]);
        if (!memory) return SampleResult::NoMemory;
    }

    SampleStats stats;
    ByteSource source(spec);
    HashInput hash(mode);
    if (progress && !progress(stats)) return SampleResult::Cancelled;
    // This interval controls progress reporting and cancellation only.
    const uint64_t count = spec.pattern.size();
    for (uint64_t i = 0; i < spec.size; i += count) {
        auto* data = stream ? nullptr : memory.get() + static_cast<size_t>(stats.size);
        const auto b = source.next();
        if (stream) hash.write(&b, 1);
        else data[i] = b;
        ++stats.counts[b];
        if (stats.size + i < stats.first.size())
            stats.first[static_cast<size_t>(stats.size) + i] = b;

        // The original Generate tab keeps its full-buffer behavior.
        if (!normal && !stream) hash.write(data, count);
        stats.size += count;
        if (progress && !progress(stats)) return SampleResult::Cancelled;
    }
    // Exactly one application-level Write for the complete normal input.
    if (normal) hash.write(memory.get(), static_cast<size_t>(spec.size));
    if (progress && !progress(stats)) return SampleResult::Cancelled;
    return hash.finalize(result) ? SampleResult::Success : SampleResult::Mismatch;
}
} // namespace ss256
