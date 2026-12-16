// Theme.cpp - GDI-Zeichnung im Stil von Windows XP / Windows 7 / Windows Klassisch
#include "Theme.h"

#include <commctrl.h>

#include <algorithm>

#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")

namespace Theme {
namespace {

struct State {
    int dpi = 96;
    ThemeId id = ThemeId::WinXP;
    HFONT ui = nullptr;
    HFONT bold = nullptr;
    HFONT mono = nullptr;
    HFONT title = nullptr;
    HBRUSH bg = nullptr;
    COLORREF bgColor = RGB(236, 233, 216);
    COLORREF text = RGB(0, 0, 0);
    COLORREF groupTitle = RGB(0, 70, 213);
    COLORREF groupBorder = RGB(208, 208, 191);
    COLORREF bannerText = RGB(255, 255, 255);
    COLORREF bannerSub = RGB(214, 228, 255);
};
State st;

int S(int v) { return MulDiv(v, st.dpi, 96); }

HFONT MakeFont(const wchar_t* face, int pt, bool bold) {
    LOGFONTW lf{};
    lf.lfHeight = -MulDiv(pt, st.dpi, 72);
    lf.lfWeight = bold ? FW_BOLD : FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    lstrcpynW(lf.lfFaceName, face, LF_FACESIZE);
    return CreateFontIndirectW(&lf);
}

void FreeResources() {
    for (HFONT* f : {&st.ui, &st.bold, &st.mono, &st.title}) {
        if (*f) DeleteObject(*f);
        *f = nullptr;
    }
    if (st.bg) DeleteObject(st.bg);
    st.bg = nullptr;
}

// Farbverlauf in einem Rechteck (vertikal: oben -> unten, sonst links -> rechts).
void FillGradient(HDC dc, const RECT& r, COLORREF c1, COLORREF c2, bool vertical) {
    if (r.right <= r.left || r.bottom <= r.top) return;
    TRIVERTEX v[2] = {
        {r.left, r.top, static_cast<COLOR16>(GetRValue(c1) << 8), static_cast<COLOR16>(GetGValue(c1) << 8),
         static_cast<COLOR16>(GetBValue(c1) << 8), 0},
        {r.right, r.bottom, static_cast<COLOR16>(GetRValue(c2) << 8), static_cast<COLOR16>(GetGValue(c2) << 8),
         static_cast<COLOR16>(GetBValue(c2) << 8), 0}};
    GRADIENT_RECT gr{0, 1};
    GradientFill(dc, v, 2, &gr, 1, vertical ? GRADIENT_FILL_RECT_V : GRADIENT_FILL_RECT_H);
}

void FillSolid(HDC dc, const RECT& r, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

// Zwei uebereinanderliegende Verlaeufe (oberer/unterer Teil) fuer den "Glas"-Effekt.
void FillGlass(HDC dc, const RECT& r, COLORREF t1, COLORREF t2, COLORREF b1, COLORREF b2) {
    const int mid = r.top + (r.bottom - r.top) / 2;
    RECT top{r.left, r.top, r.right, mid};
    RECT bot{r.left, mid, r.right, r.bottom};
    FillGradient(dc, top, t1, t2, true);
    FillGradient(dc, bot, b1, b2, true);
}

void FrameRound(HDC dc, const RECT& r, int diameter, COLORREF color) {
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, r.left, r.top, r.right, r.bottom, diameter, diameter);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

COLORREF Mix(COLORREF a, COLORREF b, int percentB) {
    auto m = [&](int x, int y) { return (x * (100 - percentB) + y * percentB) / 100; };
    return RGB(m(GetRValue(a), GetRValue(b)), m(GetGValue(a), GetGValue(b)), m(GetBValue(a), GetBValue(b)));
}

SIZE TextSize(HDC dc, HFONT f, const wchar_t* t) {
    HGDIOBJ old = SelectObject(dc, f);
    SIZE sz{};
    GetTextExtentPoint32W(dc, t, lstrlenW(t), &sz);
    SelectObject(dc, old);
    return sz;
}

void DrawTextAt(HDC dc, HFONT f, const wchar_t* t, int x, int y, COLORREF color) {
    HGDIOBJ old = SelectObject(dc, f);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    TextOutW(dc, x, y, t, lstrlenW(t));
    SelectObject(dc, old);
}

// ---- Schaltflaechen ----------------------------------------------------------------------

void DrawXpButton(HDC dc, const RECT& rc, bool pressed, bool hover, bool disabled, bool focus) {
    const int dia = S(6);
    HRGN rgn = CreateRoundRectRgn(rc.left, rc.top, rc.right, rc.bottom, dia, dia);
    SelectClipRgn(dc, rgn);
    if (disabled) {
        FillSolid(dc, rc, RGB(245, 244, 234));
    } else if (pressed) {
        FillSolid(dc, rc, RGB(226, 225, 217));
    } else {
        const int split = rc.top + (rc.bottom - rc.top) * 85 / 100;
        RECT top{rc.left, rc.top, rc.right, split};
        RECT bot{rc.left, split, rc.right, rc.bottom};
        FillGradient(dc, top, RGB(255, 255, 255), RGB(236, 235, 229), true);
        FillGradient(dc, bot, RGB(236, 235, 229), RGB(214, 208, 197), true);
    }
    SelectClipRgn(dc, nullptr);
    DeleteObject(rgn);

    RECT in1 = rc;
    InflateRect(&in1, -1, -1);
    RECT in2 = rc;
    InflateRect(&in2, -2, -2);
    if (!disabled && hover && !pressed) {          // orange Hover-Rahmen wie bei Luna
        FrameRound(dc, in1, std::max(2, dia - 2), RGB(255, 240, 207));
        FrameRound(dc, in2, std::max(2, dia - 4), RGB(248, 179, 48));
    } else if (!disabled && focus && !pressed) {   // blauer Rahmen fuer fokussierte Schaltflaeche
        FrameRound(dc, in1, std::max(2, dia - 2), RGB(206, 231, 255));
        FrameRound(dc, in2, std::max(2, dia - 4), RGB(152, 180, 226));
    }
    FrameRound(dc, rc, dia, disabled ? RGB(201, 199, 186) : RGB(0, 60, 116));
}

void DrawWin7Button(HDC dc, const RECT& rc, bool pressed, bool hover, bool disabled) {
    const int dia = S(6);
    COLORREF border = RGB(112, 112, 112);
    RECT fill = rc;
    InflateRect(&fill, -1, -1);

    HRGN rgn = CreateRoundRectRgn(fill.left, fill.top, fill.right, fill.bottom, dia, dia);
    SelectClipRgn(dc, rgn);
    if (disabled) {
        border = RGB(173, 178, 181);
        FillSolid(dc, fill, RGB(244, 244, 244));
    } else if (pressed) {
        border = RGB(44, 98, 139);
        FillGlass(dc, fill, RGB(229, 244, 252), RGB(196, 229, 246), RGB(152, 209, 239), RGB(104, 179, 219));
    } else if (hover) {
        border = RGB(60, 127, 177);
        FillGlass(dc, fill, RGB(234, 246, 253), RGB(217, 240, 252), RGB(190, 230, 253), RGB(167, 217, 245));
    } else {
        FillGlass(dc, fill, RGB(242, 242, 242), RGB(235, 235, 235), RGB(221, 221, 221), RGB(207, 207, 207));
    }
    SelectClipRgn(dc, nullptr);
    DeleteObject(rgn);

    if (!disabled && !pressed) {  // weisse Innenkante
        RECT in1 = fill;
        FrameRound(dc, in1, std::max(2, dia - 2), RGB(255, 255, 255));
    }
    FrameRound(dc, rc, dia, border);
}

}  // namespace

// ---- Verwaltung ------------------------------------------------------------------------------

void Init(int dpi) {
    st.dpi = dpi > 0 ? dpi : 96;
}

void Shutdown() { FreeResources(); }

void Set(ThemeId id) {
    FreeResources();
    st.id = id;
    switch (id) {
    case ThemeId::WinXP:
        st.bgColor = RGB(236, 233, 216);
        st.text = RGB(0, 0, 0);
        st.groupTitle = RGB(0, 70, 213);
        st.groupBorder = RGB(208, 208, 191);
        st.bannerText = RGB(255, 255, 255);
        st.bannerSub = RGB(214, 228, 255);
        st.ui = MakeFont(L"Tahoma", 8, false);
        st.bold = MakeFont(L"Tahoma", 8, true);
        st.mono = MakeFont(L"Lucida Console", 8, false);
        st.title = MakeFont(L"Trebuchet MS", 16, true);
        break;
    case ThemeId::Win7:
        st.bgColor = RGB(240, 240, 240);
        st.text = RGB(0, 0, 0);
        st.groupTitle = RGB(30, 57, 91);
        st.groupBorder = RGB(213, 223, 229);
        st.bannerText = RGB(30, 57, 91);
        st.bannerSub = RGB(59, 90, 130);
        st.ui = MakeFont(L"Segoe UI", 9, false);
        st.bold = MakeFont(L"Segoe UI", 9, true);
        st.mono = MakeFont(L"Consolas", 9, false);
        st.title = MakeFont(L"Segoe UI", 17, false);
        break;
    case ThemeId::Classic:
    default:
        st.bgColor = RGB(212, 208, 200);
        st.text = RGB(0, 0, 0);
        st.groupTitle = RGB(0, 0, 0);
        st.groupBorder = RGB(128, 128, 128);
        st.bannerText = RGB(255, 255, 255);
        st.bannerSub = RGB(230, 236, 250);
        st.ui = MakeFont(L"Microsoft Sans Serif", 8, false);
        st.bold = MakeFont(L"Microsoft Sans Serif", 8, true);
        st.mono = MakeFont(L"Courier New", 9, false);
        st.title = MakeFont(L"Arial", 14, true);
        break;
    }
    st.bg = CreateSolidBrush(st.bgColor);
}

ThemeId Current() { return st.id; }
bool UseVisualStyles() { return st.id != ThemeId::Classic; }
COLORREF Background() { return st.bgColor; }
COLORREF Text() { return st.text; }
HBRUSH BackgroundBrush() { return st.bg; }
HFONT UiFont() { return st.ui; }
HFONT BoldFont() { return st.bold; }
HFONT MonoFont() { return st.mono; }
COLORREF BannerText() { return st.bannerText; }
COLORREF BannerSubText() { return st.bannerSub; }

// ---- Zeichenroutinen ---------------------------------------------------------------------

void PaintBanner(HDC dc, const RECT& rc, const wchar_t* title, const wchar_t* subtitle) {
    const int x = rc.left + S(18);
    const int h = rc.bottom - rc.top;

    switch (st.id) {
    case ThemeId::WinXP: {
        RECT body{rc.left, rc.top, rc.right, rc.bottom - S(4)};
        FillGradient(dc, body, RGB(58, 129, 240), RGB(13, 69, 192), true);
        const int midX = (rc.left + rc.right) / 2;
        RECT l{rc.left, body.bottom, midX, rc.bottom};
        RECT r{midX, body.bottom, rc.right, rc.bottom};
        FillGradient(dc, l, RGB(13, 69, 192), RGB(247, 169, 77), false);   // orange Akzentlinie wie im XP-Anmeldebildschirm
        FillGradient(dc, r, RGB(247, 169, 77), RGB(13, 69, 192), false);
        const SIZE ts = TextSize(dc, st.title, title);
        DrawTextAt(dc, st.title, title, x + 1, S(9) + 1, RGB(10, 42, 128));  // Schatten
        DrawTextAt(dc, st.title, title, x, S(9), st.bannerText);
        DrawTextAt(dc, st.ui, subtitle, x + 1, S(9) + ts.cy + S(2), st.bannerSub);
        break;
    }
    case ThemeId::Win7: {
        RECT body{rc.left, rc.top, rc.right, rc.bottom - 1};
        FillGlass(dc, body, RGB(236, 244, 252), RGB(220, 232, 247), RGB(203, 221, 242), RGB(219, 231, 246));
        RECT line{rc.left, rc.bottom - 1, rc.right, rc.bottom};
        FillSolid(dc, line, RGB(143, 169, 199));
        const SIZE ts = TextSize(dc, st.title, title);
        DrawTextAt(dc, st.title, title, x, S(8), st.bannerText);
        DrawTextAt(dc, st.ui, subtitle, x + 1, S(8) + ts.cy + S(1), st.bannerSub);
        break;
    }
    case ThemeId::Classic:
    default: {
        RECT body{rc.left, rc.top, rc.right, rc.bottom - 2};
        FillGradient(dc, body, RGB(10, 36, 106), RGB(166, 202, 240), false);  // wie die Titelleiste von Windows 98/2000
        RECT line{rc.left, rc.bottom - 2, rc.right, rc.bottom};
        DrawEdge(dc, &line, EDGE_ETCHED, BF_TOP);
        const SIZE ts = TextSize(dc, st.title, title);
        DrawTextAt(dc, st.title, title, x, S(10), st.bannerText);
        DrawTextAt(dc, st.ui, subtitle, x + 1, S(10) + ts.cy + S(2), st.bannerSub);
        break;
    }
    }
    (void)h;
}

void PaintGroupBox(HDC dc, const RECT& rc, const wchar_t* caption) {
    const SIZE sz = TextSize(dc, st.ui, caption);
    RECT fr = rc;
    fr.top += sz.cy / 2;

    if (st.id == ThemeId::Classic) {
        DrawEdge(dc, &fr, EDGE_ETCHED, BF_RECT);
    } else {
        FrameRound(dc, fr, S(st.id == ThemeId::WinXP ? 6 : 4), st.groupBorder);
    }

    // Beschriftung auf einer Luecke im Rahmen
    RECT gap{rc.left + S(8), rc.top, rc.left + S(8) + sz.cx + S(8), rc.top + sz.cy};
    FillSolid(dc, gap, st.bgColor);
    DrawTextAt(dc, st.ui, caption, gap.left + S(4), rc.top, st.groupTitle);
}

void PaintLed(HDC dc, int cx, int cy, int radius, COLORREF color) {
    HBRUSH br = CreateSolidBrush(color);
    HPEN pen = CreatePen(PS_SOLID, 1, Mix(color, RGB(0, 0, 0), 55));
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, pen);
    Ellipse(dc, cx - radius, cy - radius, cx + radius, cy + radius);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(pen);
    DeleteObject(br);

    HBRUSH hl = CreateSolidBrush(Mix(color, RGB(255, 255, 255), 70));
    HGDIOBJ ob2 = SelectObject(dc, hl);
    HGDIOBJ op2 = SelectObject(dc, GetStockObject(NULL_PEN));
    const int r2 = std::max(2, radius / 2);
    Ellipse(dc, cx - radius / 2 - 1, cy - radius / 2 - 1, cx - radius / 2 - 1 + r2, cy - radius / 2 - 1 + r2);
    SelectObject(dc, op2);
    SelectObject(dc, ob2);
    DeleteObject(hl);
}

void DrawButton(const DRAWITEMSTRUCT& dis) {
    HDC dc = dis.hDC;
    RECT rc = dis.rcItem;
    const bool pressed = (dis.itemState & ODS_SELECTED) != 0;
    const bool disabled = (dis.itemState & ODS_DISABLED) != 0;
    const bool focus = (dis.itemState & ODS_FOCUS) != 0;
    const bool hover = !disabled && GetPropW(dis.hwndItem, kHoverProp) != nullptr;

    FillRect(dc, &rc, st.bg);  // Ecken in Fensterfarbe
    COLORREF textColor = disabled ? RGB(172, 168, 153) : RGB(0, 0, 0);
    RECT textRc = rc;

    switch (st.id) {
    case ThemeId::Classic: {
        UINT state = DFCS_BUTTONPUSH | (pressed ? DFCS_PUSHED : 0) | (disabled ? DFCS_INACTIVE : 0);
        DrawFrameControl(dc, &rc, DFC_BUTTON, state);
        if (pressed) OffsetRect(&textRc, 1, 1);
        textColor = disabled ? GetSysColor(COLOR_GRAYTEXT) : GetSysColor(COLOR_BTNTEXT);
        break;
    }
    case ThemeId::WinXP:
        DrawXpButton(dc, rc, pressed, hover, disabled, focus);
        break;
    case ThemeId::Win7:
        DrawWin7Button(dc, rc, pressed, hover, disabled);
        textColor = disabled ? RGB(131, 131, 131) : RGB(0, 0, 0);
        break;
    }

    wchar_t text[128] = {};
    GetWindowTextW(dis.hwndItem, text, 127);
    HGDIOBJ oldFont = SelectObject(dc, st.ui);
    SetBkMode(dc, TRANSPARENT);
    const UINT fmt = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
    if (st.id == ThemeId::Classic && disabled) {  // "gepraegter" Text wie in Windows 98/2000
        RECT sh = textRc;
        OffsetRect(&sh, 1, 1);
        SetTextColor(dc, GetSysColor(COLOR_3DHILIGHT));
        DrawTextW(dc, text, -1, &sh, fmt);
    }
    SetTextColor(dc, textColor);
    DrawTextW(dc, text, -1, &textRc, fmt);
    SelectObject(dc, oldFont);

    if (focus && (dis.itemState & ODS_NOFOCUSRECT) == 0) {
        RECT fr = rc;
        InflateRect(&fr, -S(4), -S(4));
        DrawFocusRect(dc, &fr);
    }
}

namespace {
LRESULT CALLBACK HoverSubclass(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    switch (msg) {
    case WM_MOUSEMOVE:
        if (!GetPropW(h, kHoverProp)) {
            SetPropW(h, kHoverProp, reinterpret_cast<HANDLE>(1));
            TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, h, 0};
            TrackMouseEvent(&t);
            InvalidateRect(h, nullptr, FALSE);
        }
        break;
    case WM_MOUSELEAVE:
        RemovePropW(h, kHoverProp);
        InvalidateRect(h, nullptr, FALSE);
        break;
    case WM_NCDESTROY:
        RemovePropW(h, kHoverProp);
        RemoveWindowSubclass(h, HoverSubclass, id);
        break;
    }
    return DefSubclassProc(h, msg, wp, lp);
}
}  // namespace

void AttachHover(HWND button) { SetWindowSubclass(button, HoverSubclass, 1, 0); }

}  // namespace Theme
