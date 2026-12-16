// Util.h - Formatierung und Textumwandlung
#pragma once

#include <windows.h>

#include <string>

#include "Types.h"

namespace util {

// Zahl mit Dezimalkomma, z. B. 48,1572841
std::wstring FmtDe(double value, int decimals);

// 15.12.2026 12:44:03 (Ortszeit); "-" bei leerem Zeitstempel
std::wstring LocalDateTime(const FILETIME& utc);

// 2026-12-15 12:44:03 (Ortszeit) fuer Exportdateien
std::string LocalIso(const FILETIME& utc);

// 2026-12-15T11:44:03.123Z (UTC) fuer Exportdateien
std::string IsoUtc(const FILETIME& utc);

// Aktuelle Ortszeit HH:MM:SS fuer das Protokoll
std::wstring NowTime();

std::string ToUtf8(const std::wstring& s);

std::wstring SourceText(PosSource s);
const char* SourceToken(PosSource s);  // englischer, stabiler Name fuer CSV/GPX
std::wstring FixClassText(FixClass c);
std::wstring GeoStatusText(GeoStatus s);
std::wstring AccessText(AccessState a);

}  // namespace util
