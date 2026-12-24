// SPDX-License-Identifier: MIT
#include "app.h"

#include <commctrl.h>
#include <commdlg.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <process.h>

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <new>
#include <utility>

namespace ui {
namespace {
constexpr UINT_PTR pollTimer = 1, copyTimer = 2;
constexpr UINT limit = 8 * 1024 * 1024;
struct Site {
    const wchar_t* label;
    const wchar_t* japanese;
    const wchar_t* english;
};
constexpr Site sites[] = {
    {L"IUEC", L"https://www.iuec.co.jp/", L"https://en.iuec.co.jp/"},
    {L"SORA", L"https://www.junkhdd.com/jp/", L"https://paiq.junkhdd.com/"},
    {L"SS256", L"https://satoshi-is-sha256.org/jp/", L"https://satoshi-is-sha256.org/"}
};
static_assert(sizeof(sites) / sizeof(sites[0]) == Ss256Link - IuecLink + 1);

std::wstring notice(int id)
{
    const auto resource = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    const char* p = static_cast<const char*>(LockResource(LoadResource(nullptr, resource)));
    const int size = static_cast<int>(SizeofResource(nullptr, resource));
    const int count = MultiByteToWideChar(CP_UTF8, 0, p, size, nullptr, 0);
    std::wstring raw(count, L'\0'), out;
    MultiByteToWideChar(CP_UTF8, 0, p, size, raw.data(), count);
    for (wchar_t c : raw) {
        if (c == L'\r') continue;
        if (c == L'\n') out += L'\r';
        out += c;
    }
    return out;
}

LRESULT CALLBACK buttonProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR)
{
    if (msg == WM_MOUSEMOVE && !GetPropW(hwnd, L"SS256.hover")) {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&track);
        SetPropW(hwnd, L"SS256.hover", reinterpret_cast<HANDLE>(1));
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (msg == WM_MOUSELEAVE || msg == WM_NCDESTROY) {
        RemovePropW(hwnd, L"SS256.hover");
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (msg == WM_SETCURSOR && IsWindowEnabled(hwnd)) {
        SetCursor(LoadCursor(nullptr, IDC_HAND));
        return TRUE;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

// Keep native radio selection, keyboard semantics and accessibility while
// matching the application's two palettes.
LRESULT CALLBACK radioProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data)
{
    const auto& app = *reinterpret_cast<const App*>(data);
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT || msg == WM_PRINTCLIENT) {
        PAINTSTRUCT ps{};
        HDC dc = msg == WM_PAINT ? BeginPaint(hwnd, &ps) : reinterpret_cast<HDC>(wp);
        app.paintRadio(hwnd, dc);
        if (msg == WM_PAINT) EndPaint(hwnd, &ps);
        return 0;
    }
    const LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
    if (msg == BM_SETCHECK || msg == WM_SETFOCUS || msg == WM_KILLFOCUS ||
        msg == WM_ENABLE || msg == WM_LBUTTONUP || msg == WM_KEYUP)
        InvalidateRect(hwnd, nullptr, FALSE);
    return result;
}

void displayLicense(HWND target, bool original)
{
    const std::wstring body = original
        ? std::wstring(L"CSHA256\r\nCopyright (c) 2014-2018 The Bitcoin Core developers\r\n"
                       L"Copyright (c) 2018-2021 The SorachanCoin Developers\r\n") + notice(102)
        : notice(101);
    SetWindowTextW(target, body.c_str());
    SendMessageW(target, EM_SETSEL, 0, 0);
    SendMessageW(target, EM_SCROLLCARET, 0, 0);
}

void move(HWND window, int x, int y, int w, int h, int dpi)
{
    auto px = [dpi](int n) { return MulDiv(n, dpi, 96); };
    SetWindowPos(window, nullptr, px(x), px(y), px(x + w) - px(x), px(y + h) - px(y),
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
}

bool copyUnicode(HWND owner, const wchar_t* text)
{
    const size_t n = (std::wcslen(text) + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, n);
    if (!mem) return false;
    void* buffer = GlobalLock(mem);
    if (!buffer) { GlobalFree(mem); return false; }
    std::memcpy(buffer, text, n);
    GlobalUnlock(mem);
    bool sent = false;
    if (OpenClipboard(owner)) {
        sent = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, mem);
        CloseClipboard();
    }
    if (!sent) GlobalFree(mem);
    return sent;
}
} // namespace

unsigned __stdcall Job::run(void* data)
{
    auto& job = *static_cast<Job*>(data);
    if (!job.sample) {
        job.error = ss256::hashFile(job.path.c_str(), job.progress, job.result, job.mode);
        return 0;
    }
    job.progress.total = job.sample->size;
    try {
        const auto update = [&](const ss256::SampleStats& current) {
            std::lock_guard<std::mutex> guard(job.statsMutex);
            job.latest = current;
            job.progress.done = current.size;
            return !job.progress.cancel.load();
        };
        switch (ss256::generate(*job.sample, job.mode, job.result, update)) {
        case ss256::SampleResult::Success: job.error = ERROR_SUCCESS; break;
        case ss256::SampleResult::InvalidInput: job.error = ERROR_INVALID_DATA; break;
        case ss256::SampleResult::NoMemory: job.error = ERROR_NOT_ENOUGH_MEMORY; break;
        case ss256::SampleResult::Cancelled: job.error = ERROR_CANCELLED; break;
        case ss256::SampleResult::Mismatch: job.error = ss256::digestMismatch; break;
        }
    } catch (const std::bad_alloc&) {
        job.error = ERROR_NOT_ENOUGH_MEMORY;
    }
    return 0;
}

unsigned __stdcall Job::run2(void* data)
{
    auto& job = *static_cast<Job*>(data);
    if (!job.sample) {
        job.error = ss256::hashFile(job.path.c_str(), job.progress, job.result, job.mode);
        return 0;
    }
    job.progress.total = job.sample->size;
    try {
        const auto update = [&](const ss256::SampleStats& current) {
            std::lock_guard<std::mutex> guard(job.statsMutex);
            job.latest = current;
            job.progress.done = current.size;
            return !job.progress.cancel.load();
            };
        switch (ss256::generate2(*job.sample, job.mode, job.result, update)) {
        case ss256::SampleResult::Success: job.error = ERROR_SUCCESS; break;
        case ss256::SampleResult::InvalidInput: job.error = ERROR_INVALID_DATA; break;
        case ss256::SampleResult::NoMemory: job.error = ERROR_NOT_ENOUGH_MEMORY; break;
        case ss256::SampleResult::Cancelled: job.error = ERROR_CANCELLED; break;
        case ss256::SampleResult::Mismatch: job.error = ss256::digestMismatch; break;
        }
    }
    catch (const std::bad_alloc&) {
        job.error = ERROR_NOT_ENOUGH_MEMORY;
    }
    return 0;
}

void App::create()
{
    dpi = static_cast<int>(GetDpiForWindow(window));
    japanese = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE;
    const auto instance = GetModuleHandleW(nullptr);
    for (int i = 0; i < Count; ++i) {
        DWORD style = WS_CHILD | WS_TABSTOP;
        const bool radio = isRadio(i);
        if (i == TextTab || i == StandardRadio || i == GenerateTab || i == RandomRadio || i == Seed) style |= WS_GROUP;
        if (radio) style |= BS_AUTORADIOBUTTON;
        else if (isButton(i)) style |= BS_OWNERDRAW;
        else if (i == Editor || i == Notices) style |= ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN;
        else style |= ES_AUTOHSCROLL;
        if (i == Path || i == Output || i == Notices) style |= ES_READONLY;
        if (i == Notices) style |= WS_VSCROLL;
        controls[i] = CreateWindowExW(0, (isButton(i) || radio) ? L"BUTTON" : L"EDIT", L"", style,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(100 + i)), instance, nullptr);
        if (!controls[i]) throw std::bad_alloc();
        if (isButton(i) || radio) SetWindowSubclass(controls[i], buttonProc, 1, 0);
        if (radio) SetWindowSubclass(controls[i], radioProc, 2, reinterpret_cast<DWORD_PTR>(this));
    }
    // Keep the two generator tabs adjacent for keyboard navigation.
    SetWindowPos(controls[Generate2Tab], controls[GenerateTab], 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SendMessageW(controls[Editor], EM_SETLIMITTEXT, limit, 0);
    // Reserve an extra character so a truncated paste cannot become a valid prefix.
    for (auto input : {Length, Seed, Pattern})
        SendMessageW(controls[input], EM_SETLIMITTEXT, limit + 1, 0);
    SetWindowTextW(controls[Length], L"4096");
    SetWindowTextW(controls[Seed], L"12345678");
    SetWindowTextW(controls[Pattern], L"00 FF");
    for (int i = IuecLink; i <= Ss256Link; ++i)
        SetWindowTextW(controls[i], sites[i - IuecLink].label);
    setColors();
    setFonts();
    layout();
    refresh();
    DragAcceptFiles(window, TRUE);
}

void App::layout()
{
    auto place = [&](Control id, int x, int y, int w, int h) { move(controls[id], x, y, w, h, dpi); };
    const int linkX = (width - 328) / 2;
    place(IuecLink, linkX, 21, 82, 38);
    place(SoraLink, linkX + 90, 21, 82, 38);
    place(Ss256Link, linkX + 180, 21, 88, 38);
    const int generateX = 23 + 2 * inputTabWidth();
    place(TextTab, 23, 76, inputTabWidth(), 40);
    place(FileTab, 23 + inputTabWidth(), 76, inputTabWidth(), 40);
    place(GenerateTab, generateX, 76, generateTabWidth(), 40);
    place(Generate2Tab, generateX + generateTabWidth(), 76, generate2TabWidth(), 40);
    place(Theme, width - 287, 21, 94, 38);
    place(Language, width - 185, 21, 84, 38);
    place(Info, width - 93, 21, 73, 38);
    place(StandardRadio, 152, panelTop + 8, 138, 32);
    place(IntermediateRadio, 302, panelTop + 8, 262, 32);
    place(Clear, width - 125, inputTop - 40, 86, 30);
    const int center = (inputTop + height - 230) / 2;
    if (compactFile()) {
        place(Browse, width - 246, center - 19, 188, 38);
        place(Path, 58, center - 11, width - 322, 25);
    } else {
        place(Browse, (width - 188) / 2, center + 3, 188, 38);
        place(Path, 58, center - 35, width - 116, 25);
    }
    place(Editor, 51, inputTop + 13, width - 102, height - inputTop - 254);
    place(Output, 50, height - 143, width - 100, 27);
    place(Copy, width - 342, height - 70, 142, 48);
    place(Run, width - 188, height - 72, 168, 52);
    place(Length, 119, 291, 119, 22);
    place(RandomRadio, 259, 284, 113, 32);
    place(FillRadio, 374, 284, 119, 32);
    place(Seed, 616, 291, width - 616 - 147, 22);
    place(Pattern, 616, 291, width - 616 - 51, 22);
    place(Reseed, width - 128, 283, 89, 34);
    place(SourceNotices, width - 240, 143, 200, 33);
    place(Notices, 54, 196, width - 108, height - 249);
    InvalidateRect(window, nullptr, FALSE);
}

void App::refresh()
{
    const wchar_t* captions[] = {
        tr(L"文字列", L"Text"), tr(L"ファイル", L"File"),
        dark ? tr(L"ライト", L"Light") : tr(L"ダーク", L"Dark"),
        tr(L"English", L"日本語"), about ? tr(L"戻る", L"Back") : tr(L"情報", L"Info"),
        tr(L"クリア", L"Clear"), tr(L"ファイルを選択", L"Choose file"),
        copied ? tr(L"コピー済み", L"Copied") : tr(L"結果をコピー", L"Copy hash"),
        busy() ? tr(L"キャンセル", L"Cancel") :
            generated() ? tr(L"生成して計算", L"Generate") :
            tab == FileTab && job.path.empty() ? tr(L"ファイルを開く", L"Open file") :
            tab == FileTab ? tr(L"再計算", L"Recalculate") : tr(L"計算開始", L"Calculate")
    };
    for (int i = 0; i < Editor; ++i) SetWindowTextW(controls[i], captions[i]);
    SetWindowTextW(controls[GenerateTab], tr(L"生成", L"Generate"));
    SetWindowTextW(controls[Generate2Tab], tr(L"SHA-256に浮かぶ刻印 検出", L"SHA-256 Imprint detector"));
    SetWindowTextW(controls[RandomRadio], tr(L"乱数", L"Random"));
    SetWindowTextW(controls[FillRadio], tr(L"指定値", L"Fill pattern"));
    SetWindowTextW(controls[Reseed], tr(L"新シード", L"New seed"));
    SetWindowTextW(controls[SourceNotices], sourceNotices ?
        tr(L"MIT ライセンスに戻る", L"Back to MIT License") : tr(L"移植元の著作権表示", L"Upstream notices"));
    CheckRadioButton(window, 100 + RandomRadio, 100 + FillRadio, 100 + (random ? RandomRadio : FillRadio));
    SetWindowTextW(controls[StandardRadio], tr(L"通常投入", L"Normal input"));
    SetWindowTextW(controls[IntermediateRadio], tr(L"中間状態を利用した投入", L"Input using intermediate state"));
    CheckRadioButton(window, 100 + StandardRadio, 100 + IntermediateRadio,
                     100 + (intermediate() ? IntermediateRadio : StandardRadio));
    SetWindowTextW(window, tr(L"SS256  -  SHA-256 研究用解析ツール: SORA PQC/PAIQ Blockchain project", L"SS256  -  SHA-256 Research Analysis Tool: SORA PQC/PAIQ Blockchain project"));
    for (int i = 0; i < Count; ++i) {
        bool visible = i <= Info || isGeneratorTab(i) || isSiteLink(i) || !about;
        if (i == Editor) visible &= tab == TextTab;
        if (i == Clear) visible &= !generated();
        if (i == Browse) visible &= tab == FileTab;
        if (i == Path) visible &= tab == FileTab && !job.path.empty();
        if (i == Output) visible &= success();
        if (i == Notices || i == SourceNotices) visible = about;
        if (i >= Length && i <= Reseed) visible &= generated();
        if (i == Seed || i == Reseed) visible &= random;
        if (i == Pattern) visible &= !random;
        bool enabled = !busy() || i == Theme || i == Language || i == Run || i == Path || isSiteLink(i);
        if (i == Copy) enabled &= success();
        if (i == Clear && tab == FileTab) enabled &= !job.path.empty();
        if (i == Run && busy()) enabled &= !job.progress.cancel;
        EnableWindow(controls[i], enabled);
        ShowWindow(controls[i], visible ? SW_SHOWNA : SW_HIDE);
    }
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void App::reset()
{
    copied = copyError = false;
    state = State::Ready;
    error = 0;
    bytes = elapsed = 0;
    stats = {};
    SetWindowTextW(controls[Output], L"");
    refresh();
}

void App::selectFile(std::wstring path)
{
    if (busy() || path.empty()) return;
    tab = FileTab;
    about = false;
    job.path = std::move(path);
    SetWindowTextW(controls[Path], job.path.c_str());
    start();
    const auto end = static_cast<WPARAM>(job.path.size());
    SendMessageW(controls[Path], EM_SETSEL, end, static_cast<LPARAM>(end));
    SendMessageW(controls[Path], EM_SCROLLCARET, 0, 0);
}

DWORD App::readSettings()
{
    auto read = [&](Control id) {
        const int n = GetWindowTextLengthW(controls[id]);
        if (n > static_cast<int>(limit)) return std::wstring{};
        std::wstring value(n + 1, L'\0');
        if (GetWindowTextW(controls[id], value.data(), n + 1) != n) return std::wstring{};
        value.resize(n);
        return value;
    };
    ss256::SampleSpec spec;
    if (tab == Generate2Tab) spec.storage = ss256::SampleStorage::StreamIntermediate;
    if (!ss256::parseLength(read(Length), spec.size)) return invalidSize;
    if (random) {
        if (!ss256::parseSeed(read(Seed), spec.seed)) return invalidSeed;
    } else {
        spec.kind = ss256::SampleKind::Fill;
        if (!ss256::parsePattern(read(Pattern), spec.pattern)) return invalidPattern;
    }
    job.sample = std::move(spec);
    return ERROR_SUCCESS;
}

void App::start()
{
    reset();
    started = GetTickCount64();
    if (tab == TextTab) {
        if (truncated) { complete(ERROR_BUFFER_OVERFLOW, {}); return; }
        const int size = GetWindowTextLengthW(controls[Editor]);
        std::wstring text(size + 1, L'\0');
        int n = GetWindowTextW(controls[Editor], text.data(), size + 1);
        if (n != size) { complete(ERROR_INVALID_DATA, {}); return; }
        text.resize(n);
        ss256::Digest result{};
        const DWORD status = ss256::hashText(text, job.mode, result, bytes);
        complete(status, result);
        return;
    }
    job.sample.reset();
    if (generated()) {
        const auto status = readSettings();
        if (status != ERROR_SUCCESS) { complete(status, {}); return; }
        job.latest = {};
    }
    job.progress.cancel = false;
    job.progress.done = job.progress.total = 0;
    if (!SetTimer(window, pollTimer, 50, nullptr)) {
        complete(ERROR_NOT_ENOUGH_MEMORY, {});
        return;
    }
    if(tab == Generate2Tab)
        job.thread = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, Job::run2, &job, 0, nullptr));
    else
        job.thread = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, Job::run, &job, 0, nullptr));
    if (!job.thread) {
        KillTimer(window, pollTimer);
        complete(ERROR_NOT_ENOUGH_MEMORY, {});
        return;
    }
    state = State::Working;
    refresh();
    SetFocus(controls[Run]);
}

void App::poll()
{
    if (!busy()) return;
    if (WaitForSingleObject(job.thread, 0) != WAIT_OBJECT_0) {
        elapsed = GetTickCount64() - started;
        if (generated()) {
            std::lock_guard<std::mutex> guard(job.statsMutex);
            stats = job.latest;
            InvalidateRect(window, nullptr, FALSE);
            return;
        }
        RECT footer{0, px(height - 94), px(width - 348), px(height)};
        InvalidateRect(window, &footer, FALSE);
        return;
    }
    // The final result is read only after the worker has exited.
    CloseHandle(job.thread);
    job.thread = nullptr;
    KillTimer(window, pollTimer);
    if (closing) { DestroyWindow(window); return; }
    bytes = job.progress.done;
    if (generated() && !job.progress.cancel && !job.error) stats = job.latest;
    else stats = {};
    complete(job.progress.cancel ? ERROR_CANCELLED : job.error, job.result);
    if (job.progress.cancel && GetForegroundWindow() == window) SetFocus(controls[Run]);
}

void App::cancel()
{
    if (busy()) {
        job.progress.cancel = true;
        CancelSynchronousIo(job.thread);
        refresh();
    }
}

void App::complete(DWORD status, const ss256::Digest& result)
{
    elapsed = GetTickCount64() - started;
    error = status;
    state = status == ERROR_CANCELLED ? State::Cancelled : status ? State::Failed : State::Success;
    if (success()) {
        const auto hash = ss256::hex(result);
        SetWindowTextW(controls[Output], std::wstring(hash.begin(), hash.end()).c_str());
    }
    refresh();
}

void App::copy()
{
    if (!success()) return;
    wchar_t value[65]{};
    copied = GetWindowTextW(controls[Output], value, 65) == 64 && copyUnicode(window, value);
    copyError = !copied;
    SetTimer(window, copyTimer, 2000, nullptr);
    refresh();
}

void App::command(Control id)
{
    if (isSiteLink(id)) {
        const auto& site = sites[id - IuecLink];
        const auto url = tr(site.japanese, site.english);
        const auto status = ShellExecuteW(window, L"open", url, nullptr, nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(status) <= 32) {
            std::wstring message = tr(L"リンクを開けませんでした。", L"Could not open this link.");
            message += L"\r\n\r\n";
            message += url;
            MessageBoxW(window, message.c_str(), L"SS256", MB_OK | MB_ICONWARNING);
        }
        return;
    }
    if (busy() && id != Run && id != Theme && id != Language) return;
    if (about && id > Info && !isGeneratorTab(id) && id != SourceNotices) return;
    switch (id) {
    case RandomRadio:
    case FillRadio:
        if (random != (id == RandomRadio)) { random = id == RandomRadio; reset(); }
        break;
    case Reseed: {
        LARGE_INTEGER tick{};
        QueryPerformanceCounter(&tick);
        const uint32_t seed = tick.LowPart ^ GetTickCount();
        wchar_t value[9]{};
        std::swprintf(value, 9, L"%08X", static_cast<unsigned>(seed ? seed : 1));
        SetWindowTextW(controls[Seed], value);
        reset();
        break;
    }
    case SourceNotices:
        if (!about) break;
        sourceNotices = !sourceNotices;
        displayLicense(controls[Notices], sourceNotices);
        refresh();
        break;
    case StandardRadio:
    case IntermediateRadio: {
        const auto selected = id == IntermediateRadio ? ss256::InputMode::Intermediate : ss256::InputMode::Normal;
        if (job.mode != selected) {
            job.mode = selected;
            reset();
        }
        break;
    }
    case TextTab:
    case FileTab:
    case GenerateTab:
    case Generate2Tab:
        about = false;
        if (tab != id) { tab = id; reset(); }
        else refresh();
        SetFocus(controls[generated() ? Length : tab == FileTab ? Browse : Editor]);
        break;
    case Theme:
        dark = !dark;
        setColors();
        refresh();
        break;
    case Language:
        japanese = !japanese;
        setFonts();
        refresh();
        break;
    case Info:
        sourceNotices = false;
        about = !about;
        if (about) displayLicense(controls[Notices], false);
        refresh();
        if (about) SetFocus(controls[Notices]);
        else SetFocus(controls[generated() ? Length : tab == FileTab ? Browse : Editor]);
        break;
    case Clear:
        if (tab == FileTab) {
            job.path.clear();
            SetWindowTextW(controls[Path], L"");
        } else {
            truncated = false;
            SetWindowTextW(controls[Editor], L"");
        }
        reset();
        SetFocus(controls[generated() ? Length : tab == FileTab ? Browse : Editor]);
        break;
    case Run:
        if (busy()) { cancel(); break; }
        if (tab != FileTab || !job.path.empty()) { start(); break; }
        [[fallthrough]];
    case Browse: {
        std::wstring path(32768, L'\0');
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = window;
        dialog.lpstrFile = path.data();
        dialog.nMaxFile = static_cast<DWORD>(path.size());
        dialog.lpstrFilter = tr(L"すべてのファイル\0*.*\0", L"All files\0*.*\0");
        dialog.lpstrTitle = tr(L"ファイルを選択", L"Choose a file");
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER |
                       OFN_NOCHANGEDIR | OFN_HIDEREADONLY | OFN_DONTADDTORECENT;
        if (GetOpenFileNameW(&dialog)) {
            path.resize(std::wcslen(path.c_str()));
            selectFile(std::move(path));
        } else if (CommDlgExtendedError()) {
            reset();
            complete(ERROR_INVALID_NAME, {});
        }
        break;
    }
    case Copy: copy(); break;
    default: break;
    }
}

LRESULT App::handle(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        create();
        return 0;
    case WM_COMMAND: {
        const int id = LOWORD(wp) - 100;
        const WORD code = HIWORD(wp);
        if (code == BN_CLICKED && (isButton(id) || isRadio(id)))
            command(static_cast<Control>(id));
        if ((id == Length || id == Seed || id == Pattern) && generated() && !busy() &&
            code == EN_CHANGE && state != State::Ready) reset();
        if (id == Editor && tab == TextTab) {
            if (code == EN_CHANGE) {
                if (!GetWindowTextLengthW(controls[Editor])) truncated = false;
                if (state != State::Ready && !truncated) reset();
            }
            if (code == EN_MAXTEXT || code == EN_ERRSPACE) {
                truncated = true;
                reset();
                complete(ERROR_BUFFER_OVERFLOW, {});
            }
        }
        if (id >= Editor && (code == EN_SETFOCUS || code == EN_KILLFOCUS))
            InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    case WM_DROPFILES: {
        HDROP drop = reinterpret_cast<HDROP>(wp);
        if (!busy() && !about) {
            if (DragQueryFileW(drop, 0xffffffff, nullptr, 0) == 1) {
                const UINT len = DragQueryFileW(drop, 0, nullptr, 0);
                std::wstring path(len + 1, L'\0');
                path.resize(DragQueryFileW(drop, 0, path.data(), len + 1));
                selectFile(std::move(path));
            } else {
                MessageBoxW(window, tr(L"ファイルを 1 つだけ指定してください。", L"Drop one file at a time."),
                            L"SS256", MB_OK | MB_ICONINFORMATION);
            }
        }
        DragFinish(drop);
        return 0;
    }
    case WM_TIMER:
        if (wp == pollTimer) poll();
        if (wp == copyTimer) {
            KillTimer(window, copyTimer);
            copied = copyError = false;
            refresh();
        }
        return 0;
    case WM_SETFOCUS:
        if (controls[Editor]) SetFocus(controls[about ? Info : busy() ? Run : generated() ? Length : tab == FileTab ? Browse : Editor]);
        return 0;
    case WM_DPICHANGED: {
        dpi = HIWORD(wp);
        auto* rect = reinterpret_cast<RECT*>(lp);
        SetWindowPos(window, nullptr, rect->left, rect->top, rect->right - rect->left,
                     rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE);
        setFonts();
        layout();
        refresh();
        return 0;
    }
    case WM_GETMINMAXINFO: {
        RECT r{0, 0, px(minWidth), px(minHeight)};
        AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
        reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = {r.right - r.left, r.bottom - r.top};
        return 0;
    }
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED && controls[Editor]) {
            width = MulDiv(LOWORD(lp), 96, dpi);
            height = MulDiv(HIWORD(lp), 96, dpi);
            layout();
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(window, &ps);
        paint(dc);
        EndPaint(window, &ps);
        return 0;
    }
    case WM_DRAWITEM:
        paintButton(*reinterpret_cast<const DRAWITEMSTRUCT*>(lp));
        return TRUE;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: {
        const HDC dc = reinterpret_cast<HDC>(wp);
        SetBkColor(dc, colors.field);
        SetTextColor(dc, reinterpret_cast<HWND>(lp) == controls[Output] ? colors.accent : colors.fg);
        return reinterpret_cast<LRESULT>(fieldBrush);
    }
    case WM_CLOSE:
        if (busy()) { closing = true; cancel(); }
        else DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        DragAcceptFiles(window, FALSE);
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window, msg, wp, lp);
    }
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        app->window = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (!app) return DefWindowProcW(hwnd, msg, wp, lp);
    try {
        return app->handle(msg, wp, lp);
    } catch (const std::bad_alloc&) {
        MessageBoxW(hwnd, app->tr(L"メモリが不足しています。", L"Out of memory."), L"SS256", MB_ICONERROR);
        if (msg == WM_CREATE) return -1;
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
        return 0;
    }
}

bool shortcut(App& app, const MSG& msg)
{
    if (msg.message != WM_KEYDOWN) return false;
    const bool ctrl = GetKeyState(VK_CONTROL) < 0;
    const int id = GetDlgCtrlID(msg.hwnd) - 100;
    const bool atRadio = isRadio(id);
    if (atRadio && (msg.wParam == VK_LEFT || msg.wParam == VK_RIGHT ||
                    msg.wParam == VK_UP || msg.wParam == VK_DOWN)) {
        const bool kind = id == RandomRadio || id == FillRadio;
        HWND next = kind ? app[app.random ? FillRadio : RandomRadio] :
                           app[app.intermediate() ? StandardRadio : IntermediateRadio];
        SetFocus(next);
        SendMessageW(next, BM_CLICK, 0, 0);
    } else if (msg.wParam == VK_TAB) {
        HWND next = GetNextDlgTabItem(app.window, msg.hwnd, GetKeyState(VK_SHIFT) < 0);
        if (next) SetFocus(next);
    } else if (msg.wParam == VK_ESCAPE) {
        if (app.about) app.command(app.sourceNotices ? SourceNotices : Info);
        else app.cancel();
    } else if (ctrl && msg.wParam == 'A' && !atRadio && !isButton(id)) {
        SendMessageW(msg.hwnd, EM_SETSEL, 0, -1);
    } else if (ctrl && msg.wParam == 'O' && !app.about && !app.busy()) {
        app.command(Browse);
    } else if ((ctrl || id == Length || id == Seed || id == Pattern) && msg.wParam == VK_RETURN && !app.busy() && !app.about) {
        app.command(Run);
    } else if (msg.wParam == VK_RETURN && (atRadio || isButton(id))) {
        SendMessageW(msg.hwnd, BM_CLICK, 0, 0);
    } else return false;
    return true;
}
} // namespace ui

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show)
{
    using namespace ui;
    Gdiplus::GdiplusStartupInput gdiplus;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &gdiplus, nullptr) != Gdiplus::Ok) return 1;
    INITCOMMONCONTROLSEX init{sizeof(init), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&init);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = instance;
    wc.lpszClassName = className;
    wc.lpfnWndProc = windowProc;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIcon(instance, MAKEINTRESOURCE(1));
    wc.hIconSm = static_cast<HICON>(LoadImage(instance, MAKEINTRESOURCE(1), IMAGE_ICON, 16, 16, LR_SHARED));
    if (!RegisterClassExW(&wc)) { Gdiplus::GdiplusShutdown(token); return 1; }

    App app;
    app.dpi = static_cast<int>(GetDpiForSystem());
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    RECT rect{0, 0, app.px(app.width), app.px(app.height)};
    AdjustWindowRectExForDpi(&rect, WS_OVERLAPPEDWINDOW, FALSE, 0, app.dpi);
    const int w = std::min<int>(rect.right - rect.left, work.right - work.left);
    const int h = std::min<int>(rect.bottom - rect.top, work.bottom - work.top);
    HWND window = CreateWindowExW(0, className, L"SS256", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        work.left + (work.right - work.left - w) / 2, work.top + (work.bottom - work.top - h) / 2,
        w, h, nullptr, nullptr, instance, &app);
    if (window) {
        ShowWindow(window, show);
        UpdateWindow(window);
        SetFocus(app[Editor]);
        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (shortcut(app, msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (app.busy()) {
        app.job.progress.cancel = true;
        CancelSynchronousIo(app.job.thread);
        WaitForSingleObject(app.job.thread, INFINITE);
        CloseHandle(app.job.thread);
    }
    app.releaseGraphics();
    Gdiplus::GdiplusShutdown(token);
    return window ? 0 : 1;
}
