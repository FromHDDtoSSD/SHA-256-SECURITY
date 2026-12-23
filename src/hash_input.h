// SPDX-License-Identifier: MIT
#pragma once

#include "digest.h"
#include <optional>

namespace ss256 {
enum class InputMode { Normal, Intermediate };

// One instance per input. File reads and generation batches share the running byte count.
class HashInput {
public:
    explicit HashInput(InputMode mode)
    {
        if (mode == InputMode::Intermediate) bytewise.emplace();
    }

    void write(const unsigned char* data, size_t length)
    {
        // Use the original two-argument API for the normal result and reference.
        normal.Write(data, length);
        if (!bytewise) return;

        for (size_t i = 0; i < length; ++i) {
            // Byte 1 uses the default constructor. For byte N the checkpoint
            // belongs to the first N-1 bytes, even across file reads.
            if (processed != 0) bytewise.emplace(s, processed, buf);
            bytewise->Write(data + i, 1, s, buf);
            ++processed;
        }
    }

    // Call once after the very last input byte. Publish no result on mismatch.
    bool finalize(Digest& output)
    {
        const Digest reference = finish(normal);
        if (!bytewise) {
            output = reference;
            return true;
        }
        const Digest resumed = finish(*bytewise);
        if (resumed != reference) return false;
        output = resumed;
        return true;
    }

private:
    CSHA256 normal;
    std::optional<CSHA256> bytewise;
    uint32_t s[8]{};
    uint64_t processed = 0;
    unsigned char buf[64]{};
};
} // namespace ss256
