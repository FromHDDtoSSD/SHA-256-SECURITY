// SPDX-License-Identifier: MIT
#pragma once
#include "hash_input.h"
#include <windows.h>

#include <atomic>

namespace ss256 {
// Application-defined error, separate from Win32 I/O failures.
constexpr DWORD digestMismatch = 0x20000001;
DWORD hashText(std::wstring_view text, InputMode mode, Digest& result, uint64_t& byteCount);

DWORD encodeText(std::wstring_view text, std::string& utf8);

struct FileProgress {
    std::atomic<bool> cancel{false};
    std::atomic<uint64_t> done{0}, total{0};
};
DWORD hashFile(const wchar_t* path, FileProgress& progress, Digest& digest,
               InputMode mode = InputMode::Normal);
} // namespace ss256
