// SPDX-License-Identifier: MIT
#include "input.h"

#include <climits>
#include <memory>

namespace ss256 {
DWORD encodeText(std::wstring_view text, std::string& utf8)
{
    utf8.clear();
    if (text.empty()) return ERROR_SUCCESS;
    if (text.size() > INT_MAX / 2) return ERROR_FILE_TOO_LARGE;
    // Windows EDIT normally provides CRLF. Treat pasted LF and CR identically.
    std::wstring normalized;
    normalized.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'\r' || text[i] == L'\n') {
            if (text[i] == L'\r' && i + 1 < text.size() && text[i + 1] == L'\n') ++i;
            normalized += L"\r\n";
        } else {
            normalized += text[i];
        }
    }
    const auto convert = [&](char* out, int size) {
        return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, normalized.data(),
            static_cast<int>(normalized.size()), out, size, nullptr, nullptr);
    };
    const int n = convert(nullptr, 0);
    if (!n) return GetLastError();
    utf8.resize(n);
    if (!convert(utf8.data(), n)) return GetLastError();
    return ERROR_SUCCESS;
}

DWORD hashText(std::wstring_view text, InputMode mode, Digest& result, uint64_t& byteCount)
{
    std::string utf8;
    const DWORD status = encodeText(text, utf8);
    if (status) return status;
    byteCount = utf8.size();
    HashInput hash(mode);
    hash.write(reinterpret_cast<const unsigned char*>(utf8.data()), utf8.size());
    return hash.finalize(result) ? ERROR_SUCCESS : digestMismatch;
}

namespace {
struct File {
    HANDLE handle;
    ~File() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
};

uint64_t sizeOf(const BY_HANDLE_FILE_INFORMATION& data)
{
    return (uint64_t{data.nFileSizeHigh} << 32) | data.nFileSizeLow;
}
}

DWORD hashFile(const wchar_t* path, FileProgress& progress, Digest& digest, InputMode mode)
{
    progress.done = 0;
    progress.total = 0;
    if (progress.cancel) return ERROR_CANCELLED;

    // Deny concurrent writes or removal while hashing a regular file.
    File file{CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr)};
    if (file.handle == INVALID_HANDLE_VALUE) return GetLastError();
    if (GetFileType(file.handle) != FILE_TYPE_DISK) return ERROR_INVALID_DATA;
    BY_HANDLE_FILE_INFORMATION before{}, after{};
    if (!GetFileInformationByHandle(file.handle, &before)) return GetLastError();
    if (before.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return ERROR_DIRECTORY;
    const auto size = sizeOf(before);
    if (size > UINT64_MAX / 8) return ERROR_FILE_TOO_LARGE;
    progress.total = size;

    constexpr DWORD block = 1024 * 1024;
    std::unique_ptr<unsigned char[]> buffer(new (std::nothrow) unsigned char[block]);
    if (!buffer) return ERROR_NOT_ENOUGH_MEMORY;
    HashInput hash(mode);
    uint64_t done = 0;
    while (done < size) {
        if (progress.cancel) return ERROR_CANCELLED;
        const DWORD request = size - done < block ? static_cast<DWORD>(size - done) : block;
        DWORD count = 0;
        if (!ReadFile(file.handle, buffer.get(), request, &count, nullptr)) return GetLastError();
        if (count == 0) return ERROR_HANDLE_EOF;
        hash.write(buffer.get(), count);
        done += count;
        progress.done = done;
    }
    if (progress.cancel) return ERROR_CANCELLED;
    if (!GetFileInformationByHandle(file.handle, &after)) return GetLastError();
    if (sizeOf(after) != size ||
        CompareFileTime(&before.ftLastWriteTime, &after.ftLastWriteTime) != 0)
        return ERROR_FILE_INVALID;
    return hash.finalize(digest) ? ERROR_SUCCESS : digestMismatch;
}
} // namespace ss256
