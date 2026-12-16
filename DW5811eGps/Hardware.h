// Hardware.h - Erkennung von DW5811e-Modem, Sierra Location Sensor und Ortungsumgebung.
// Verwendet ausschliesslich dokumentierte Windows-Schnittstellen (SetupAPI, Sensor-API,
// Dienststeuerung, Registry-Einwilligungsspeicher). Es werden keine AT-Befehle gesendet und
// keine COM-Ports geoeffnet.
#pragma once

#include <string>
#include <vector>

struct DeviceEntry {
    std::wstring role;         // z. B. "Location Sensor (Sierra Wireless)"
    std::wstring name;
    std::wstring instanceId;
    std::wstring hardwareIds;  // alle Hardware-IDs, getrennt durch "; "
    std::wstring className;
    std::wstring manufacturer;
    std::wstring driver;       // "Anbieter Version (Datum)"
    std::wstring status;       // "OK" oder "Problem (Code n)"
    bool isModem = false;
    bool isSensor = false;
};

struct SensorEntry {
    std::wstring name;
    std::wstring manufacturer;
    std::wstring typeText;
    std::wstring state;
    bool isGps = false;
    bool isSierra = false;
};

struct HardwareReport {
    std::vector<DeviceEntry> devices;
    std::vector<SensorEntry> sensors;     // Standortsensoren laut Windows-Sensor-API
    std::wstring serviceState;            // Zustand des Dienstes lfsvc
    bool modemFound = false;
    bool sensorFound = false;
    bool sierraSensorIsGps = false;
    std::vector<std::wstring> summary;    // Zeilen fuer das Diagnoseprotokoll
};

// Fuehrt die komplette Pruefung aus (blockierend, ca. 0,2-1 s). In einem Hintergrundthread aufrufen.
HardwareReport ScanHardware();
