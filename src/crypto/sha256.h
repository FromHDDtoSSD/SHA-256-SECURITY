// Copyright (c) 2014-2018 The Bitcoin Core developers
// Copyright (c) 2018-2021 The SorachanCoin Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef SS256_CRYPTO_SHA256_H
#define SS256_CRYPTO_SHA256_H

#include <stddef.h>
#include <stdint.h>

/** Incremental SHA-256. Call Reset before reusing a finalized object. */
class CSHA256
{
private:
    uint32_t s[8];
    unsigned char buf[64]{};
    uint64_t bytes;
public:
    static constexpr size_t OUTPUT_SIZE = 32;

    CSHA256();
    // Restore a complete, pre-Finalize checkpoint from the same byte stream.
    // Both arrays must be present. bytesIn counts all bytes written so far.
    CSHA256(uint32_t* prev, uint64_t bytesIn, unsigned char* bufIn);
    CSHA256& Write(const unsigned char* data, size_t len);
    // Optional, independent snapshots after the write. Supply space for
    // eight native uint32_t words and 64 bytes, respectively.
    CSHA256& Write(const unsigned char* data, size_t len,
                   uint32_t* stateOut, unsigned char* bufOut = nullptr);
    void Finalize(unsigned char hash[OUTPUT_SIZE]);
    CSHA256& Reset();

    // Upstream compatibility. The supplied state must end on a 64-byte boundary.
    void InitSet(const uint32_t dIn[], uint64_t bytesIn);
    static constexpr size_t Size() { return OUTPUT_SIZE; }
    void Clean();
};

#endif // SS256_CRYPTO_SHA256_H
