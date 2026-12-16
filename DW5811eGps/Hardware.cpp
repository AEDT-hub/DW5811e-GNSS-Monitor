// Hardware.cpp
#include "Hardware.h"

#include <windows.h>
#include <initguid.h>  // definiert die GUIDs aus devpkey.h und sensors.h in dieser Uebersetzungseinheit
#include <setupapi.h>
#include <cfgmgr32.h>
#include <devpkey.h>
#include <sensorsapi.h>
#include <sensors.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwctype>
#include <format>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "cfgmgr32.lib")
#pragma comment(lib, "sensorsapi.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")

namespace {

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

bool ContainsI(const std::wstring& hay, const wchar_t* needle) {
    return Lower(hay).find(Lower(needle)) != std::wstring::npos;
}

// Liest eine REG_SZ- oder REG_MULTI_SZ-Geraeteeigenschaft (SPDRP_*) als Stringliste.
std::vector<std::wstring> RegMulti(HDEVINFO h, SP_DEVINFO_DATA& d, DWORD prop) {
    DWORD type = 0, size = 0;
    SetupDiGetDeviceRegistryPropertyW(h, &d, prop, &type, nullptr, 0, &size);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) return {};
    std::vector<BYTE> buf(size + sizeof(wchar_t), 0);
    if (!SetupDiGetDeviceRegistryPropertyW(h, &d, prop, &type, buf.data(), size, nullptr)) return {};
    std::vector<std::wstring> out;
    const wchar_t* p = reinterpret_cast<const wchar_t*>(buf.data());
    const wchar_t* end = p + size / sizeof(wchar_t);
    while (p < end && *p) {
        out.emplace_back(p);
        p += wcslen(p) + 1;
    }
    return out;
}

std::wstring RegString(HDEVINFO h, SP_DEVINFO_DATA& d, DWORD prop) {
    auto v = RegMulti(h, d, prop);
    return v.empty() ? std::wstring() : v.front();
}

// Liest eine Geraeteeigenschaft vom Typ String (DEVPKEY_*).
std::wstring PropString(HDEVINFO h, SP_DEVINFO_DATA& d, const DEVPROPKEY& key) {
    DEVPROPTYPE type = 0;
    DWORD size = 0;
    SetupDiGetDevicePropertyW(h, &d, &key, &type, nullptr, 0, &size, 0);
    if (size == 0) return {};
    std::vector<BYTE> buf(size);
    if (!SetupDiGetDevicePropertyW(h, &d, &key, &type, buf.data(), size, &size, 0) || type != DEVPROP_TYPE_STRING)
        return {};
    std::wstring s(reinterpret_cast<const wchar_t*>(buf.data()), size / sizeof(wchar_t));
    while (!s.empty() && s.back() == L'\0') s.pop_back();
    return s;
}

std::wstring PropDate(HDEVINFO h, SP_DEVINFO_DATA& d, const DEVPROPKEY& key) {
    DEVPROPTYPE type = 0;
    FILETIME ft{};
    DWORD size = sizeof(ft);
    if (!SetupDiGetDevicePropertyW(h, &d, &key, &type, reinterpret_cast<PBYTE>(&ft), size, &size, 0) ||
        type != DEVPROP_TYPE_FILETIME)
        return {};
    SYSTEMTIME st{};
    if (!FileTimeToSystemTime(&ft, &st)) return {};
    return std::format(L"{:02}.{:02}.{:04}", st.wDay, st.wMonth, st.wYear);
}

std::wstring ClassRole(const std::wstring& cls) {
    if (_wcsicmp(cls.c_str(), L"Net") == 0) return L"Mobilfunk-Adapter (MBIM)";
    if (_wcsicmp(cls.c_str(), L"Ports") == 0) return L"COM-Port (nur Anzeige)";
    if (_wcsicmp(cls.c_str(), L"Modem") == 0) return L"Modem-Schnittstelle";
    if (_wcsicmp(cls.c_str(), L"USB") == 0) return L"USB-Gerät / Verbundgerät";
    return L"Modem-Schnittstelle (" + (cls.empty() ? std::wstring(L"ohne Klasse") : cls) + L")";
}

// Durchsucht alle vorhandenen Geraete nach DW5811e (USB VID_413C/PID_81B6) und Sierra-Location-Sensor.
void ScanDevices(HardwareReport& rep) {
    HDEVINFO h = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (h == INVALID_HANDLE_VALUE) {
        rep.summary.push_back(std::format(L"FEHLER: Geräteliste (SetupAPI) nicht lesbar, Fehlercode {}.", GetLastError()));
        return;
    }

    SP_DEVINFO_DATA d{};
    d.cbSize = sizeof(d);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(h, i, &d); ++i) {
        const auto ids = RegMulti(h, d, SPDRP_HARDWAREID);
        bool isModem = false, isSensor = false;
        std::wstring joined;
        for (const auto& id : ids) {
            if (ContainsI(id, L"VID_413C&PID_81B6")) isModem = true;
            if (ContainsI(id, L"SWLOCRM")) isSensor = true;
            if (!joined.empty()) joined += L"; ";
            joined += id;
        }
        const std::wstring cls = RegString(h, d, SPDRP_CLASS);
        const std::wstring mfg = RegString(h, d, SPDRP_MFG);
        if (!isSensor && ContainsI(cls, L"Sensor") && ContainsI(mfg, L"Sierra")) isSensor = true;
        if (!isModem && !isSensor) continue;

        DeviceEntry e;
        e.isModem = isModem && !isSensor;
        e.isSensor = isSensor;
        e.hardwareIds = joined;
        e.className = cls;
        e.manufacturer = mfg;
        e.name = RegString(h, d, SPDRP_FRIENDLYNAME);
        if (e.name.empty()) e.name = RegString(h, d, SPDRP_DEVICEDESC);
        wchar_t inst[MAX_DEVICE_ID_LEN] = {};
        if (SetupDiGetDeviceInstanceIdW(h, &d, inst, MAX_DEVICE_ID_LEN, nullptr)) e.instanceId = inst;
        e.role = isSensor ? L"Location Sensor (Sierra Wireless)" : ClassRole(cls);

        ULONG status = 0, problem = 0;
        if (CM_Get_DevNode_Status(&status, &problem, d.DevInst, 0) == CR_SUCCESS)
            e.status = problem == 0 ? L"OK" : std::format(L"Problem (Code {})", problem);
        else
            e.status = L"unbekannt";

        const std::wstring prov = PropString(h, d, DEVPKEY_Device_DriverProvider);
        const std::wstring ver = PropString(h, d, DEVPKEY_Device_DriverVersion);
        const std::wstring date = PropDate(h, d, DEVPKEY_Device_DriverDate);
        if (!ver.empty()) e.driver = (prov.empty() ? L"" : prov + L" ") + ver + (date.empty() ? L"" : L" (" + date + L")");

        rep.devices.push_back(std::move(e));
    }
    SetupDiDestroyDeviceInfoList(h);

    // Sortierung: Sensor zuerst, dann Netzwerkadapter, dann Rest nach Instanz-ID.
    std::stable_sort(rep.devices.begin(), rep.devices.end(), [](const DeviceEntry& a, const DeviceEntry& b) {
        auto rank = [](const DeviceEntry& x) {
            if (x.isSensor) return 0;
            if (_wcsicmp(x.className.c_str(), L"Net") == 0) return 1;
            return 2;
        };
        if (rank(a) != rank(b)) return rank(a) < rank(b);
        return a.instanceId < b.instanceId;
    });

    for (const auto& e : rep.devices) {
        if (e.isSensor) rep.sensorFound = true;
        if (e.isModem) rep.modemFound = true;
    }
}

std::wstring ServiceState(const wchar_t* name) {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return L"unbekannt (Dienststeuerung nicht erreichbar)";
    std::wstring r;
    if (SC_HANDLE svc = OpenServiceW(scm, name, SERVICE_QUERY_STATUS)) {
        SERVICE_STATUS ss{};
        if (QueryServiceStatus(svc, &ss)) {
            switch (ss.dwCurrentState) {
            case SERVICE_RUNNING:          r = L"Läuft (Running)"; break;
            case SERVICE_STOPPED:          r = L"Gestoppt (Stopped)"; break;
            case SERVICE_START_PENDING:    r = L"Startet"; break;
            case SERVICE_STOP_PENDING:     r = L"Wird beendet"; break;
            case SERVICE_PAUSED:           r = L"Pausiert"; break;
            default:                       r = std::format(L"Zustand {}", ss.dwCurrentState); break;
            }
        } else {
            r = L"Status nicht lesbar";
        }
        CloseServiceHandle(svc);
    } else {
        r = L"nicht gefunden / kein Zugriff";
    }
    CloseServiceHandle(scm);
    return r;
}

std::wstring RegStr(HKEY root, const wchar_t* key, const wchar_t* value) {
    wchar_t buf[128] = {};
    DWORD cb = sizeof(buf) - sizeof(wchar_t);
    if (RegGetValueW(root, key, value, RRF_RT_REG_SZ, nullptr, buf, &cb) != ERROR_SUCCESS) return {};
    return buf;
}

DWORD RegDword(HKEY root, const wchar_t* key, const wchar_t* value) {
    DWORD v = 0, cb = sizeof(v);
    if (RegGetValueW(root, key, value, RRF_RT_REG_DWORD, nullptr, &v, &cb) != ERROR_SUCCESS) return 0;
    return v;
}

constexpr const wchar_t* kConsentKey =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\location";
constexpr const wchar_t* kConsentKeyDesktop =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\location\\NonPackaged";

std::wstring ConsentText(HKEY root, const wchar_t* key) {
    std::wstring v = RegStr(root, key, L"Value");
    return v.empty() ? L"(nicht gesetzt)" : v;
}

const wchar_t* ArchName(USHORT machine) {
    switch (machine) {
    case IMAGE_FILE_MACHINE_AMD64: return L"x64";
    case IMAGE_FILE_MACHINE_ARM64: return L"ARM64";
    case IMAGE_FILE_MACHINE_I386:  return L"x86";
    default:                       return L"unbekannt";
    }
}

std::wstring GuidToString(const GUID& g) {
    return std::format(L"{{{:08X}-{:04X}-{:04X}-{:02X}{:02X}-{:02X}{:02X}{:02X}{:02X}{:02X}{:02X}}}", g.Data1, g.Data2,
                       g.Data3, g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6],
                       g.Data4[7]);
}

std::wstring SensorTypeText(const GUID& t, bool& isGps) {
    isGps = false;
    if (IsEqualGUID(t, SENSOR_TYPE_LOCATION_GPS)) { isGps = true; return L"GPS / GNSS (Satellit)"; }
    if (IsEqualGUID(t, SENSOR_TYPE_LOCATION_STATIC)) return L"Statischer Standort";
    if (IsEqualGUID(t, SENSOR_TYPE_LOCATION_LOOKUP)) return L"Lookup (IP/Netzwerk)";
    if (IsEqualGUID(t, SENSOR_TYPE_LOCATION_TRIANGULATION)) return L"Triangulation (WLAN/Funkzellen)";
    if (IsEqualGUID(t, SENSOR_TYPE_LOCATION_DEAD_RECKONING)) return L"Koppelnavigation";
    if (IsEqualGUID(t, SENSOR_TYPE_LOCATION_OTHER)) return L"Sonstiger Standortsensor";
    return GuidToString(t);
}

const wchar_t* SensorStateText(SensorState s) {
    switch (s) {
    case SENSOR_STATE_READY:         return L"Bereit";
    case SENSOR_STATE_NOT_AVAILABLE: return L"Nicht verfügbar";
    case SENSOR_STATE_NO_DATA:       return L"Keine Daten";
    case SENSOR_STATE_INITIALIZING:  return L"Initialisierung";
    case SENSOR_STATE_ACCESS_DENIED: return L"Zugriff verweigert";
    case SENSOR_STATE_ERROR:         return L"Fehler";
    default:                         return L"unbekannt";
    }
}

std::wstring TakeBstr(BSTR& b) {
    std::wstring s = b ? std::wstring(b, SysStringLen(b)) : std::wstring();
    if (b) SysFreeString(b);
    b = nullptr;
    return s;
}

// Listet die Standortsensoren laut Windows-Sensor-API auf (dokumentiert, nur lesend).
void ScanSensors(HardwareReport& rep) {
    const HRESULT hrCo = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool needUninit = SUCCEEDED(hrCo);
    {
        Microsoft::WRL::ComPtr<ISensorManager> mgr;
        HRESULT hr = CoCreateInstance(__uuidof(SensorManager), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&mgr));
        if (FAILED(hr)) {
            rep.summary.push_back(std::format(L"Sensor-API nicht verfügbar (HRESULT 0x{:08X}).", static_cast<unsigned>(hr)));
        } else {
            Microsoft::WRL::ComPtr<ISensorCollection> col;
            hr = mgr->GetSensorsByCategory(SENSOR_CATEGORY_LOCATION, &col);
            ULONG count = 0;
            if (SUCCEEDED(hr) && col) col->GetCount(&count);
            for (ULONG i = 0; i < count; ++i) {
                Microsoft::WRL::ComPtr<ISensor> s;
                if (FAILED(col->GetAt(i, &s)) || !s) continue;
                SENSOR_TYPE_ID type{};
                s->GetType(&type);
                BSTR name = nullptr;
                s->GetFriendlyName(&name);
                std::wstring manufacturer;
                PROPVARIANT pv;
                PropVariantInit(&pv);
                if (SUCCEEDED(s->GetProperty(SENSOR_PROPERTY_MANUFACTURER, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal)
                    manufacturer = pv.pwszVal;
                PropVariantClear(&pv);
                SensorState state = SENSOR_STATE_ERROR;
                s->GetState(&state);

                SensorEntry e;
                e.name = TakeBstr(name);
                e.manufacturer = manufacturer;
                e.typeText = SensorTypeText(type, e.isGps);
                e.state = SensorStateText(state);
                e.isSierra = ContainsI(e.name, L"sierra") || ContainsI(e.manufacturer, L"sierra");
                rep.sensors.push_back(std::move(e));
            }
        }
    }
    if (needUninit) CoUninitialize();
}

}  // namespace

HardwareReport ScanHardware() {
    HardwareReport rep;

    // --- Umgebung ---
    const std::wstring build = RegStr(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber");
    const std::wstring dispVer = RegStr(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"DisplayVersion");
    const DWORD ubr = RegDword(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"UBR");
    USHORT procMachine = 0, nativeMachine = 0;
    IsWow64Process2(GetCurrentProcess(), &procMachine, &nativeMachine);
#if defined(_M_ARM64)
    const wchar_t* procArch = L"ARM64";
#elif defined(_M_X64)
    const wchar_t* procArch = L"x64";
#else
    const wchar_t* procArch = L"x86";
#endif
    rep.summary.push_back(std::format(L"System: Windows-Build {}.{} {} | Betriebssystem-Architektur: {} | diese App: {}",
                                      build.empty() ? L"?" : build, ubr, dispVer, ArchName(nativeMachine), procArch));

    // --- Geraete ---
    ScanDevices(rep);

    const DeviceEntry* modemNet = nullptr;
    const DeviceEntry* sensorDev = nullptr;
    for (const auto& e : rep.devices) {
        if (e.isSensor && !sensorDev) sensorDev = &e;
        if (e.isModem && _wcsicmp(e.className.c_str(), L"Net") == 0 && !modemNet) modemNet = &e;
    }
    if (!modemNet) {
        for (const auto& e : rep.devices)
            if (e.isModem) { modemNet = &e; break; }
    }

    if (modemNet)
        rep.summary.push_back(std::format(L"Modem: GEFUNDEN – {} | {} | Status: {}", modemNet->name, modemNet->instanceId, modemNet->status));
    else
        rep.summary.push_back(L"Modem: NICHT gefunden (Hardware-ID USB\\VID_413C&PID_81B6). Ist das Modem im BIOS/Flugmodus deaktiviert?");

    if (sensorDev)
        rep.summary.push_back(std::format(L"Location Sensor: GEFUNDEN – {} | {} | Status: {} | Treiber: {}", sensorDev->name,
                                          sensorDev->instanceId, sensorDev->status,
                                          sensorDev->driver.empty() ? std::wstring(L"unbekannt") : sensorDev->driver));
    else
        rep.summary.push_back(L"Location Sensor: NICHT gefunden (Hardware-ID SENSORS\\SWLOCRM). Ohne diesen Sensor kann Windows kein GNSS des Modems nutzen.");

    // --- Ortungsdienst und Berechtigungen ---
    rep.serviceState = ServiceState(L"lfsvc");
    rep.summary.push_back(L"Windows-Geolocation-Dienst (lfsvc): " + rep.serviceState);

    const std::wstring cDevice = ConsentText(HKEY_LOCAL_MACHINE, kConsentKey);
    const std::wstring cUser = ConsentText(HKEY_CURRENT_USER, kConsentKey);
    const std::wstring cDesk = ConsentText(HKEY_CURRENT_USER, kConsentKeyDesktop);
    rep.summary.push_back(std::format(L"Standortzugriff laut Windows-Einwilligungsspeicher: Gerät = {}, Benutzer = {}, Desktop-Apps = {}", cDevice, cUser, cDesk));
    if (ContainsI(cDevice, L"deny") || ContainsI(cUser, L"deny") || ContainsI(cDesk, L"deny"))
        rep.summary.push_back(L"ACHTUNG: Mindestens eine Standort-Freigabe steht auf \"Deny\". Einstellungen > Datenschutz & Sicherheit > Standort: Standortdienste und \"Desktop-Apps den Zugriff auf Ihren Standort erlauben\" einschalten.");

    // --- Sensor-API ---
    ScanSensors(rep);
    if (rep.sensors.empty()) {
        rep.summary.push_back(L"Sensor-API: keine Standortsensoren gemeldet.");
    } else {
        for (const auto& s : rep.sensors) {
            rep.summary.push_back(std::format(L"Sensor-API: {} ({}) – Typ: {} – Zustand: {}", s.name.empty() ? std::wstring(L"(ohne Namen)") : s.name,
                                              s.manufacturer.empty() ? std::wstring(L"Hersteller unbekannt") : s.manufacturer, s.typeText, s.state));
            if (s.isSierra && s.isGps) rep.sierraSensorIsGps = true;
        }
    }

    // --- Bewertung ---
    if (!rep.sensorFound) {
        rep.summary.push_back(L"Bewertung: Ohne Sierra-Location-Sensor kann Windows keine GNSS-Position des DW5811e liefern.");
    } else if (rep.sierraSensorIsGps) {
        rep.summary.push_back(L"Bewertung: Der Sierra-Sensor meldet sich über die Windows-Sensor-API als GPS-Typ. Ob eine konkrete Messung wirklich vom Satelliten stammt, zeigt die Positionsquelle \"Satellit (GNSS)\" bei der Messung.");
    } else {
        rep.summary.push_back(L"Bewertung: Die Sensor-API listet keinen GPS-Typ-Sensor des Sierra-Treibers. Windows liefert dann evtl. nur Netzwerk-/WLAN-Ortung. Die Positionsquelle jeder Messung wird weiterhin geprüft.");
    }
    rep.summary.push_back(L"Hinweis: COM-Ports des Modems werden nur aufgelistet. Die App sendet keine AT-Befehle und liest keine NMEA-Daten, da hierfür keine dokumentierte, generische Windows-Schnittstelle existiert.");
    return rep;
}
