// SPDX-License-Identifier: MIT
#pragma once

#include "input.h"
#include "sample.h"
#include <mutex>
#include <array>
#include <string>

namespace ui {
constexpr wchar_t className[] = L"IUEC.SS256";
constexpr DWORD invalidSize = 0x20000002, invalidSeed = 0x20000003, invalidPattern = 0x20000004;
constexpr int minWidth = 854, minHeight = 626;
constexpr int statusTop = 132, panelTop = 226, inputTop = 318;
constexpr wchar_t purposeJa[] = L"本ソフトウェアは実験目的であり、量子コンピュータ グローバーのアルゴリズム対策の研究目的として開発されました。";
constexpr wchar_t purposeEn[] = L"This experimental software was developed to research countermeasures against Grover’s algorithm on quantum computers.";
enum Control { TextTab, FileTab, Theme, Language, Info, Clear, Browse, Copy, Run,
               Editor, Path, Output, Notices, StandardRadio, IntermediateRadio,
               GenerateTab, Length, RandomRadio, FillRadio, Seed, Pattern, Reseed,
               SourceNotices, IuecLink, SoraLink, Ss256Link, Generate2Tab, Count };
inline bool isGeneratorTab(int i) { return i == GenerateTab || i == Generate2Tab; }
inline bool isImprintTab(int i) { return i == Generate2Tab; }
inline bool isSiteLink(int i) { return i >= IuecLink && i <= Ss256Link; }
inline bool isRadio(int i)
{
    return i == StandardRadio || i == IntermediateRadio || i == RandomRadio || i == FillRadio;
}
inline bool isButton(int i)
{
    return (i >= 0 && i < Editor) || isGeneratorTab(i) || i == Reseed || i == SourceNotices || isSiteLink(i);
}
enum class State { Ready, Working, Success, Cancelled, Failed };
enum class Icon { None, Text, File, Folder, Sun, Moon, Info, Erase, Copy, Play, Stop, Check, Back, External };
enum Font { Normal, Bold, Small, Large, Title, Mono, Body, Japanese, LicenseFont, FontCount };

struct Palette {
    COLORREF background, panel, field, edge, segment, hover, fg, muted, faint;
    COLORREF accent, primary, pressed, success, goodFill, error, badFill, infoFill;
};

struct Job {
    std::wstring path;
    ss256::InputMode mode = ss256::InputMode::Normal;
    ss256::FileProgress progress;
    ss256::Digest result{};
    std::optional<ss256::SampleSpec> sample;
    std::mutex statsMutex;
    ss256::SampleStats latest{};
    DWORD error = ERROR_SUCCESS;
    HANDLE thread = nullptr;
    static unsigned __stdcall run(void* data);
    static unsigned __stdcall run2(void* data);
};

struct App {
    HWND window{};
    std::array<HWND, Count> controls{};
    std::array<HFONT, FontCount> fonts{};
    HBRUSH fieldBrush{};
    HICON logo{};
    int dpi = 96, width = 980, height = 734;
    Control tab = TextTab;
    bool japanese = true, dark = true, about = false, sourceNotices = false;
    bool random = true;
    ss256::SampleStats stats{};
    bool closing = false, copied = false, copyError = false, truncated = false;
    State state = State::Ready;
    Job job;
    DWORD error = ERROR_SUCCESS;
    uint64_t bytes = 0;
    ULONGLONG started = 0, elapsed = 0;
    Palette colors{};

    const wchar_t* tr(const wchar_t* ja, const wchar_t* en) const { return japanese ? ja : en; }
    int px(int x) const { return MulDiv(x, dpi, 96); }
    bool generated() const { return isGeneratorTab(tab); }
    bool imprinted() const { return isImprintTab(tab); }
    bool compactTabs() const { return width < 924; }
    int inputTabWidth() const { return compactTabs() ? 69 : 94; }
    int generateTabWidth() const { return compactTabs() ? 88 : 94; }
    int generate2TabWidth() const { return compactTabs() ? 220 : 224; }
    int tabStripWidth() const { return 6 + 2 * inputTabWidth() + generateTabWidth() + generate2TabWidth(); }
    bool compactFile() const { return height < 650; }
    bool busy() const { return job.thread != nullptr; }
    bool intermediate() const { return job.mode == ss256::InputMode::Intermediate; }
    bool success() const { return state == State::Success; }
    HWND operator[](Control id) const { return controls[id]; }
    void create();
    void layout();
    void refresh();
    void reset();
    void command(Control id);
    void selectFile(std::wstring path);
    DWORD readSettings();
    void start();
    void poll();
    void cancel();
    void complete(DWORD status, const ss256::Digest& result);
    void copy();
    void setColors();
    void setFonts();
    void releaseGraphics();
    void paint(HDC dc) const;
    void paintRadio(HWND radio, HDC dc) const;
    void paintButton(const DRAWITEMSTRUCT& item) const;
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);
};
} // namespace ui
