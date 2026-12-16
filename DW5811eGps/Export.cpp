// Export.cpp
#include "Export.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>

#include "Util.h"

namespace {

std::string Num(double v, int decimals, bool germanDecimal) {
    std::string s = std::format("{:.{}f}", v, decimals);  // locale-unabhaengig, immer Punkt
    if (germanDecimal) std::replace(s.begin(), s.end(), '.', ',');
    return s;
}

std::string OptNum(const std::optional<double>& v, int decimals, bool germanDecimal) {
    return v ? Num(*v, decimals, germanDecimal) : std::string();
}

bool OpenOut(const std::wstring& path, std::ofstream& f, std::wstring& error) {
    f.open(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
    if (!f) {
        error = L"Datei kann nicht geschrieben werden: " + path;
        return false;
    }
    return true;
}

}  // namespace

bool ExportCsv(const std::wstring& path, const std::vector<PositionSample>& samples, bool germanExcel,
               std::wstring& error) {
    std::ofstream f;
    if (!OpenOut(path, f, error)) return false;

    const char sep = germanExcel ? ';' : ',';
    f << "\xEF\xBB\xBF";  // UTF-8-BOM, damit Excel die Datei korrekt erkennt

    const char* cols[] = {"Zeitstempel_UTC", "Zeitstempel_Lokal", "Breitengrad", "Laengengrad", "Hoehe_m",
                          "Genauigkeit_m", "Hoehengenauigkeit_m", "Geschwindigkeit_m_s", "Richtung_Grad",
                          "Quelle", "GNSS_bestaetigt", "HDOP", "VDOP", "PDOP"};
    for (size_t i = 0; i < std::size(cols); ++i) {
        if (i) f << sep;
        f << cols[i];
    }
    f << "\r\n";

    for (const auto& s : samples) {
        const bool de = germanExcel;
        f << util::IsoUtc(s.timestampUtc) << sep << util::LocalIso(s.timestampUtc) << sep
          << Num(s.latitude, 8, de) << sep << Num(s.longitude, 8, de) << sep << OptNum(s.altitude, 2, de) << sep
          << Num(s.accuracy, 1, de) << sep << OptNum(s.altitudeAccuracy, 1, de) << sep << OptNum(s.speed, 2, de)
          << sep << OptNum(s.heading, 1, de) << sep << util::SourceToken(s.source) << sep
          << (ClassifyFix(s) == FixClass::ConfirmedGnss ? "ja" : "nein") << sep << OptNum(s.hdop, 2, de) << sep
          << OptNum(s.vdop, 2, de) << sep << OptNum(s.pdop, 2, de) << "\r\n";
    }
    f.flush();
    if (!f.good()) {
        error = L"Fehler beim Schreiben der Datei: " + path;
        return false;
    }
    return true;
}

bool ExportGpx(const std::wstring& path, const std::vector<PositionSample>& samples, std::wstring& error) {
    std::ofstream f;
    if (!OpenOut(path, f, error)) return false;

    FILETIME now{};
    GetSystemTimeAsFileTime(&now);

    f << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<gpx version=\"1.1\" creator=\"DW5811e GNSS-Monitor\" "
         "xmlns=\"http://www.topografix.com/GPX/1/1\" "
         "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" "
         "xmlns:dw=\"urn:dw5811e-gnss-monitor:1\" "
         "xsi:schemaLocation=\"http://www.topografix.com/GPX/1/1 http://www.topografix.com/GPX/1/1/gpx.xsd\">\n";
    f << "  <metadata>\n    <name>DW5811e GNSS-Monitor Aufzeichnung</name>\n    <time>" << util::IsoUtc(now)
      << "</time>\n  </metadata>\n";
    f << "  <trk>\n    <name>DW5811e Aufzeichnung</name>\n    <trkseg>\n";

    for (const auto& s : samples) {
        f << "      <trkpt lat=\"" << Num(s.latitude, 8, false) << "\" lon=\"" << Num(s.longitude, 8, false) << "\">\n";
        if (s.altitude) f << "        <ele>" << Num(*s.altitude, 2, false) << "</ele>\n";
        const std::string t = util::IsoUtc(s.timestampUtc);
        if (!t.empty()) f << "        <time>" << t << "</time>\n";
        f << "        <src>" << util::SourceToken(s.source) << "</src>\n";
        if (s.hdop) f << "        <hdop>" << Num(*s.hdop, 2, false) << "</hdop>\n";
        if (s.vdop) f << "        <vdop>" << Num(*s.vdop, 2, false) << "</vdop>\n";
        if (s.pdop) f << "        <pdop>" << Num(*s.pdop, 2, false) << "</pdop>\n";
        f << "        <extensions>\n"
          << "          <dw:accuracy>" << Num(s.accuracy, 1, false) << "</dw:accuracy>\n";
        if (s.speed) f << "          <dw:speed>" << Num(*s.speed, 2, false) << "</dw:speed>\n";
        if (s.heading) f << "          <dw:heading>" << Num(*s.heading, 1, false) << "</dw:heading>\n";
        f << "          <dw:gnssConfirmed>" << (ClassifyFix(s) == FixClass::ConfirmedGnss ? "true" : "false")
          << "</dw:gnssConfirmed>\n        </extensions>\n      </trkpt>\n";
    }
    f << "    </trkseg>\n  </trk>\n</gpx>\n";
    f.flush();
    if (!f.good()) {
        error = L"Fehler beim Schreiben der Datei: " + path;
        return false;
    }
    return true;
}
