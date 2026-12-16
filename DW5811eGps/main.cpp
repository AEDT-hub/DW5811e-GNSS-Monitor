// main.cpp - Hauptfenster des DW5811e GNSS-Monitors (reines Win32, Retro-Design)
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <uxtheme.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "Export.h"
#include "GeoService.h"
#include "Hardware.h"
#include "Ids.h"
#include "Theme.h"
#include "Types.h"
#include "Util.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

namespace {

constexpr UINT WM_GEO_EVENT = WM_APP + 1;
constexpr UINT WM_HW_DONE = WM_APP + 2;
constexpr UINT_PTR kTimerWatchdog = 1;
constexpr wchar_t kClassName[] = L"DW5811eGnssMonitorWnd";
constexpr wchar_t kRegKey[] = L"Software\\DW5811eGnssMonitor";
constexpr std::uint32_t kIntervals[] = {1000, 2000, 5000, 10000, 30000, 60000};
constexpr size_t kMaxTrackPoints = 500000;

// Layout in Pixeln bei 96 dpi
constexpr int kClientW = 780, kClientH = 660, kBannerH = 68;

struct GroupDef {
    RECT rc;
    const wchar_t* caption;
};
const GroupDef kGroups[] = {
    {{12, 80, 388, 312}, L"Position"},
    {{400, 80, 768, 312}, L"Status und Quelle"},
    {{12, 320, 768, 460}, L"Hardware (Gerätemanager und Sensor-API)"},
    {{12, 468, 768, 596}, L"Diagnose und Protokoll"},
};

struct AppState {
    HINSTANCE inst = nullptr;
    HWND hwnd = nullptr, hStatus = nullptr, hList = nullptr, hLog = nullptr, hCombo = nullptr, hChkStrict = nullptr;
    HMENU hThemeMenu = nullptr;
    HACCEL accel = nullptr;
    int dpi = 96;
    ThemeId theme = ThemeId::WinXP;

    std::unique_ptr<GeoService> geo;
    bool running = false, starting = false;
    bool strict = true;  // nur bestaetigte GNSS-Fixes aufzeichnen
    std::uint32_t intervalMs = 1000;

    std::vector<PositionSample> track;
    size_t received = 0, rejected = 0;
    std::optional<PositionSample> last;
    FixClass lastClass = FixClass::None;
    FixClass lastLoggedClass = FixClass::None;
    GeoStatus geoStatus = GeoStatus::Unknown;
    AccessState access = AccessState::Unknown;
    ULONGLONG startTick = 0, lastRecvTick = 0;
    bool staleLogged = false, noFixLogged = false;

    std::jthread hwThread;
    std::atomic<bool> hwBusy{false};
} g;

std::mutex g_queueMutex;
std::deque<GeoEvent> g_queue;
std::mutex g_hwMutex;
std::optional<HardwareReport> g_hwResult;
std::atomic<HWND> g_hwnd{nullptr};

int S(int v) { return MulDiv(v, g.dpi, 96); }

RECT ScaledRect(const RECT& r) { return RECT{S(r.left), S(r.top), S(r.right), S(r.bottom)}; }

// ---- Einstellungen (Registry) -----------------------------------------------------------------

DWORD LoadDword(const wchar_t* name, DWORD def) {
    DWORD v = 0, cb = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, name, RRF_RT_REG_DWORD, nullptr, &v, &cb) == ERROR_SUCCESS) return v;
    return def;
}

void SaveDword(const wchar_t* name, DWORD v) {
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, name, REG_DWORD, &v, sizeof(v));
}

// ---- Hilfsfunktionen fuer die Oberflaeche ----------------------------------------------------------

void SetText(int id, const std::wstring& text) { SetDlgItemTextW(g.hwnd, id, text.c_str()); }

void SetStatusText(int part, const std::wstring& text) {
    SendMessageW(g.hStatus, SB_SETTEXTW, static_cast<WPARAM>(part), reinterpret_cast<LPARAM>(text.c_str()));
}

void Log(const std::wstring& line) {
    const std::wstring s = std::format(L"[{}] {}\r\n", util::NowTime(), line);
    int len = GetWindowTextLengthW(g.hLog);
    if (len > 150000) {  // aeltesten Teil verwerfen
        SendMessageW(g.hLog, EM_SETSEL, 0, 50000);
        SendMessageW(g.hLog, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(L""));
        len = GetWindowTextLengthW(g.hLog);
    }
    SendMessageW(g.hLog, EM_SETSEL, len, len);
    SendMessageW(g.hLog, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(s.c_str()));
}

const wchar_t* Compass(double deg) {
    static const wchar_t* names[] = {L"N", L"NO", L"O", L"SO", L"S", L"SW", L"W", L"NW"};
    deg = std::fmod(deg, 360.0);
    if (deg < 0) deg += 360.0;
    return names[static_cast<int>(std::floor((deg + 22.5) / 45.0)) % 8];
}

bool IsFixCurrent() {
    if (!g.running || !g.last) return false;
    const ULONGLONG age = (GetTickCount64() - g.lastRecvTick) / 1000;
    const ULONGLONG limit = std::max<ULONGLONG>(10, 3ull * g.intervalMs / 1000);
    return age <= limit;
}

void InvalidateBanner() {
    RECT r{0, 0, S(kClientW), S(kBannerH)};
    InvalidateRect(g.hwnd, &r, FALSE);
}

void UpdateButtons() {
    EnableWindow(GetDlgItem(g.hwnd, CMD_START), !g.running && !g.starting);
    EnableWindow(GetDlgItem(g.hwnd, CMD_STOP), g.running || g.starting);
    EnableWindow(g.hCombo, TRUE);
    InvalidateBanner();
}

void UpdateCountField() {
    SetText(IDC_VAL_COUNT, std::format(L"{} aufgezeichnet / {} empfangen", g.track.size(), g.received));
    SetStatusText(1, std::format(L"Aufgezeichnet: {} Punkte", g.track.size()));
}

void ShowSample(const PositionSample& p) {
    using util::FmtDe;
    SetText(IDC_VAL_LAT, FmtDe(p.latitude, 7) + L" °");
    SetText(IDC_VAL_LON, FmtDe(p.longitude, 7) + L" °");
    if (p.altitude) {
        std::wstring a = FmtDe(*p.altitude, 1) + L" m";
        if (p.altitudeAccuracy) a += L" (± " + FmtDe(*p.altitudeAccuracy, 0) + L" m)";
        SetText(IDC_VAL_ALT, a);
    } else {
        SetText(IDC_VAL_ALT, L"nicht verfügbar (kein 3D-Fix)");
    }
    SetText(IDC_VAL_ACC, L"± " + FmtDe(p.accuracy, p.accuracy < 10.0 ? 1 : 0) + L" m");
    if (p.speed)
        SetText(IDC_VAL_SPEED, FmtDe(*p.speed * 3.6, 1) + L" km/h (" + FmtDe(*p.speed, 2) + L" m/s)");
    else
        SetText(IDC_VAL_SPEED, L"nicht verfügbar");
    if (p.heading)
        SetText(IDC_VAL_HEADING, FmtDe(*p.heading, 1) + L" ° (" + Compass(*p.heading) + L")");
    else
        SetText(IDC_VAL_HEADING, L"nicht verfügbar");
    SetText(IDC_VAL_TIME, util::LocalDateTime(p.timestampUtc));
    SetText(IDC_VAL_AGE, L"0 s");

    if (p.hdop || p.vdop || p.pdop) {
        auto f = [](const std::optional<double>& v) { return v ? util::FmtDe(*v, 1) : std::wstring(L"–"); };
        SetText(IDC_VAL_DOP, f(p.hdop) + L" / " + f(p.vdop) + L" / " + f(p.pdop));
    } else {
        SetText(IDC_VAL_DOP, L"nicht gemeldet");
    }
    SetText(IDC_VAL_SOURCE, util::SourceText(p.source));
    SetText(IDC_VAL_FIXCLASS, util::FixClassText(ClassifyFix(p)));
}

// ---- Ereignisverarbeitung ------------------------------------------------------------------------

void OnPosition(PositionSample p, const std::wstring& info) {
    p.receivedTick = GetTickCount64();
    ++g.received;
    g.last = p;
    g.lastRecvTick = p.receivedTick;
    g.staleLogged = false;
    const FixClass cls = ClassifyFix(p);
    g.lastClass = cls;

    const bool record = !g.strict || cls == FixClass::ConfirmedGnss;
    if (record) {
        if (g.track.size() < kMaxTrackPoints) g.track.push_back(p);
    } else {
        ++g.rejected;
    }

    ShowSample(p);
    UpdateCountField();

    if (cls != g.lastLoggedClass) {
        g.lastLoggedClass = cls;
        const std::wstring src = util::SourceText(p.source);
        switch (cls) {
        case FixClass::ConfirmedGnss:
            Log(L"GNSS-Fix bestätigt: Windows meldet die Positionsquelle \"" + src + L"\".");
            break;
        case FixClass::NonGnss:
            Log(L"WARNUNG: Diese Position stammt NICHT vom GNSS-Empfänger, sondern von: " + src + L". " +
                (g.strict ? L"Sie wird nicht aufgezeichnet (Strikt-Modus)." : L"Sie wird trotzdem aufgezeichnet."));
            break;
        default:
            Log(L"Hinweis: Windows meldet keine eindeutige Positionsquelle (" + src + L"). " +
                (g.strict ? L"Sie wird im Strikt-Modus nicht aufgezeichnet." : L"Sie wird aufgezeichnet."));
            break;
        }
    }
    if (!info.empty())
        Log(std::format(L"{}: {} / {}, ± {} m, Quelle: {}", info, util::FmtDe(p.latitude, 6), util::FmtDe(p.longitude, 6),
                        util::FmtDe(p.accuracy, 0), util::SourceText(p.source)));
    InvalidateBanner();
}

void HandleEvent(GeoEvent& e) {
    switch (e.kind) {
    case GeoEvent::Kind::Position:
        OnPosition(e.position, e.text);
        break;
    case GeoEvent::Kind::Status:
        g.geoStatus = e.status;
        SetText(IDC_VAL_STATUS, util::GeoStatusText(e.status));
        Log(L"Windows-Ortungsstatus: " + util::GeoStatusText(e.status));
        InvalidateBanner();
        break;
    case GeoEvent::Kind::Access:
        g.access = e.access;
        SetText(IDC_VAL_ACCESS, util::AccessText(e.access));
        break;
    case GeoEvent::Kind::Started:
        g.running = true;
        g.starting = false;
        g.startTick = GetTickCount64();
        g.noFixLogged = false;
        SetStatusText(0, L"Tracking läuft …");
        Log(std::format(L"Tracking gestartet (Intervall {} ms).", g.intervalMs));
        UpdateButtons();
        break;
    case GeoEvent::Kind::Stopped:
        g.running = false;
        g.starting = false;
        SetStatusText(0, L"Gestoppt.");
        Log(L"Tracking gestoppt.");
        UpdateButtons();
        break;
    case GeoEvent::Kind::Error:
        Log(L"FEHLER: " + e.text);
        SetStatusText(0, L"Fehler – siehe Protokoll.");
        break;
    case GeoEvent::Kind::Info:
        Log(e.text);
        break;
    }
}

void DrainEvents() {
    std::deque<GeoEvent> local;
    {
        std::lock_guard<std::mutex> lock(g_queueMutex);
        local.swap(g_queue);
    }
    for (auto& e : local) HandleEvent(e);
}

// Wird aus beliebigen Threads aufgerufen.
void PostGeoEvent(GeoEvent e) {
    {
        std::lock_guard<std::mutex> lock(g_queueMutex);
        g_queue.push_back(std::move(e));
    }
    if (HWND h = g_hwnd.load()) PostMessageW(h, WM_GEO_EVENT, 0, 0);
}

// ---- Hardware ---------------------------------------------------------------------------------

void StartHardwareScan() {
    if (g.hwBusy.exchange(true)) return;
    Log(L"Hardwareprüfung läuft …");
    g.hwThread = std::jthread([] {
        HardwareReport rep = ScanHardware();
        {
            std::lock_guard<std::mutex> lock(g_hwMutex);
            g_hwResult = std::move(rep);
        }
        if (HWND h = g_hwnd.load()) PostMessageW(h, WM_HW_DONE, 0, 0);
    });
}

void AddListRow(int row, const std::vector<std::wstring>& cols) {
    LVITEMW it{};
    it.mask = LVIF_TEXT;
    it.iItem = row;
    it.pszText = const_cast<wchar_t*>(cols[0].c_str());
    const int idx = static_cast<int>(SendMessageW(g.hList, LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&it)));
    for (size_t c = 1; c < cols.size(); ++c) {
        LVITEMW sub{};
        sub.iSubItem = static_cast<int>(c);
        sub.pszText = const_cast<wchar_t*>(cols[c].c_str());
        SendMessageW(g.hList, LVM_SETITEMTEXTW, idx, reinterpret_cast<LPARAM>(&sub));
    }
}

void OnHardwareDone() {
    std::optional<HardwareReport> rep;
    {
        std::lock_guard<std::mutex> lock(g_hwMutex);
        rep.swap(g_hwResult);
    }
    g.hwBusy = false;
    if (!rep) return;

    SendMessageW(g.hList, LVM_DELETEALLITEMS, 0, 0);
    int row = 0;
    for (const auto& d : rep->devices)
        AddListRow(row++, {d.role, d.name, d.status, d.driver, d.hardwareIds});
    AddListRow(row++, {L"Windows-Dienst", L"Geolocation-Dienst (lfsvc)", rep->serviceState, L"", L""});
    for (const auto& s : rep->sensors)
        AddListRow(row++, {L"Sensor-API (Standort)", s.name, s.state, s.typeText, s.manufacturer});

    Log(L"--- Hardwarebericht ---");
    for (const auto& line : rep->summary) Log(line);
    Log(L"--- Ende Hardwarebericht ---");
    SetStatusText(0, rep->sensorFound ? L"Sierra Location Sensor erkannt." : L"Sierra Location Sensor NICHT erkannt.");
}

// ---- Befehle ----------------------------------------------------------------------------------

void DoStart() {
    if (g.running || g.starting) return;
    g.starting = true;
    SetStatusText(0, L"Starte …");
    Log(std::format(L"Starte Tracking – Intervall {} ms, Genauigkeit: hoch (GNSS bevorzugt) …", g.intervalMs));
    UpdateButtons();
    g.geo->Start(g.intervalMs);
}

void DoStop() {
    g.geo->Stop();  // meldet Stopped-Ereignis
}

void DoExport(bool gpx) {
    if (g.track.empty()) {
        MessageBoxW(g.hwnd,
                    g.strict ? L"Es wurden noch keine bestätigten GNSS-Positionen aufgezeichnet.\n\nTipp: Im Strikt-Modus werden "
                               L"Netzwerk-/WLAN-Positionen nicht gespeichert."
                             : L"Es wurden noch keine Positionen aufgezeichnet.",
                    L"Export", MB_ICONINFORMATION | MB_OK);
        return;
    }
    SYSTEMTIME lt{};
    GetLocalTime(&lt);
    wchar_t file[MAX_PATH] = {};
    swprintf_s(file, L"gnss_%04d%02d%02d_%02d%02d%02d.%s", lt.wYear, lt.wMonth, lt.wDay, lt.wHour, lt.wMinute,
               lt.wSecond, gpx ? L"gpx" : L"csv");

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g.hwnd;
    static const wchar_t csvFilter[] =
        L"CSV international (Komma, Punkt) (*.csv)\0*.csv\0CSV für deutsches Excel (Semikolon, Komma) (*.csv)\0*.csv\0\0";
    static const wchar_t gpxFilter[] = L"GPX-Track (*.gpx)\0*.gpx\0\0";
    ofn.lpstrFilter = gpx ? gpxFilter : csvFilter;
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = gpx ? L"gpx" : L"csv";
    ofn.lpstrTitle = gpx ? L"Positionen als GPX exportieren" : L"Positionen als CSV exportieren";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (!GetSaveFileNameW(&ofn)) return;

    std::wstring err;
    const bool ok = gpx ? ExportGpx(file, g.track, err) : ExportCsv(file, g.track, ofn.nFilterIndex == 2, err);
    if (ok) {
        Log(std::format(L"{} Punkte exportiert nach: {}", g.track.size(), file));
        SetStatusText(0, L"Export erfolgreich.");
    } else {
        Log(L"FEHLER beim Export: " + err);
        MessageBoxW(g.hwnd, err.c_str(), L"Export fehlgeschlagen", MB_ICONERROR | MB_OK);
    }
}

BOOL CALLBACK ApplyThemeToChild(HWND h, LPARAM) {
    SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(h == g.hLog ? Theme::MonoFont() : Theme::UiFont()), TRUE);
    if (Theme::UseVisualStyles())
        SetWindowTheme(h, nullptr, nullptr);
    else
        SetWindowTheme(h, L"", L"");  // klassisches 3D-Aussehen
    return TRUE;
}

void ApplyTheme(ThemeId id) {
    g.theme = id;
    Theme::Set(id);
    EnumChildWindows(g.hwnd, ApplyThemeToChild, 0);
    const int cmd = id == ThemeId::WinXP ? CMD_THEME_XP : id == ThemeId::Win7 ? CMD_THEME_WIN7 : CMD_THEME_CLASSIC;
    CheckMenuRadioItem(g.hThemeMenu, CMD_THEME_XP, CMD_THEME_CLASSIC, cmd, MF_BYCOMMAND);
    SaveDword(L"Theme", static_cast<DWORD>(id));
    RedrawWindow(g.hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

void ShowAbout() {
    MessageBoxW(g.hwnd,
                L"DW5811e GNSS-Monitor\n\n"
                L"Liest Positionsdaten über Windows.Devices.Geolocation (C++/WinRT) und prüft für jede Messung "
                L"über Geocoordinate.PositionSource, ob sie wirklich von einem Satellitenempfänger stammt.\n\n"
                L"Es werden keine AT-Befehle gesendet und keine COM-Ports geöffnet.",
                L"Info", MB_ICONINFORMATION | MB_OK);
}

// ---- Fenster ------------------------------------------------------------------------------------

HWND MakeChild(DWORD exStyle, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id) {
    return CreateWindowExW(exStyle, cls, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), g.hwnd,
                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g.inst, nullptr);
}

void CreateControls() {
    struct Row {
        const wchar_t* label;
        int id;
    };
    const Row left[] = {{L"Breitengrad (Latitude):", IDC_VAL_LAT},   {L"Längengrad (Longitude):", IDC_VAL_LON},
                        {L"Höhe (Altitude):", IDC_VAL_ALT},          {L"Genauigkeit (horizontal):", IDC_VAL_ACC},
                        {L"Geschwindigkeit:", IDC_VAL_SPEED},        {L"Bewegungsrichtung:", IDC_VAL_HEADING},
                        {L"Zeitstempel (Ortszeit):", IDC_VAL_TIME},  {L"Alter der Messung:", IDC_VAL_AGE}};
    for (int i = 0; i < 8; ++i) {
        const int y = 104 + 25 * i;
        MakeChild(0, L"STATIC", left[i].label, SS_LEFT | SS_NOPREFIX, 28, y + 3, 134, 16, IDC_LABEL);
        MakeChild(WS_EX_CLIENTEDGE, L"EDIT", L"–", ES_READONLY | ES_AUTOHSCROLL, 164, y, 212, 21, left[i].id);
    }

    const Row right[] = {{L"Windows-Status:", IDC_VAL_STATUS}, {L"Fix-Bewertung:", IDC_VAL_FIXCLASS},
                         {L"Positionsquelle:", IDC_VAL_SOURCE}, {L"DOP (H / V / P):", IDC_VAL_DOP},
                         {L"Standortzugriff:", IDC_VAL_ACCESS}, {L"Messungen:", IDC_VAL_COUNT}};
    for (int i = 0; i < 6; ++i) {
        const int y = 104 + 25 * i;
        MakeChild(0, L"STATIC", right[i].label, SS_LEFT | SS_NOPREFIX, 416, y + 3, 134, 16, IDC_LABEL);
        MakeChild(WS_EX_CLIENTEDGE, L"EDIT", L"–", ES_READONLY | ES_AUTOHSCROLL, 554, y, 202, 21, right[i].id);
    }
    MakeChild(0, L"STATIC", L"Aktualisierungsintervall:", SS_LEFT | SS_NOPREFIX, 416, 104 + 25 * 6 + 3, 134, 16, IDC_LABEL);
    g.hCombo = MakeChild(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 554, 104 + 25 * 6, 202, 160,
                         IDC_CMB_INTERVAL);
    const wchar_t* items[] = {L"1 Sekunde", L"2 Sekunden", L"5 Sekunden", L"10 Sekunden", L"30 Sekunden", L"60 Sekunden"};
    int sel = 0;
    for (int i = 0; i < 6; ++i) {
        SendMessageW(g.hCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(items[i]));
        if (kIntervals[i] == g.intervalMs) sel = i;
    }
    SendMessageW(g.hCombo, CB_SETCURSEL, sel, 0);
    g.hChkStrict = MakeChild(0, L"BUTTON", L"Nur bestätigte GNSS-Fixes aufzeichnen", BS_AUTOCHECKBOX | WS_TABSTOP, 416,
                             104 + 25 * 7, 340, 20, IDC_CHK_STRICT);
    SendMessageW(g.hChkStrict, BM_SETCHECK, g.strict ? BST_CHECKED : BST_UNCHECKED, 0);

    // Hardware-Liste
    g.hList = MakeChild(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                        LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP, 24, 342, 732, 108, IDC_LIST_HW);
    SendMessageW(g.hList, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_LABELTIP);
    const wchar_t* heads[] = {L"Rolle", L"Gerät", L"Status", L"Treiber / Typ", L"Hardware-ID / Hersteller"};
    const int widths[] = {150, 190, 90, 130, 155};
    for (int i = 0; i < 5; ++i) {
        LVCOLUMNW col{};
        col.mask = LVCF_TEXT | LVCF_WIDTH;
        col.pszText = const_cast<wchar_t*>(heads[i]);
        col.cx = S(widths[i]);
        SendMessageW(g.hList, LVM_INSERTCOLUMNW, i, reinterpret_cast<LPARAM>(&col));
    }

    // Protokoll
    g.hLog = MakeChild(WS_EX_CLIENTEDGE, L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP,
                       24, 490, 732, 96, IDC_EDIT_LOG);
    SendMessageW(g.hLog, EM_LIMITTEXT, 1000000, 0);

    // Schaltflaechen (Owner-Draw => Design-abhaengige Darstellung)
    const struct {
        const wchar_t* text;
        int id;
    } buttons[] = {{L"Start", CMD_START},       {L"Stopp", CMD_STOP},         {L"Einmal abfragen", CMD_ONCE},
                   {L"CSV exportieren", CMD_CSV}, {L"GPX exportieren", CMD_GPX}, {L"Hardware prüfen", CMD_RESCAN}};
    for (int i = 0; i < 6; ++i) {
        HWND b = MakeChild(0, L"BUTTON", buttons[i].text, BS_OWNERDRAW | WS_TABSTOP, 12 + i * 120, 604, 112, 26,
                           buttons[i].id);
        Theme::AttachHover(b);
    }

    // Statusleiste
    g.hStatus = CreateWindowExW(0, STATUSCLASSNAMEW, nullptr, WS_CHILD | WS_VISIBLE | CCS_BOTTOM, 0, 0, 0, 0, g.hwnd,
                                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATUSBAR)), g.inst, nullptr);
    const int parts[] = {S(440), S(660), -1};
    SendMessageW(g.hStatus, SB_SETPARTS, 3, reinterpret_cast<LPARAM>(parts));
    SendMessageW(g.hStatus, WM_SIZE, 0, 0);
    SetStatusText(0, L"Bereit.");
    SetStatusText(1, L"Aufgezeichnet: 0 Punkte");
#if defined(_M_ARM64)
    SetStatusText(2, L"ARM64");
#elif defined(_M_X64)
    SetStatusText(2, L"x64");
#else
    SetStatusText(2, L"x86");
#endif
    UpdateButtons();
    EnableWindow(GetDlgItem(g.hwnd, CMD_STOP), FALSE);
}

HMENU BuildMenu() {
    HMENU bar = CreateMenu();
    HMENU file = CreatePopupMenu();
    AppendMenuW(file, MF_STRING, CMD_CSV, L"Positionen als &CSV exportieren …\tStrg+E");
    AppendMenuW(file, MF_STRING, CMD_GPX, L"Positionen als &GPX exportieren …\tStrg+G");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, CMD_CLEAR_TRACK, L"Aufzeichnung &leeren");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, CMD_EXIT, L"&Beenden\tAlt+F4");
    AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(file), L"&Datei");

    HMENU trk = CreatePopupMenu();
    AppendMenuW(trk, MF_STRING, CMD_START, L"&Start\tF5");
    AppendMenuW(trk, MF_STRING, CMD_STOP, L"S&topp\tF6");
    AppendMenuW(trk, MF_STRING, CMD_ONCE, L"&Einmal abfragen\tF7");
    AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(trk), L"&Tracking");

    g.hThemeMenu = CreatePopupMenu();
    AppendMenuW(g.hThemeMenu, MF_STRING, CMD_THEME_XP, L"Windows &XP (Luna)");
    AppendMenuW(g.hThemeMenu, MF_STRING, CMD_THEME_WIN7, L"Windows &7 (Aero)");
    AppendMenuW(g.hThemeMenu, MF_STRING, CMD_THEME_CLASSIC, L"Windows &Klassisch");
    HMENU view = CreatePopupMenu();
    AppendMenuW(view, MF_POPUP, reinterpret_cast<UINT_PTR>(g.hThemeMenu), L"&Design");
    AppendMenuW(view, MF_STRING, CMD_CLEAR_LOG, L"Protokoll &leeren");
    AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(view), L"&Ansicht");

    HMENU hw = CreatePopupMenu();
    AppendMenuW(hw, MF_STRING, CMD_RESCAN, L"Hardware neu &prüfen\tF9");
    AppendMenuW(hw, MF_STRING, CMD_LOC_SETTINGS, L"&Windows-Standorteinstellungen öffnen");
    AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(hw), L"&Hardware");

    HMENU help = CreatePopupMenu();
    AppendMenuW(help, MF_STRING, CMD_ABOUT, L"&Info …");
    AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(help), L"&Hilfe");
    return bar;
}

struct Indicator {
    COLORREF color;
    std::wstring line1, line2;
};

Indicator GetIndicator() {
    if (g.starting) return {RGB(230, 190, 30), L"Starte …", L"Berechtigung wird geprüft"};
    if (!g.running) return {RGB(150, 150, 150), L"Gestoppt", L"Tracking ist aus"};
    if (!IsFixCurrent()) return {RGB(210, 30, 30), L"Kein gültiger Fix", util::GeoStatusText(g.geoStatus)};
    const std::wstring acc = L"Genauigkeit ± " + util::FmtDe(g.last->accuracy, 0) + L" m";
    switch (g.lastClass) {
    case FixClass::ConfirmedGnss: return {RGB(40, 190, 60), L"GNSS-Fix gültig", acc};
    case FixClass::NonGnss:       return {RGB(240, 150, 20), L"Position – KEIN GNSS", L"Quelle: " + util::SourceText(g.last->source)};
    default:                      return {RGB(240, 150, 20), L"Position unbestätigt", acc};
    }
}

void PaintMain(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);

    FillRect(mem, &rc, Theme::BackgroundBrush());
    RECT banner{0, 0, rc.right, S(kBannerH)};
    Theme::PaintBanner(mem, banner, L"GNSS-Positionsmonitor",
                       L"Dell DW5811e Snapdragon X7 LTE  ·  Sierra Wireless Location Sensor");

    // Fix-Anzeige rechts im Banner
    const Indicator ind = GetIndicator();
    const int ledX = rc.right - S(250), ledY = S(30);
    Theme::PaintLed(mem, ledX, ledY, S(9), ind.color);
    HGDIOBJ oldFont = SelectObject(mem, Theme::BoldFont());
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, Theme::BannerText());
    TextOutW(mem, ledX + S(16), S(16), ind.line1.c_str(), static_cast<int>(ind.line1.size()));
    SelectObject(mem, Theme::UiFont());
    SetTextColor(mem, Theme::BannerSubText());
    TextOutW(mem, ledX + S(16), S(34), ind.line2.c_str(), static_cast<int>(ind.line2.size()));
    SelectObject(mem, oldFont);

    for (const auto& gr : kGroups) {
        RECT r = ScaledRect(gr.rc);
        Theme::PaintGroupBox(mem, r, gr.caption);
    }

    BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

COLORREF ValueColor(int id) {
    if (id == IDC_VAL_FIXCLASS || id == IDC_VAL_SOURCE) {
        switch (g.lastClass) {
        case FixClass::ConfirmedGnss: return RGB(0, 128, 0);
        case FixClass::NonGnss:       return RGB(200, 0, 0);
        case FixClass::Unverified:    return RGB(190, 100, 0);
        default:                      break;
        }
    }
    if (id == IDC_VAL_ACCESS && g.access == AccessState::Denied) return RGB(200, 0, 0);
    return RGB(0, 0, 0);
}

void OnTimer() {
    if (!g.running) return;
    const ULONGLONG now = GetTickCount64();
    if (g.last) {
        const ULONGLONG age = (now - g.lastRecvTick) / 1000;
        SetText(IDC_VAL_AGE, std::format(L"{} s", age));
        const ULONGLONG limit = std::max<ULONGLONG>(10, 3ull * g.intervalMs / 1000);
        if (age > limit && !g.staleLogged) {
            g.staleLogged = true;
            Log(std::format(L"Keine neue Position seit {} s – aktuell kein gültiger Fix.", age));
        }
    } else if (!g.noFixLogged && now - g.startTick > 30000) {
        g.noFixLogged = true;
        Log(L"Seit 30 s keine Position. Empfang prüfen (Antenne, Standort im Freien) und Windows-Standorteinstellungen kontrollieren.");
    }
    InvalidateBanner();
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        g.hwnd = hwnd;
        g_hwnd = hwnd;
        CreateControls();
        ApplyTheme(g.theme);
        SetTimer(hwnd, kTimerWatchdog, 1000, nullptr);
        Log(L"DW5811e GNSS-Monitor gestartet.");
        Log(L"Hinweis: Windows Geolocation kann statt GNSS auch WLAN-, Mobilfunk- oder IP-Ortung liefern. "
            L"Die Herkunft jeder Messung wird über Geocoordinate.PositionSource geprüft und angezeigt.");
        StartHardwareScan();
        return 0;

    case WM_ERASEBKGND:
        return 1;  // alles wird in WM_PAINT gezeichnet

    case WM_PAINT:
        PaintMain(hwnd);
        return 0;

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HDC dc = reinterpret_cast<HDC>(wp);
        const int id = GetDlgCtrlID(reinterpret_cast<HWND>(lp));
        if ((id >= kFirstValueId && id <= kLastValueId) || id == IDC_EDIT_LOG) {
            SetBkColor(dc, GetSysColor(COLOR_WINDOW));
            SetTextColor(dc, ValueColor(id));
            return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
        }
        SetBkColor(dc, Theme::Background());
        SetTextColor(dc, Theme::Text());
        return reinterpret_cast<LRESULT>(Theme::BackgroundBrush());
    }

    case WM_DRAWITEM: {
        const auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
        if (dis->CtlType == ODT_BUTTON) {
            Theme::DrawButton(*dis);
            return TRUE;
        }
        break;
    }

    case WM_COMMAND: {
        const int id = LOWORD(wp);
        const int code = HIWORD(wp);
        switch (id) {
        case CMD_START:  DoStart(); break;
        case CMD_STOP:   DoStop(); break;
        case CMD_ONCE:
            Log(L"Einmalige Positionsabfrage …");
            g.geo->QueryOnce();
            break;
        case CMD_CSV:    DoExport(false); break;
        case CMD_GPX:    DoExport(true); break;
        case CMD_RESCAN: StartHardwareScan(); break;
        case CMD_CLEAR_TRACK:
            g.track.clear();
            g.received = 0;
            g.rejected = 0;
            UpdateCountField();
            Log(L"Aufzeichnung geleert.");
            break;
        case CMD_CLEAR_LOG: SetWindowTextW(g.hLog, L""); break;
        case CMD_EXIT:      DestroyWindow(hwnd); break;
        case CMD_THEME_XP:      ApplyTheme(ThemeId::WinXP); break;
        case CMD_THEME_WIN7:    ApplyTheme(ThemeId::Win7); break;
        case CMD_THEME_CLASSIC: ApplyTheme(ThemeId::Classic); break;
        case CMD_LOC_SETTINGS:
            ShellExecuteW(hwnd, L"open", L"ms-settings:privacy-location", nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case CMD_ABOUT: ShowAbout(); break;
        case IDC_CMB_INTERVAL:
            if (code == CBN_SELCHANGE) {
                const int sel = static_cast<int>(SendMessageW(g.hCombo, CB_GETCURSEL, 0, 0));
                if (sel >= 0 && sel < 6) {
                    g.intervalMs = kIntervals[sel];
                    SaveDword(L"IntervalMs", g.intervalMs);
                    if (g.running) {  // neu starten, damit das Intervall gilt
                        g.running = false;
                        DoStart();
                    }
                }
            }
            break;
        case IDC_CHK_STRICT:
            if (code == BN_CLICKED) {
                g.strict = SendMessageW(g.hChkStrict, BM_GETCHECK, 0, 0) == BST_CHECKED;
                SaveDword(L"Strict", g.strict ? 1 : 0);
                Log(g.strict ? L"Strikt-Modus an: nur bestätigte GNSS-Fixes werden aufgezeichnet."
                             : L"Strikt-Modus aus: auch Netzwerk-/WLAN-Positionen werden aufgezeichnet.");
            }
            break;
        }
        return 0;
    }

    case WM_TIMER:
        if (wp == kTimerWatchdog) OnTimer();
        return 0;

    case WM_GEO_EVENT:
        DrainEvents();
        return 0;

    case WM_HW_DONE:
        OnHardwareDone();
        return 0;

    case WM_DESTROY:
        KillTimer(hwnd, kTimerWatchdog);
        g_hwnd = nullptr;
        g.geo.reset();
        if (g.hwThread.joinable()) g.hwThread.join();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int showCmd) {
    GeoService::InitRuntime();
    g.inst = inst;

    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_WIN95_CLASSES | ICC_BAR_CLASSES | ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    g.dpi = static_cast<int>(GetDpiForSystem());
    Theme::Init(g.dpi);
    g.theme = static_cast<ThemeId>(std::clamp<DWORD>(LoadDword(L"Theme", 0), 0, 2));
    g.strict = LoadDword(L"Strict", 1) != 0;
    const DWORD iv = LoadDword(L"IntervalMs", 1000);
    g.intervalMs = std::find(std::begin(kIntervals), std::end(kIntervals), iv) != std::end(kIntervals) ? iv : 1000;

    g.geo = std::make_unique<GeoService>(PostGeoEvent);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = wc.hIcon;
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    RECT r{0, 0, S(kClientW), S(kClientH)};
    HMENU menu = BuildMenu();
    AdjustWindowRectEx(&r, style, TRUE, 0);
    HWND hwnd = CreateWindowExW(0, kClassName, L"GNSS-Monitor – Dell DW5811e (Sierra Wireless)", style, CW_USEDEFAULT,
                                CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, menu, inst, nullptr);
    if (!hwnd) return 1;

    const ACCEL accels[] = {{FVIRTKEY, VK_F5, CMD_START},
                            {FVIRTKEY, VK_F6, CMD_STOP},
                            {FVIRTKEY, VK_F7, CMD_ONCE},
                            {FVIRTKEY, VK_F9, CMD_RESCAN},
                            {FVIRTKEY | FCONTROL, 'E', CMD_CSV},
                            {FVIRTKEY | FCONTROL, 'G', CMD_GPX}};
    g.accel = CreateAcceleratorTableW(const_cast<ACCEL*>(accels), static_cast<int>(std::size(accels)));

    ShowWindow(hwnd, showCmd);
    UpdateWindow(hwnd);

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (TranslateAcceleratorW(hwnd, g.accel, &m)) continue;
        if (IsDialogMessageW(hwnd, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }

    if (g.accel) DestroyAcceleratorTable(g.accel);
    Theme::Shutdown();
    GeoService::ShutdownRuntime();
    return static_cast<int>(m.wParam);
}
