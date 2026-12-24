// SPDX-License-Identifier: MIT
#include "app.h"
#include <objidl.h>
#include <gdiplus.h>
#include <dwmapi.h>

#include <algorithm>
#include <cmath>
#include <cwchar>

namespace ui {
namespace {
constexpr Palette night{
    0x201710, 0x33251c, 0x291d15, 0x564334, 0x514032, 0x453529, 0xfff6ef, 0xdcc4ac, 0xac927a,
    0xffc366, 0xce6220, 0xad5017, 0xb9dd47, 0x392f1e, 0x8a88ff, 0x322338, 0x42321b
};
constexpr Palette day{
    0xfbf6f2, 0xffffff, 0xfefbf8, 0xe1d2c5, 0xf3e9df, 0xffefe1, 0x362719, 0x7f634b, 0x998570,
    0xb4660a, 0xc85b19, 0x9b4816, 0x5a7500, 0xf4fbeb, 0x3930b5, 0xf0f0ff, 0xfff5eb
};
constexpr COLORREF white = RGB(255,255,255);

Gdiplus::Color color(COLORREF c)
{
    return Gdiplus::Color(GetRValue(c), GetGValue(c), GetBValue(c));
}

// Paint into a compatible bitmap, keeping the native EDIT controls separate.
class Buffer {
    HDC dest;
    HBITMAP bitmap;
    HGDIOBJ old;
    int w, h;
public:
    HDC dc;
    Buffer(HDC target, int width, int height, COLORREF bg)
        : dest(target), w(width), h(height), dc(CreateCompatibleDC(target))
    {
        bitmap = CreateCompatibleBitmap(dest, w, h);
        old = SelectObject(dc, bitmap);
        RECT rect{0, 0, w, h};
        SetDCBrushColor(dc, bg);
        FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        SetBkMode(dc, TRANSPARENT);
    }
    ~Buffer()
    {
        BitBlt(dest, 0, 0, w, h, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old);
        DeleteObject(bitmap);
        DeleteDC(dc);
    }
};

struct Painter {
    const App& app;
    HDC dc;
    int px(int n) const { return app.px(n); }

    void text(int x, int y, int w, int h, const std::wstring& str, Font font, COLORREF ink,
              UINT align = DT_LEFT) const
    {
        RECT r{px(x), px(y), px(x + w), px(y + h)};
        auto old = SelectObject(dc, app.fonts[font]);
        SetTextColor(dc, ink);
        DrawTextW(dc, str.c_str(), static_cast<int>(str.size()), &r,
                  align | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(dc, old);
    }

    void box(int x, int y, int w, int h, int radius, COLORREF fill,
             COLORREF line = CLR_INVALID, int weight = 1) const
    {
        if (w < 1 || h < 1) return;
        using namespace Gdiplus;
        Graphics g(dc);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        const float stroke = static_cast<float>(std::max(1, px(weight)));
        const float inset = line == CLR_INVALID ? 0.5f : (stroke + 1) * 0.5f;
        const float left = px(x) + inset, top = px(y) + inset;
        const float right = px(x + w) - inset, bottom = px(y + h) - inset;
        const float d = std::min<float>((float)px(radius * 2), std::min(right - left, bottom - top));
        GraphicsPath path;
        if (d > 0) {
            path.AddArc(left, top, d, d, 180, 90);
            path.AddArc(right - d, top, d, d, 270, 90);
            path.AddArc(right - d, bottom - d, d, d, 0, 90);
            path.AddArc(left, bottom - d, d, d, 90, 90);
            path.CloseFigure();
        } else {
            path.AddRectangle(RectF(left, top, static_cast<float>(px(w)), static_cast<float>(px(h))));
        }
        SolidBrush brush(color(fill));
        g.FillPath(&brush, &path);
        if (line != CLR_INVALID) {
            Pen pen(color(line), stroke);
            g.DrawPath(&pen, &path);
        }
    }

    void icon(Icon id, int x, int y, int size, COLORREF ink) const
    {
        using namespace Gdiplus;
        Graphics g(dc);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.TranslateTransform(static_cast<float>(px(x)), static_cast<float>(px(y)));
        const auto scale = px(size) / 20.f;
        g.ScaleTransform(scale, scale);
        Pen pen(color(ink), 1.7f);
        pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
        pen.SetLineJoin(LineJoinRound);
        SolidBrush brush(color(ink));
        auto line = [&](int a, int b, int c, int d){ g.DrawLine(&pen, a, b, c, d); };
        switch (id) {
        case Icon::Text:
            line(3, 4, 17, 4); line(3, 4, 3, 7); line(17, 4, 17, 7);
            line(10, 4, 10, 17); line(7, 17, 13, 17); break;
        case Icon::File: {
            Point pts[]{{4,2},{12,2},{16,6},{16,18},{4,18},{4,2}};
            g.DrawLines(&pen, pts, 6);
            line(11,2,11,7); line(11,7,16,7); line(7,11,13,11); line(7,14,11,14); break;
        }
        case Icon::Folder: {
            Point pts[]{{2,5},{8,5},{10,7},{18,7},{18,16},{2,16},{2,5}};
            g.DrawLines(&pen, pts, 7); line(2,9,18,9); break;
        }
        case Icon::Sun:
            g.DrawEllipse(&pen, 6,6,8,8);
            for (int i = 0; i < 8; ++i) {
                float c = std::cos(i * 0.78539816f), s = std::sin(i * 0.78539816f);
                g.DrawLine(&pen, 10 + c * 7, 10 + s * 7, 10 + c * 9, 10 + s * 9);
            }
            break;
        case Icon::Moon:
            g.DrawBezier(&pen, 9,2, -3,5, 5,24, 18,13);
            g.DrawBezier(&pen, 9,2, 7,8, 11,14, 18,13); break;
        case Icon::Info:
            g.DrawEllipse(&pen,2,2,16,16); line(10,9,10,14);
            g.FillEllipse(&brush,9,5,2,2); break;
        case Icon::Erase: {
            Point pts[]{{2,10},{7,4},{18,4},{18,16},{7,16},{2,10}};
            g.DrawLines(&pen, pts, 6); line(9,8,13,12); line(13,8,9,12); break;
        }
        case Icon::Copy:
            g.DrawRectangle(&pen,7,7,10,11);
            line(3,13,3,3); line(3,3,12,3); break;
        case Icon::Play: {
            Point pts[]{{5,2},{18,10},{5,18}};
            g.FillPolygon(&brush,pts,3); break;
        }
        case Icon::Stop: g.FillRectangle(&brush,4,4,12,12); break;
        case Icon::Check: line(3,10,8,15); line(8,15,17,5); break;
        case Icon::Back: line(3,10,17,10); line(3,10,9,4); line(3,10,9,16); break;
        case Icon::External:
            line(4,16,16,4); line(6,4,16,4); line(16,4,16,14); break;
        case Icon::None: break;
        }
    }
};

void drawGenerator(const App& app, const Painter& p)
{
    const auto& c = app.colors;
    const auto& s = app.stats;
    const int w = app.width, h = app.height;
    const bool compact = h < 680;
    auto tr = [&](const wchar_t* ja, const wchar_t* en){ return app.tr(ja, en); };
    auto field = [&](Control id, int x, int width) {
        p.box(x, 282, width, 36, 7, c.field, GetFocus() == app[id] ? c.accent : c.edge);
    };

    p.text(40, 282, 68, 36, tr(L"バイト数", L"Bytes"), Normal, c.fg);
    field(Length, 109, 139);
    p.text(499, 282, 108, 36, app.random ? tr(L"シード (HEX)", L"Seed (HEX)")
                                         : tr(L"パターン (HEX)", L"Pattern (HEX)"), Normal, c.fg);
    field(app.random ? Seed : Pattern, 606, w - 606 - (app.random ? 137 : 41));
    p.box(40, 326, w - 80, 1, 0, c.edge);

    const int chartBottom = h - (compact ? 246 : 284);
    const int chartTop = 357;
    const int chartHeight = chartBottom - chartTop;
    const int left = 288, right = w - 42;
    const int area = chartBottom + 20 - 330;
    const auto bits = s.entropy();
    wchar_t metric[40] = L"—";
    if (bits) std::swprintf(metric, 40, L"%.4f", *bits);
    p.text(41, 330, 217, 27, tr(L"入力エントロピー", L"Input entropy"), Bold, c.muted);
    const int valueY = 355 + std::max(0, (area - 88) / 3);
    p.text(41, valueY, 103, 31, metric, Title, c.success);
    p.text(145, valueY + 4, 100, 27, L"bit/byte", Normal, c.muted);
    const int gaugeY = valueY + 36;
    p.box(42, gaugeY, 201, 7, 3, c.edge);
    if (bits) p.box(42, gaugeY, static_cast<int>(std::round(201 * *bits / 8)), 7, 3, c.success);
    if (area >= 100) {
        p.text(42, gaugeY + 9, 30, 21, L"0", Small, c.muted);
        p.text(206, gaugeY + 9, 37, 21, L"8", Small, c.muted, DT_RIGHT);
    }

    p.box(265, 338, 1, area - 10, 0, c.edge);
    p.text(left, 330, 278, 27, tr(L"バイト値の出現回数", L"Byte frequencies"), Bold, c.muted);
    const uint64_t peak = *std::max_element(s.counts.begin(), s.counts.end());
    if (peak) p.text(left + 255, 330, right - left - 255, 27,
                     std::wstring(tr(L"最大 ", L"Peak ")) + std::to_wstring(peak), Small, c.muted, DT_RIGHT);
    p.box(left, chartTop, right - left, chartHeight, 3, c.field);
    for (int j = 1; j <= 3; ++j)
        p.box(left, chartTop + j * chartHeight / 4, right - left, 1, 0, c.edge);
    // One column for each byte value. Scale the y-axis to the current peak.
    if (peak) {
        const auto oldColor = SetDCBrushColor(p.dc, c.accent);
        const int x0 = p.px(left), dx = p.px(right) - x0;
        for (int i = 0; i < 256; ++i) {
            if (!s.counts[i]) continue;
            const double ratio = static_cast<double>(s.counts[i]) / static_cast<double>(peak);
            const int bar = std::max(1, static_cast<int>(std::round(ratio * p.px(chartHeight))));
            RECT r{x0 + i * dx / 256, p.px(chartBottom) - bar,
                   x0 + (i + 1) * dx / 256 - (dx >= 768 ? 1 : 0), p.px(chartBottom)};
            FillRect(p.dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
        SetDCBrushColor(p.dc, oldColor);
    } else {
        p.text(left, chartTop, right - left, chartHeight,
               app.success() ? tr(L"空の入力", L"Empty input") : tr(L"生成待ち", L"Waiting for data"),
               Small, c.muted, DT_CENTER);
    }
    const wchar_t* marks[] = {L"00", L"40", L"80", L"C0", L"FF"};
    for (int i = 0; i <= 4; ++i)
        p.text(left + (right - left - 20) * i / 4, chartBottom, 20, 22, marks[i], Small, c.muted, DT_CENTER);

    if (!compact) {
        p.box(40, h - 256, w - 80, 1, 0, c.edge);
        p.text(41, h - 254, 212, 34, tr(L"先頭 16 バイト (HEX)", L"First 16 bytes (HEX)"), Small, c.muted);
        std::wstring preview;
        constexpr wchar_t digits[] = L"0123456789ABCDEF";
        for (size_t i = 0; i < s.first.size() && i < s.size; ++i) {
            if (i != 0) preview += L' ';
            preview += digits[s.first[i] >> 4];
            preview += digits[s.first[i] & 15];
        }
        p.text(270, h - 254, w - 310, 34, preview.empty() ? L"—" : preview, Mono, c.fg);
    }
}

int CALLBACK fontFound(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM)
{
    return 0;
}

bool hasFont(const wchar_t* family)
{
    LOGFONTW lf{};
    lf.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(lf.lfFaceName, family, LF_FACESIZE);
    auto dc = GetDC(nullptr);
    const int answer = EnumFontFamiliesExW(dc, &lf, fontFound, 0, 0);
    ReleaseDC(nullptr, dc);
    return answer == 0;
}

std::wstring byteCount(uint64_t value)
{
    std::wstring str = std::to_wstring(value);
    for (int i = static_cast<int>(str.size()) - 3; i > 0; i -= 3) str.insert(i, L",");
    return str + L" B";
}

std::wstring duration(ULONGLONG ms)
{
    wchar_t out[48]{};
    std::swprintf(out, 48, L"%llu:%02llu", ms / 60000, (ms / 1000) % 60);
    return out;
}
} // namespace

void App::setColors()
{
    colors = dark ? night : day;
    if (fieldBrush) DeleteObject(fieldBrush);
    fieldBrush = CreateSolidBrush(colors.field);
    BOOL enabled = dark;
    const DWORD immersiveDarkMode = 20;
    DwmSetWindowAttribute(window, immersiveDarkMode, &enabled, sizeof(enabled));
}

void App::setFonts()
{
    static auto ja = hasFont(L"Yu Gothic UI") ? L"Yu Gothic UI" :
                     hasFont(L"Noto Sans CJK JP") ? L"Noto Sans CJK JP" : L"Meiryo UI";
    static auto en = hasFont(L"Segoe UI") ? L"Segoe UI" : L"Open Sans";
    static auto mono = hasFont(L"Consolas") ? L"Consolas" : L"Liberation Mono";
    auto old = fonts;
    auto createFont = [&](int size, int weight, const wchar_t* name) {
        return CreateFontW(-px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, name);
    };
    const auto family = japanese ? ja : en;
    fonts[Normal] = createFont(14, FW_NORMAL, family);
    fonts[Bold] = createFont(15, FW_SEMIBOLD, family);
    fonts[Small] = createFont(13, FW_NORMAL, family);
    fonts[Large] = createFont(21, FW_BOLD, family);
    fonts[Title] = createFont(23, FW_BOLD, en);
    fonts[Mono] = createFont(17, FW_SEMIBOLD, mono);
    fonts[Body] = createFont(16, FW_NORMAL, ja);
    fonts[Japanese] = createFont(14, FW_NORMAL, ja);
    fonts[LicenseFont] = createFont(14, FW_NORMAL, mono);
    for (int i = 0; i < Count; ++i) {
        HFONT f = fonts[i == Output ? Mono : i == Editor ? Body : i == Path ? Japanese :
                        i == Notices ? LicenseFont : Normal];
        SendMessageW(controls[i], WM_SETFONT, reinterpret_cast<WPARAM>(f), FALSE);
    }
    for (auto f : old) if (f) DeleteObject(f);
    if (logo) DestroyIcon(logo);
    logo = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1),
                                       IMAGE_ICON, px(48), px(48), LR_DEFAULTCOLOR));
}

void App::releaseGraphics()
{
    for (auto f : fonts) if (f) DeleteObject(f);
    if (fieldBrush) DeleteObject(fieldBrush);
    if (logo) DestroyIcon(logo);
}

void App::paintRadio(HWND radio, HDC dc) const
{
    RECT rect{};
    GetClientRect(radio, &rect);
    if (rect.right <= 0 || rect.bottom <= 0) return;
    const bool checked = SendMessageW(radio, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool focus = GetFocus() == radio;
    const bool hover = GetPropW(radio, L"SS256.hover") != nullptr;
    const auto& c = colors;
    const int w = MulDiv(rect.right, 96, dpi), h = MulDiv(rect.bottom, 96, dpi);
    Buffer b(dc, rect.right, rect.bottom, c.panel);
    Painter p{*this, b.dc};
    auto fill = checked ? c.infoFill : hover && !busy() ? c.hover : c.panel;
    p.box(0, 0, w, h, 7, fill, focus ? c.accent : fill);
    const auto ink = checked ? c.accent : busy() ? c.faint : c.muted;
    p.box(10, (h - 16) / 2, 16, 16, 8, fill, ink, 2);
    if (checked) p.box(14, (h - 8) / 2, 8, 8, 4, ink);
    wchar_t label[96]{};
    GetWindowTextW(radio, label, 96);
    p.text(34, 0, w - 37, h, label, Normal, checked ? c.accent : busy() ? c.faint : c.fg);
}

void App::paintButton(const DRAWITEMSTRUCT& item) const
{
    const int id = static_cast<int>(item.CtlID) - 100;
    if (!isButton(id)) return;
    const auto& c = colors;
    const bool hot = GetPropW(item.hwndItem, L"SS256.hover") != nullptr;
    const bool down = item.itemState & ODS_SELECTED;
    const bool focus = item.itemState & ODS_FOCUS;
    const bool off = item.itemState & ODS_DISABLED;
    const bool isTab = id == TextTab || id == FileTab || isGeneratorTab(id);
    const bool active = isTab && !about && id == tab;
    const bool primary = id == Run || active;
    const auto bg = isTab ? c.segment : (id == Clear || id == Reseed || id == SourceNotices) ? c.panel : c.background;
    const int pw = item.rcItem.right, ph = item.rcItem.bottom;
    Buffer buf(item.hDC, pw, ph, bg);
    Painter pen{*this, buf.dc};
    const int w = MulDiv(pw, 96, dpi), h = MulDiv(ph, 96, dpi);
    auto fill = primary ? c.primary : isTab ? c.segment : c.panel;
    auto edge = isTab || primary ? fill : c.edge;
    auto ink = primary ? white : c.fg;
    if (id == Browse) { fill = c.infoFill; edge = c.accent; ink = c.accent; }
    if (id == Clear) ink = c.muted;
    if (isSiteLink(id)) { ink = c.accent; fill = c.background; }
    if (id == Copy && copied) ink = c.success;
    if (id == Run && busy()) { fill = c.badFill; edge = ink = c.error; }
    if (off) {
        ink = c.faint;
        if (active) fill = edge = c.hover;
    } else if (hot || down) {
        edge = c.accent;
        fill = primary && !(id == Run && busy()) ? c.pressed : c.hover;
    }
    if (focus && !off) edge = primary ? white : c.accent;
    pen.box(0, 0, w, h, id == Clear ? 6 : 8, fill, edge, focus ? 2 : 1);
    wchar_t label[80]{};
    int n = GetWindowTextW(item.hwndItem, label, 80);
    const Icon icons[] = {Icon::Text, Icon::File, dark ? Icon::Sun : Icon::Moon,
        Icon::None, about ? Icon::Back : Icon::Info, Icon::Erase, Icon::Folder,
        copied ? Icon::Check : Icon::Copy, busy() ? Icon::Stop : Icon::Play};
    if (isSiteLink(id)) {
        pen.text(4, down ? 1 : 0, w - 24, h, label, Bold, ink, DT_CENTER);
        pen.icon(Icon::External, w - 24, (h - 14) / 2, 14, ink);
        return;
    }
    const auto icon = id < Editor && !(isTab && compactTabs()) ? icons[id] : Icon::None;
    auto font = id == Run || isTab ? Bold : id == Clear ? Small :
                id == Language && !japanese ? Japanese : Normal;
    SIZE extent{};
    const auto old = SelectObject(buf.dc, fonts[font]);
    GetTextExtentPoint32W(buf.dc, label, n, &extent);
    SelectObject(buf.dc, old);
    int gap = icon == Icon::None ? 0 : id == Info || id == Clear ? 20 : 25;
    int x = (w - MulDiv(extent.cx, 96, dpi) - gap) / 2;
    if (x < 3) { gap = 0; x = (w - MulDiv(extent.cx, 96, dpi)) / 2; }
    x = std::max(2, x);
    if (gap) {
        const int size = id == Clear ? 15 : 18;
        pen.icon(icon, x, (h - size) / 2, size, ink);
    }
    pen.text(x + gap, down ? 1 : 0, w - x - gap - 1, h, label, font, ink);
}

void App::paint(HDC target) const
{
    RECT client{};
    GetClientRect(window, &client);
    if (!client.right || !client.bottom) return;
    const auto& c = colors;
    Buffer buffer(target, client.right, client.bottom, c.background);
    Painter p{*this, buffer.dc};
    const int w = width, h = height;
    DrawIconEx(buffer.dc, px(20), px(16), logo, px(48), px(48), 0, nullptr, DI_NORMAL);
    p.text(80, 12, 93, 31, L"SS256", Title, c.fg);
    p.text(168, 16, 94, 27, L"Ver 0.8.0", Small, c.accent);
    p.text(81, 41, 178, 24, tr(L"SHA-256 研究用解析ツール", L"SHA-256 Research Analysis Tool"), Normal, c.muted);
    p.box(20, 73, tabStripWidth(), 46, 10, c.segment);

    // The purpose remains visible on all input tabs and the Info screen.
    const COLORREF noticeInk = dark ? RGB(255, 201, 119) : RGB(120, 68, 0);
    const int noticeX = 20 + tabStripWidth() + 12;
    p.box(noticeX, 72, w - noticeX - 20, 49, 9, dark ? RGB(50, 43, 34) : RGB(255, 246, 226),
          dark ? RGB(98, 76, 47) : RGB(224, 193, 137));
    p.icon(Icon::Info, noticeX + 14, 86, 20, noticeInk);
    const wchar_t* purpose = tr(purposeJa, purposeEn);
    auto previous = SelectObject(buffer.dc, fonts[Small]);
    SetTextColor(buffer.dc, noticeInk);
    RECT label{px(noticeX + 43), 0, px(w - 34), 0};
    constexpr UINT flags = DT_NOPREFIX | DT_WORDBREAK;
    DrawTextW(buffer.dc, purpose, -1, &label, flags | DT_CALCRECT);
    label.top = px(96) - label.bottom / 2;
    label.bottom = px(121);
    label.right = px(w - 34);
    DrawTextW(buffer.dc, purpose, -1, &label, flags);
    SelectObject(buffer.dc, previous);

    if (about) {
        p.box(20, statusTop, w - 40, h - statusTop - 20, 13, c.panel, c.edge);
        p.text(40, 143, w - 300, 33, sourceNotices ?
               tr(L"移植元の著作権表示", L"Upstream notices") : tr(L"ライセンス", L"License"), Bold, c.fg);
        p.box(39, 183, w - 78, h - 222, 8, c.field, c.edge);
        return;
    }

    const bool file = tab == FileTab;
    const auto done = busy() ? job.progress.done.load() : bytes;
    const auto total = busy() ? job.progress.total.load() : bytes;
    const auto bad = state == State::Failed;
    auto accent = bad ? c.error : success() ? c.success : c.accent;
    auto banner = bad ? c.badFill : success() ? c.goodFill : c.infoFill;
    std::wstring headline, detail, status;
    switch (state) {
    case State::Ready:
        status = tr(L"準備完了", L"Ready");
        if (generated()) {
            headline = tr(L"バイト数と生成方法を選び、［生成して計算］を押してください。",
                          L"Choose the byte count and source, then select Generate.");
            if (tab == Generate2Tab)
                headline = intermediate()
                    ? tr(L"指定されたエントロピーに対して、その要素数を調査します。",
                         L"Determines the number of elements for the specified entropy.")
                    : tr(L"指定されたエントロピーに対して、その要素数を調査します。",
                         L"Determines the number of elements for the specified entropy.");
            detail = random ? tr(L"刻印に到達するには、入力エントロピーを最小値の0にしてください。", L"To reach the imprint, set the input entropy to its minimum value of 0.")
                            : tr(L"例：00 FF を指定すると 00 と FF を交互に生成します。", L"Enter 00 FF to alternate between those two bytes.");
        } else if (file) {
            headline = job.path.empty()
                ? tr(L"ファイルを選択すると、自動で計算を開始します。", L"Choose a file to start hashing automatically.")
                : tr(L"［再計算］を押すか、別のファイルを選択してください。", L"Select Recalculate or choose another file.");
            detail = tr(L"読み取り専用で開き、ファイルの内容をそのまま計算します。", L"The file is opened read-only and hashed byte for byte.");
        } else {
            headline = tr(L"文字列を入力し、［計算開始］を押してください。", L"Enter text below, then select Calculate.");
            detail = tr(L"空白や改行も計算に含まれます。", L"Spaces and line breaks are included.");
        }
        break;
    case State::Working:
        status = job.progress.cancel ? tr(L"中止中", L"Stopping") : tr(L"計算中", L"Hashing");
        headline = generated() ? tr(L"入力データを生成し、SHA-256 を計算しています。", L"Generating data and calculating SHA-256.")
                               : tr(L"ファイルを読み込んでいます。", L"Reading the selected file.");
        detail = tr(L"［キャンセル］または Esc キーで中止できます。", L"Select Cancel or press Esc to stop.");
        break;
    case State::Success:
        status = tr(L"計算完了", L"Complete");
        headline = file ? tr(L"ファイルの SHA-256 を計算しました。", L"SHA-256 calculated for the selected file.")
                        : tr(L"文字列の SHA-256 を計算しました。", L"SHA-256 calculated for the input text.");
        if (generated()) headline = tr(L"生成データの SHA-256 を計算しました。", L"SHA-256 calculated for the generated data.");
        if (intermediate())
            headline = tr(L"通常投入と中間状態を利用した投入のハッシュ値が一致しました。",
                          L"The intermediate-state hash matches the normal hash.");
        detail = byteCount(bytes) + L"    /    " + (generated() ? (random ? L"xorshift32" : tr(L"指定値", L"Fill pattern")) : file ? tr(L"バイナリ", L"Binary") : L"UTF-8") +
                 L"    /    " + std::to_wstring(elapsed) + L" ms";
        break;
    case State::Cancelled:
        status = tr(L"中止", L"Cancelled");
        headline = tr(L"計算を中止しました。", L"Calculation cancelled.");
        detail = tr(L"同じ設定でもう一度実行できます。", L"You can run again with the same settings.");
        break;
    case State::Failed:
        if (error == ss256::digestMismatch) {
            status = tr(L"不一致", L"Mismatch");
            headline = tr(L"2 つの投入方法でハッシュ値が一致しませんでした。",
                          L"The two input methods produced different hashes.");
            detail = tr(L"結果の表示とコピーを停止しました。", L"No hash is available for display or copying.");
            break;
        }
        status = tr(L"エラー", L"Error");
        headline = file ? tr(L"ファイルを読み取れませんでした。", L"Could not read the file.")
                        : tr(L"入力を処理できませんでした。", L"Could not process the input.");
        if (generated()) {
            if (error == invalidSize)
                detail = tr(L"バイト数は 0 以上の整数で指定してください。", L"Enter a non-negative whole number of bytes within the SHA-256 limit.");
            else if (error == invalidSeed)
                detail = tr(L"シードは 0 以外の 1～8 桁の 16 進数で指定してください。", L"Enter a nonzero seed of 1 to 8 hexadecimal digits.");
            else if (error == invalidPattern)
                detail = tr(L"パターンは 00 FF のように 2 桁の 16 進数で指定してください。", L"Enter pairs of hexadecimal digits, for example 00 FF.");
            else if (error == ERROR_NOT_ENOUGH_MEMORY)
                detail = tr(L"指定したバイト数のメモリを確保できません。バイト数を減らしてください。", L"Could not allocate the entire sample. Reduce the byte count.");
            else detail = tr(L"入力値を確認してください。", L"Check the input settings.");
            break;
        }
        if (error == ERROR_BUFFER_OVERFLOW)
            detail = tr(L"入力上限を超えました。クリアしてファイルから計算してください。", L"Input is too long. Clear the editor and use File mode.");
        else if (error == ERROR_SHARING_VIOLATION)
            detail = tr(L"このファイルを使用中のアプリを閉じてください。", L"Close other applications using this file.");
        else if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
            detail = tr(L"ファイルが見つかりません。もう一度選択してください。", L"File not found. Choose the file again.");
        else if (error == ERROR_ACCESS_DENIED)
            detail = tr(L"ファイルの読み取り権限を確認してください。", L"Check your read permissions for this file.");
        else if (error == ERROR_NO_UNICODE_TRANSLATION)
            detail = tr(L"UTF-8 に変換できない文字が含まれています。", L"The input contains invalid Unicode.");
        else
            detail = tr(L"入力を確認し、もう一度お試しください。", L"Check the input and try again.");
        detail += L"  (" + std::to_wstring(error) + L")";
        break;
    }
    p.box(20, statusTop, w - 40, 80, 13, banner, accent);
    p.box(37, statusTop + 16, 5, 48, 2, accent);
    p.text(56, statusTop + 10, 136, 23, tr(L"計算状態", L"Status"), Small, c.muted);
    p.text(55, statusTop + 31, 150, 35, status, Large, accent);
    p.box(211, statusTop + 16, 1, 48, 0, c.edge);
    p.text(235, statusTop + 11, w - 270, 29, headline, Bold, c.fg);
    p.text(235, statusTop + 40, w - 270, 26, detail, Normal, c.muted);

    // All tabs share the same native radio group.
    p.box(20, panelTop, w - 40, h - panelTop - 214, 13, c.panel, c.edge);
    p.text(40, panelTop + 8, 110, 32, tr(L"投入方法", L"Input mode"), Bold, c.fg);
    if (tab == Generate2Tab || intermediate()) {
        const auto hint = tab != Generate2Tab
            ? tr(L"1 バイト単位・自動照合", L"Bytewise input · Auto-check")
            : intermediate()
                ? tr(L"1 バイトずつ生成・自動照合", L"Byte stream · Auto-check")
                : tr(L"全量を確保・一括投入", L"Full buffer · Single write");
        p.text(568, panelTop + 8, w - 608, 32, hint, Small, c.muted, DT_RIGHT);
    }
    p.box(40, panelTop + 47, w - 80, 1, 0, c.edge);
    if (generated()) {
        drawGenerator(*this, p);
    } else {
        p.text(40, inputTop - 42, 185, 34, file ? tr(L"入力ファイル", L"Input file") : tr(L"入力テキスト", L"Input text"), Bold, c.fg);
        p.text(230, inputTop - 42, w - 371, 34, file ? tr(L"読み取り専用", L"Read-only") :
               tr(L"UTF-8（BOM なし）  /  CRLF", L"UTF-8 (no BOM)  /  CRLF"), Small, c.muted, DT_RIGHT);
        const bool focus = GetFocus() == controls[file ? Path : Editor];
        p.box(39, inputTop, w - 78, h - inputTop - 230, 8, c.field, focus ? c.accent : c.edge);
        if (file && job.path.empty()) {
            const int center = (inputTop + h - 230) / 2;
            p.text(50, center - (compactFile() ? 16 : 40), w - (compactFile() ? 320 : 100), 32,
                   tr(L"ファイルをここにドロップ", L"Drop a file here"), Body, c.muted, DT_CENTER);
        }
    }

    // Result panel and the footer.
    p.box(20, h - 200, w - 40, 108, 13, c.panel, c.edge);
    if(isImprintTab(tab))
        p.text(40, h - 194, 275, 35, tr(L"SHA-256 刻印", L"SHA-256 Imprint"), Bold, c.fg);
    else
        p.text(40, h - 194, 275, 35, tr(L"SHA-256 ハッシュ値", L"SHA-256 hash"), Bold, c.fg);
    if (isImprintTab(tab))
        p.text(320, h - 194, w - 360, 35, tr(L"整数", L"Integer"), Small, c.muted, DT_RIGHT);
    else
        p.text(320, h - 194, w - 360, 35, tr(L"16 進数  /  64 桁", L"Hexadecimal  /  64 digits"), Small, c.muted, DT_RIGHT);
    p.box(39, h - 158, w - 78, 49, 8, c.field, GetFocus() == controls[Output] ? c.accent : c.edge);
    if (!success())
        p.text(53, h - 158, w - 108, 49, tr(L"計算結果がここに表示されます", L"Your hash will appear here"), Normal, c.faint);

    const int bar = w - 388;
    int percent = success() ? 100 : 0;
    if (busy() && total) percent = std::min(99, static_cast<int>(100.0 * done / total));
    p.box(23, h - 70, 10, 10, 5, copyError ? c.error : accent);
    std::wstring line = copyError ? tr(L"コピーに失敗しました", L"Could not copy hash") :
        copied ? tr(L"クリップボードにコピーしました", L"Hash copied to clipboard") :
        busy() || success() ? byteCount(done) + L"  /  " + byteCount(total) :
        tab == Generate2Tab ? tr(L"刻印検出", L"Imprint detector") :
        generated() ? tr(L"生成モード", L"Generator") : file ? tr(L"ファイルモード", L"File mode") : tr(L"文字列モード", L"Text mode");
    p.text(42, h - 79, bar - 100, 28, line, Normal, c.fg);
    p.text(bar - 60, h - 79, 82, 28, std::to_wstring(percent) + L"%", Normal, c.muted, DT_RIGHT);
    p.box(22, h - 47, bar, 7, 3, c.edge);
    if (percent) p.box(22, h - 47, bar * percent / 100, 7, 3, accent);
    p.text(22, h - 36, bar - 50, 26, file ? tr(L"Ctrl + O  でファイルを開く", L"Ctrl + O  to open a file")
                                            : tr(L"Ctrl + Enter  で計算開始", L"Ctrl + Enter  to calculate"), Small, c.muted);
    p.text(bar - 65, h - 36, 87, 26, duration(elapsed), Small, c.muted, DT_RIGHT);
}
} // namespace ui
