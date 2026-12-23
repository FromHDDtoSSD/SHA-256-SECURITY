// SPDX-License-Identifier: MIT
#include "win32/input.h"

#include <iostream>
#include <vector>

#define CHECK(test) do { if (!(test)) { std::cerr << "Failed at line " << __LINE__ << ": " #test "\n"; return 1; } } while (false)

int main()
{
    std::string bytes;
    for (auto text : {L"", L"a", L"abc", L"日本語", L"あ\nい", L"あ\r\nい", L"SORA & SS256 🚀"}) {
        ss256::Digest standard{}, checkpoint{};
        uint64_t count1 = 0, count2 = 0;
        CHECK(ss256::hashText(text, ss256::InputMode::Normal, standard, count1) == 0);
        CHECK(ss256::hashText(text, ss256::InputMode::Intermediate, checkpoint, count2) == 0);
        CHECK(standard == checkpoint && count1 == count2);
    }
    for (auto s : {L"あ\r\nい", L"あ\nい", L"あ\rい"}) {
        CHECK(ss256::encodeText(s, bytes) == 0);
        CHECK(bytes.size() == 8);
        CHECK(ss256::hex(ss256::digest(bytes)) == "44d28152851a686c95948619ade9ff881300d499cf38d414bd274448efbfe82c");
    }
    CHECK(ss256::encodeText(L"SORA & SS256 🚀", bytes) == 0);
    CHECK(ss256::hex(ss256::digest(bytes)) == "2da0b0bcf1e87e6c8f892ab17069eadf29a913d8c1c354245bcbf404a8647d0e");
    CHECK(ss256::encodeText(L" x \n", bytes) == 0 && bytes == " x \r\n");
    CHECK(ss256::encodeText(L"", bytes) == 0 && bytes.empty());
    CHECK(ss256::encodeText(std::wstring(1, wchar_t(0xd800)), bytes) == ERROR_NO_UNICODE_TRANSLATION);

    const std::wstring name = L"試験データ " + std::to_wstring(GetCurrentProcessId()) + L".bin";
    const auto path = name.c_str();
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(file != INVALID_HANDLE_VALUE);
    struct Cleanup { const wchar_t* path; ~Cleanup() { DeleteFileW(path); } } cleanup{path};
    ss256::FileProgress progress;
    ss256::Digest result{};
    CHECK(ss256::hashFile(path, progress, result) != 0);
    CHECK(CloseHandle(file));
    CHECK(ss256::hashFile(path, progress, result) == 0 && result == ss256::digest(""));
    CHECK(progress.total == 0 && progress.done == 0);
    CHECK(ss256::hashFile(path, progress, result, ss256::InputMode::Intermediate) == 0);
    CHECK(result == ss256::digest(""));
    file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(file != INVALID_HANDLE_VALUE);
    std::vector<unsigned char> data(1048589);
    for (size_t i = 0; i < data.size(); ++i) data[i] = static_cast<unsigned char>(i);
    DWORD written = 0;
    CHECK(WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr));
    CHECK(CloseHandle(file) && written == data.size());
    CHECK(ss256::hashFile(path, progress, result) == 0);
    CHECK(progress.total == data.size() && progress.done == data.size());
    CHECK(ss256::hex(result) == "5a0fe938ec406409eab0d9c8703b4d8e17171660bd3d58d1c90493d2ab72016f");
    const auto saved = result;
    result.fill(0);
    CHECK(ss256::hashFile(path, progress, result, ss256::InputMode::Intermediate) == 0);
    CHECK(result == saved && progress.done == data.size());
    progress.cancel = true;
    CHECK(ss256::hashFile(path, progress, result) == ERROR_CANCELLED && result == saved);
    progress.cancel = false;
    CHECK(DeleteFileW(path));
    CHECK(ss256::hashFile(path, progress, result) == ERROR_FILE_NOT_FOUND && result == saved);
    return 0;
}
