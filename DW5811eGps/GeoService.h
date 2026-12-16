// GeoService.h - Kapselt Windows.Devices.Geolocation (C++/WinRT).
// Dieser Header enthaelt bewusst keine WinRT-Typen; die Implementierung steckt in GeoService.cpp.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include "Types.h"

class GeoService {
public:
    // Der Sink wird aus beliebigen Threads aufgerufen und muss thread-sicher sein
    // (die Oberflaeche stellt die Ereignisse in eine Warteschlange und sendet PostMessage).
    using EventSink = std::function<void(GeoEvent)>;

    explicit GeoService(EventSink sink);
    ~GeoService();
    GeoService(const GeoService&) = delete;
    GeoService& operator=(const GeoService&) = delete;

    // Muss einmal im UI-Thread vor der ersten Verwendung aufgerufen werden (STA).
    static void InitRuntime();
    static void ShutdownRuntime();

    // Startet das Live-Tracking (RequestAccessAsync -> Geolocator -> PositionChanged/StatusChanged).
    // Ein bereits laufendes Tracking wird ersetzt. Ergebnisse kommen als GeoEvent.
    void Start(std::uint32_t reportIntervalMs);

    // Beendet das Live-Tracking und meldet GeoEvent::Kind::Stopped.
    void Stop();

    // Fragt genau einmal eine frische Position ab (GetGeopositionAsync, Timeout 30 s).
    void QueryOnce();

    bool IsRunning() const;

    struct Impl;  // Implementierungsdetails (in GeoService.cpp)

private:
    std::shared_ptr<Impl> m_impl;
};
