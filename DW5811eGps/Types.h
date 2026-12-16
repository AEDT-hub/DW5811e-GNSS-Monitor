// Types.h - gemeinsame Datentypen (reines Win32/STL, keine WinRT-Header)
#pragma once

#include <windows.h>

#include <optional>
#include <string>

// Herkunft einer Position, wie sie Windows (Geocoordinate.PositionSource) meldet.
enum class PosSource { Satellite, Cellular, WiFi, IPAddress, Obfuscated, Default, Unknown };

// Eine einzelne Positionsmessung.
struct PositionSample {
    double latitude = 0.0;                    // Grad, WGS84
    double longitude = 0.0;                   // Grad, WGS84
    std::optional<double> altitude;           // Meter (nur wenn der Treiber eine Höhe liefert)
    double accuracy = 0.0;                    // horizontale Genauigkeit in Metern
    std::optional<double> altitudeAccuracy;   // vertikale Genauigkeit in Metern
    std::optional<double> speed;              // Meter pro Sekunde
    std::optional<double> heading;            // Grad, 0 = Nord
    std::optional<double> hdop, vdop, pdop;   // Dilution of Precision (nur bei Satellitendaten)
    PosSource source = PosSource::Unknown;
    FILETIME timestampUtc{};                  // Zeitstempel der Messung laut Windows (UTC)
    ULONGLONG receivedTick = 0;               // GetTickCount64() beim Empfang in der App
};

// Bewertung einer Position hinsichtlich der Frage "stammt sie vom GNSS-Empfaenger?"
enum class FixClass {
    None,           // keine Position
    ConfirmedGnss,  // Windows meldet Satellit (oder Satellitendaten liegen vor)
    Unverified,     // Quelle unbekannt/Standard - Herkunft nicht pruefbar
    NonGnss         // WLAN, Mobilfunkzellen, IP-Adresse oder verschleiert
};

inline FixClass ClassifyFix(const PositionSample& p) {
    if (p.source == PosSource::Satellite) return FixClass::ConfirmedGnss;
    if (p.hdop || p.vdop || p.pdop) return FixClass::ConfirmedGnss;  // Satellitendaten => GNSS
    switch (p.source) {
    case PosSource::Cellular:
    case PosSource::WiFi:
    case PosSource::IPAddress:
    case PosSource::Obfuscated:
        return FixClass::NonGnss;
    default:
        return FixClass::Unverified;
    }
}

// Status des Windows-Ortungsdienstes (Geolocator.LocationStatus / StatusChanged).
enum class GeoStatus { Ready, Initializing, NoData, Disabled, NotInitialized, NotAvailable, Unknown };

// Ergebnis von Geolocator.RequestAccessAsync().
enum class AccessState { Unknown, Allowed, Denied, Unspecified };

// Ereignis, das der GeoService (aus beliebigen Threads) an die Oberflaeche meldet.
struct GeoEvent {
    enum class Kind { Position, Status, Access, Started, Stopped, Error, Info };
    Kind kind = Kind::Info;
    PositionSample position;
    GeoStatus status = GeoStatus::Unknown;
    AccessState access = AccessState::Unknown;
    std::wstring text;
};
