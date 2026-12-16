// Util.cpp
#include "Util.h"

#include <algorithm>
#include <format>

namespace util {

std::wstring FmtDe(double value, int decimals) {
    std::wstring s = std::format(L"{:.{}f}", value, decimals);
    std::replace(s.begin(), s.end(), L'.', L',');
    return s;
}

static bool IsEmpty(const FILETIME& ft) { return ft.dwLowDateTime == 0 && ft.dwHighDateTime == 0; }

static bool ToLocal(const FILETIME& utc, SYSTEMTIME& st, SYSTEMTIME& lt) {
    if (IsEmpty(utc)) return false;
    if (!FileTimeToSystemTime(&utc, &st)) return false;
    return SystemTimeToTzSpecificLocalTime(nullptr, &st, &lt) != FALSE;
}

std::wstring LocalDateTime(const FILETIME& utc) {
    SYSTEMTIME st{}, lt{};
    if (!ToLocal(utc, st, lt)) return L"–";
    return std::format(L"{:02}.{:02}.{:04} {:02}:{:02}:{:02}", lt.wDay, lt.wMonth, lt.wYear,
                       lt.wHour, lt.wMinute, lt.wSecond);
}

std::string LocalIso(const FILETIME& utc) {
    SYSTEMTIME st{}, lt{};
    if (!ToLocal(utc, st, lt)) return {};
    return std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}", lt.wYear, lt.wMonth, lt.wDay,
                       lt.wHour, lt.wMinute, lt.wSecond);
}

std::string IsoUtc(const FILETIME& utc) {
    SYSTEMTIME st{};
    if (IsEmpty(utc) || !FileTimeToSystemTime(&utc, &st)) return {};
    return std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}.{:03}Z", st.wYear, st.wMonth, st.wDay,
                       st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
}

std::wstring NowTime() {
    SYSTEMTIME lt{};
    GetLocalTime(&lt);
    return std::format(L"{:02}:{:02}:{:02}", lt.wHour, lt.wMinute, lt.wSecond);
}

std::string ToUtf8(const std::wstring& s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring SourceText(PosSource s) {
    switch (s) {
    case PosSource::Satellite:  return L"Satellit (GNSS)";
    case PosSource::Cellular:   return L"Mobilfunk-Funkzellen";
    case PosSource::WiFi:       return L"WLAN-Ortung";
    case PosSource::IPAddress:  return L"IP-Adresse (grob)";
    case PosSource::Obfuscated: return L"Absichtlich verschleiert";
    case PosSource::Default:    return L"Standard-Anbieter (unbestimmt)";
    default:                    return L"Unbekannt (vom Treiber nicht gemeldet)";
    }
}

const char* SourceToken(PosSource s) {
    switch (s) {
    case PosSource::Satellite:  return "Satellite";
    case PosSource::Cellular:   return "Cellular";
    case PosSource::WiFi:       return "WiFi";
    case PosSource::IPAddress:  return "IPAddress";
    case PosSource::Obfuscated: return "Obfuscated";
    case PosSource::Default:    return "Default";
    default:                    return "Unknown";
    }
}

std::wstring FixClassText(FixClass c) {
    switch (c) {
    case FixClass::ConfirmedGnss: return L"GNSS-Fix bestätigt (Satellit)";
    case FixClass::NonGnss:       return L"KEIN GNSS – Netzwerk-/WLAN-Ortung";
    case FixClass::Unverified:    return L"Herkunft unbestätigt";
    default:                      return L"Keine Position";
    }
}

std::wstring GeoStatusText(GeoStatus s) {
    switch (s) {
    case GeoStatus::Ready:          return L"Bereit (Daten verfügbar)";
    case GeoStatus::Initializing:   return L"Initialisierung (Fix wird gesucht)";
    case GeoStatus::NoData:         return L"Keine Daten (kein Fix)";
    case GeoStatus::Disabled:       return L"Deaktiviert (Standortdienste aus)";
    case GeoStatus::NotInitialized: return L"Nicht initialisiert";
    case GeoStatus::NotAvailable:   return L"Nicht verfügbar (kein Sensor)";
    default:                        return L"Unbekannt";
    }
}

std::wstring AccessText(AccessState a) {
    switch (a) {
    case AccessState::Allowed:     return L"Erlaubt";
    case AccessState::Denied:      return L"Verweigert";
    case AccessState::Unspecified: return L"Nicht festgelegt";
    default:                       return L"Unbekannt";
    }
}

}  // namespace util
