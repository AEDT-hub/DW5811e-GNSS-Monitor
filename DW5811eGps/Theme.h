// Theme.h - Retro-Darstellung im Stil von Windows XP (Luna), Windows 7 (Aero) und Windows Klassisch.
// Alle Zeichenroutinen arbeiten mit reinem GDI, damit das Aussehen unabhaengig vom aktuellen
// Windows-11-Design ist.
#pragma once

#include <windows.h>

enum class ThemeId { WinXP = 0, Win7 = 1, Classic = 2 };

namespace Theme {

inline constexpr const wchar_t* kHoverProp = L"DWHover";

void Init(int dpi);
void Shutdown();

// Stellt Farben, Schriften und Pinsel fuer das gewaehlte Design neu zusammen.
void Set(ThemeId id);
ThemeId Current();

// Im Klassik-Design werden die Windows-Visual-Styles der Steuerelemente abgeschaltet.
bool UseVisualStyles();

COLORREF Background();
COLORREF Text();
HBRUSH BackgroundBrush();
HFONT UiFont();
HFONT BoldFont();
HFONT MonoFont();
COLORREF BannerText();
COLORREF BannerSubText();

// Kopfbereich mit Titel und Untertitel.
void PaintBanner(HDC dc, const RECT& rc, const wchar_t* title, const wchar_t* subtitle);

// Gruppenrahmen mit Beschriftung.
void PaintGroupBox(HDC dc, const RECT& rc, const wchar_t* caption);

// Runde Status-Lampe mit Glanzpunkt.
void PaintLed(HDC dc, int cx, int cy, int radius, COLORREF color);

// Zeichnet eine Owner-Draw-Schaltflaeche im aktuellen Design (WM_DRAWITEM).
void DrawButton(const DRAWITEMSTRUCT& dis);

// Aktiviert die Hover-Verfolgung fuer eine Owner-Draw-Schaltflaeche.
void AttachHover(HWND button);

}  // namespace Theme
