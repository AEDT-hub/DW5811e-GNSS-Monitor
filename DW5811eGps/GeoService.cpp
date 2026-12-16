// GeoService.cpp - Windows.Devices.Geolocation per C++/WinRT.
//
// Ablauf:
//   Start():  RequestAccessAsync -> Geolocator (DesiredAccuracy=High, ReportInterval)
//             -> PositionChanged / StatusChanged abonnieren -> einmal GetGeopositionAsync
//   Alle Ergebnisse werden als GeoEvent an den Sink gegeben. Die Oberflaeche stellt sie in eine
//   Warteschlange und marshalt sie per PostMessage in den UI-Thread.
//
// Herkunft der Position:
//   Geocoordinate.PositionSource (Satellite / WiFi / Cellular / IPAddress / ...) und
//   Geocoordinate.SatelliteData (HDOP/VDOP/PDOP) sind der dokumentierte Weg, um zu erkennen,
//   ob Windows die Position wirklich von einem Satellitenempfaenger bekommen hat.

#include "GeoService.h"

#include <unknwn.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Devices.Geolocation.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <mutex>

#pragma comment(lib, "windowsapp.lib")

namespace geo = winrt::Windows::Devices::Geolocation;

struct GeoService::Impl {
    EventSink sink;
    std::mutex mutex;  // schuetzt locator + Tokens
    geo::Geolocator locator{nullptr};
    winrt::event_token posToken{};
    winrt::event_token statusToken{};
    std::atomic<std::uint64_t> generation{0};  // erhoeht bei Start/Stop => verwirft veraltete Ergebnisse
    std::atomic<bool> running{false};
    std::atomic<bool> closed{false};

    void Emit(GeoEvent e) const {
        if (closed.load() || !sink) return;
        try {
            sink(std::move(e));
        } catch (...) {
            // Der Sink darf nie eine Ausnahme in WinRT-Threads werfen.
        }
    }
};

namespace {

using winrt::Windows::Foundation::IReference;

PosSource MapSource(geo::PositionSource s) {
    switch (s) {
    case geo::PositionSource::Satellite:  return PosSource::Satellite;
    case geo::PositionSource::Cellular:   return PosSource::Cellular;
    case geo::PositionSource::WiFi:       return PosSource::WiFi;
    case geo::PositionSource::IPAddress:  return PosSource::IPAddress;
    case geo::PositionSource::Obfuscated: return PosSource::Obfuscated;
    case geo::PositionSource::Default:    return PosSource::Default;
    default:                              return PosSource::Unknown;
    }
}

GeoStatus MapStatus(geo::PositionStatus s) {
    switch (s) {
    case geo::PositionStatus::Ready:          return GeoStatus::Ready;
    case geo::PositionStatus::Initializing:   return GeoStatus::Initializing;
    case geo::PositionStatus::NoData:         return GeoStatus::NoData;
    case geo::PositionStatus::Disabled:       return GeoStatus::Disabled;
    case geo::PositionStatus::NotInitialized: return GeoStatus::NotInitialized;
    case geo::PositionStatus::NotAvailable:   return GeoStatus::NotAvailable;
    default:                                  return GeoStatus::Unknown;
    }
}

AccessState MapAccess(geo::GeolocationAccessStatus s) {
    switch (s) {
    case geo::GeolocationAccessStatus::Allowed: return AccessState::Allowed;
    case geo::GeolocationAccessStatus::Denied:  return AccessState::Denied;
    default:                                    return AccessState::Unspecified;
    }
}

std::optional<double> OptDouble(IReference<double> const& r) {
    if (r) {
        const double v = r.Value();
        if (std::isfinite(v)) return v;
    }
    return std::nullopt;
}

// Wandelt eine Geocoordinate in unser PositionSample um.
PositionSample ToSample(geo::Geocoordinate const& c) {
    PositionSample s;
    const auto p = c.Point().Position();
    s.latitude = p.Latitude;
    s.longitude = p.Longitude;
    s.accuracy = c.Accuracy();
    s.altitudeAccuracy = OptDouble(c.AltitudeAccuracy());
    // BasicGeoposition.Altitude ist immer gefuellt (oft 0). Nur als "vorhanden" werten,
    // wenn eine Hoehengenauigkeit gemeldet wird oder der Wert ungleich 0 ist.
    if (s.altitudeAccuracy || (std::isfinite(p.Altitude) && p.Altitude != 0.0)) s.altitude = p.Altitude;
    s.speed = OptDouble(c.Speed());
    s.heading = OptDouble(c.Heading());
    s.source = MapSource(c.PositionSource());

    if (auto sd = c.SatelliteData()) {
        s.hdop = OptDouble(sd.HorizontalDilutionOfPrecision());
        s.vdop = OptDouble(sd.VerticalDilutionOfPrecision());
        s.pdop = OptDouble(sd.PositionDilutionOfPrecision());
    }

    // winrt::clock zaehlt 100-ns-Ticks seit 1601-01-01 UTC - identisch mit FILETIME.
    const std::int64_t ticks = c.Timestamp().time_since_epoch().count();
    s.timestampUtc.dwLowDateTime = static_cast<DWORD>(static_cast<std::uint64_t>(ticks) & 0xFFFFFFFFull);
    s.timestampUtc.dwHighDateTime = static_cast<DWORD>(static_cast<std::uint64_t>(ticks) >> 32);
    return s;
}

std::wstring DescribeError(winrt::hresult_error const& e, const wchar_t* context) {
    const auto code = static_cast<std::uint32_t>(static_cast<std::int32_t>(e.code()));
    std::wstring msg = std::format(L"{} (HRESULT 0x{:08X}): {}", context, code, std::wstring(e.message().c_str()));
    while (!msg.empty() && (msg.back() == L'\r' || msg.back() == L'\n' || msg.back() == L' ')) msg.pop_back();
    if (code == 0x80070005u) {  // E_ACCESSDENIED
        msg += L" – Standortzugriff blockiert. Windows-Einstellungen > Datenschutz & Sicherheit > Standort: "
               L"\"Standortdienste\" und \"Desktop-Apps den Zugriff auf Ihren Standort erlauben\" aktivieren.";
    } else if (code == 0x800705B4u) {  // ERROR_TIMEOUT
        msg += L" – Zeitüberschreitung: kein Fix innerhalb von 30 s (Empfang prüfen, ggf. ins Freie gehen).";
    }
    return msg;
}

void EmitError(GeoService::Impl& impl, const std::wstring& text) {
    GeoEvent ev;
    ev.kind = GeoEvent::Kind::Error;
    ev.text = text;
    impl.Emit(std::move(ev));
}

// Haengt eine Positionsmeldung an.
void EmitPosition(GeoService::Impl& impl, geo::Geoposition const& pos, const wchar_t* info) {
    GeoEvent ev;
    ev.kind = GeoEvent::Kind::Position;
    ev.position = ToSample(pos.Coordinate());
    ev.text = info ? info : L"";
    impl.Emit(std::move(ev));
}

// Coroutine: laeuft im UI-Thread los (STA). Nach co_await wird dank C++/WinRT wieder im
// urspruenglichen Apartment fortgesetzt, ohne den Message-Loop zu blockieren.
winrt::fire_and_forget StartAsync(std::shared_ptr<GeoService::Impl> impl, std::uint32_t intervalMs,
                                  std::uint64_t gen) {
    try {
        // 1) Berechtigung pruefen.
        const auto access = co_await geo::Geolocator::RequestAccessAsync();
        if (impl->generation.load() != gen) co_return;

        {
            GeoEvent ev;
            ev.kind = GeoEvent::Kind::Access;
            ev.access = MapAccess(access);
            impl->Emit(std::move(ev));
        }
        if (access != geo::GeolocationAccessStatus::Allowed) {
            EmitError(*impl,
                      L"Standortzugriff nicht erlaubt. Windows-Einstellungen > Datenschutz & Sicherheit > Standort: "
                      L"\"Standortdienste\" und \"Desktop-Apps den Zugriff auf Ihren Standort erlauben\" aktivieren.");
            GeoEvent st;
            st.kind = GeoEvent::Kind::Stopped;
            impl->Emit(std::move(st));
            co_return;
        }

        // 2) Geolocator konfigurieren. DesiredAccuracy=High fordert den genauesten Anbieter (GNSS) an.
        geo::Geolocator loc;
        loc.DesiredAccuracy(geo::PositionAccuracy::High);
        loc.ReportInterval(intervalMs);

        std::weak_ptr<GeoService::Impl> weak = impl;
        const winrt::event_token posToken = loc.PositionChanged(
            [weak, gen](geo::Geolocator const&, geo::PositionChangedEventArgs const& args) {
                auto self = weak.lock();
                if (!self || self->generation.load() != gen) return;
                try {
                    EmitPosition(*self, args.Position(), nullptr);
                } catch (winrt::hresult_error const& e) {
                    EmitError(*self, DescribeError(e, L"PositionChanged"));
                }
            });
        const winrt::event_token statusToken = loc.StatusChanged(
            [weak, gen](geo::Geolocator const&, geo::StatusChangedEventArgs const& args) {
                auto self = weak.lock();
                if (!self || self->generation.load() != gen) return;
                GeoEvent ev;
                ev.kind = GeoEvent::Kind::Status;
                ev.status = MapStatus(args.Status());
                self->Emit(std::move(ev));
            });

        {
            std::lock_guard<std::mutex> lock(impl->mutex);
            if (impl->generation.load() != gen) {  // waehrenddessen gestoppt
                loc.PositionChanged(posToken);
                loc.StatusChanged(statusToken);
                co_return;
            }
            impl->locator = loc;
            impl->posToken = posToken;
            impl->statusToken = statusToken;
            impl->running = true;
        }

        {
            GeoEvent ev;
            ev.kind = GeoEvent::Kind::Started;
            impl->Emit(std::move(ev));
            GeoEvent st;
            st.kind = GeoEvent::Kind::Status;
            st.status = MapStatus(loc.LocationStatus());
            impl->Emit(std::move(st));
        }

        // 3) Sofort eine frische Position anfordern (statt auf das erste PositionChanged zu warten).
        try {
            const auto pos = co_await loc.GetGeopositionAsync(std::chrono::seconds(0), std::chrono::seconds(30));
            if (impl->generation.load() == gen) EmitPosition(*impl, pos, L"Erste Abfrage");
        } catch (winrt::hresult_error const& e) {
            if (impl->generation.load() == gen) {
                EmitError(*impl, DescribeError(e, L"Erste Positionsabfrage"));
                GeoEvent info;
                info.kind = GeoEvent::Kind::Info;
                info.text = L"Das Tracking läuft weiter und meldet die Position, sobald ein Fix vorliegt.";
                impl->Emit(std::move(info));
            }
        }
    } catch (winrt::hresult_error const& e) {
        EmitError(*impl, DescribeError(e, L"Start des Trackings"));
        GeoEvent st;
        st.kind = GeoEvent::Kind::Stopped;
        impl->Emit(std::move(st));
    } catch (std::exception const&) {
        EmitError(*impl, L"Unerwarteter Fehler beim Start (C++-Ausnahme).");
    }
}

winrt::fire_and_forget QueryOnceAsync(std::shared_ptr<GeoService::Impl> impl) {
    try {
        const auto access = co_await geo::Geolocator::RequestAccessAsync();
        {
            GeoEvent ev;
            ev.kind = GeoEvent::Kind::Access;
            ev.access = MapAccess(access);
            impl->Emit(std::move(ev));
        }
        if (access != geo::GeolocationAccessStatus::Allowed) {
            EmitError(*impl, L"Standortzugriff nicht erlaubt (siehe Windows-Einstellungen > Datenschutz > Standort).");
            co_return;
        }
        geo::Geolocator loc;
        loc.DesiredAccuracy(geo::PositionAccuracy::High);
        const auto pos = co_await loc.GetGeopositionAsync(std::chrono::seconds(0), std::chrono::seconds(30));
        EmitPosition(*impl, pos, L"Einmalige Abfrage");
        GeoEvent st;
        st.kind = GeoEvent::Kind::Status;
        st.status = MapStatus(loc.LocationStatus());
        impl->Emit(std::move(st));
    } catch (winrt::hresult_error const& e) {
        EmitError(*impl, DescribeError(e, L"Einmalige Abfrage"));
    } catch (std::exception const&) {
        EmitError(*impl, L"Unerwarteter Fehler (C++-Ausnahme).");
    }
}

// Entfernt Handler und Geolocator (mutex muss gehalten werden).
void ReleaseLocatorLocked(GeoService::Impl& impl) {
    if (impl.locator) {
        try {
            impl.locator.PositionChanged(impl.posToken);
            impl.locator.StatusChanged(impl.statusToken);
        } catch (...) {
        }
        impl.locator = nullptr;
    }
    impl.running = false;
}

}  // namespace

GeoService::GeoService(EventSink sink) : m_impl(std::make_shared<Impl>()) { m_impl->sink = std::move(sink); }

GeoService::~GeoService() {
    m_impl->closed = true;
    ++m_impl->generation;
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    ReleaseLocatorLocked(*m_impl);
}

void GeoService::InitRuntime() { winrt::init_apartment(winrt::apartment_type::single_threaded); }

void GeoService::ShutdownRuntime() { winrt::uninit_apartment(); }

void GeoService::Start(std::uint32_t reportIntervalMs) {
    {
        std::lock_guard<std::mutex> lock(m_impl->mutex);
        ++m_impl->generation;  // laufendes Tracking/Ausstehende Starts verwerfen
        ReleaseLocatorLocked(*m_impl);
    }
    const std::uint64_t gen = m_impl->generation.load();
    StartAsync(m_impl, reportIntervalMs, gen);
}

void GeoService::Stop() {
    {
        std::lock_guard<std::mutex> lock(m_impl->mutex);
        ++m_impl->generation;
        ReleaseLocatorLocked(*m_impl);
    }
    GeoEvent ev;
    ev.kind = GeoEvent::Kind::Stopped;
    m_impl->Emit(std::move(ev));
}

void GeoService::QueryOnce() { QueryOnceAsync(m_impl); }

bool GeoService::IsRunning() const { return m_impl->running.load(); }
