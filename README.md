# DW5811e GNSS-Monitor (natives C++, Win32 + C++/WinRT)

GPS-/GNSS-Anzeige für das Dell DW5811e (Sierra Wireless) unter Windows 11, im wählbaren Retro-Design
(Windows XP / Windows 7 / Windows Klassisch; Menü *Ansicht > Design*).

## 1. Technische Analyse

| Weg | Bewertung |
|---|---|
| **Windows.Devices.Geolocation** (`Geolocator`) | Gewählt. Dokumentiert, funktioniert aus Desktop-Apps, nutzt den installierten Sierra-Sensortreiber (`SWLOCRM`). Dein PowerShell-Test belegt, dass der Weg funktioniert. |
| Herkunftsnachweis | `Geocoordinate.PositionSource` (Satellite / WiFi / Cellular / IPAddress …) und `SatelliteData` (HDOP/VDOP/PDOP). Nur `Satellite` (oder vorhandene DOP-Werte) gilt als **bestätigter GNSS-Fix**. Deine Testposition (Genauigkeit 99 m, Höhe 0) deutet eher auf Netzwerkortung hin – die App zeigt das pro Messung an. |
| Sensor-API (`ISensorManager`) | Nur lesend zur Diagnose: listet Standortsensoren samt Typ (GPS / Triangulation / …). So sieht man, ob sich der Sierra-Sensor überhaupt als GPS-Typ meldet. |
| SetupAPI / Dienststeuerung / Registry | Erkennung von DW5811e (`VID_413C&PID_81B6`), Location Sensor (`SWLOCRM`), Treiberversion, `lfsvc`-Status, Standort-Einwilligung. |
| Direkter NMEA-/AT-Zugriff | **Nicht umgesetzt.** Es gibt keine dokumentierte, generische Windows-Schnittstelle dafür; die App sendet keine AT-Befehle und öffnet keine COM-Ports. COM-Ports des Modems werden nur aufgelistet. |

Grenze: Windows liefert keinen Beleg, dass ein Satelliten-Fix exakt vom DW5811e stammt. Aussagekräftig ist die
Kombination: Sierra-Sensor als GPS-Typ in der Sensor-API **und** Quelle „Satellit“ bei der Messung.

## 2. Funktionen
- Latitude, Longitude, Höhe, Genauigkeit, Geschwindigkeit, Richtung, Zeitstempel, Alter, Windows-Status, Quelle, DOP
- Live-Tracking (`PositionChanged`, `StatusChanged`), Intervall 1–60 s, Timeout-Erkennung, Einmal-Abfrage
- **Strikt-Modus** (Standard): nur bestätigte GNSS-Fixes werden aufgezeichnet/exportiert; Netzwerkpositionen werden angezeigt, aber deutlich als „KEIN GNSS“ markiert
- Export CSV (international oder deutsches Excel) und GPX 1.1
- Hardware- und Diagnosebericht, Protokollfenster
- Architektur (x64 / ARM64 / x86) wird zur Laufzeit im Bericht und in der Statusleiste angezeigt

## 3. Kompilieren (Visual Studio 2022)
1. Visual Studio 2022 mit Workload **„Desktopentwicklung mit C++“** und einem **Windows-10/11-SDK** (≥ 10.0.19041, z. B. 10.0.26100) installieren.
2. `DW5811eGps.sln` öffnen.
3. Konfiguration wählen: **Release | x64** (Intel/AMD) bzw. **ARM64** bei ARM-Geräten. Die Architektur prüfst du in *Einstellungen > System > Info* (Systemtyp).
4. *Erstellen > Projektmappe erstellen* (Strg+Umschalt+B). Ergebnis: `bin\<Plattform>\<Konfiguration>\DW5811eGps.exe` (statisch gelinkt, keine Redistributables nötig).

Kein NuGet-Paket nötig: Die C++/WinRT-Header liegen im Windows-SDK.

Wichtige Projekteinstellungen (bereits in der `.vcxproj`): C++20 (`/std:c++20`, Coroutinen), `/utf-8`, Unicode, Subsystem *Windows*,
Laufzeit `/MT` bzw. `/MTd`, Manifest (`app.manifest`: Common Controls 6, System-DPI-Awareness, Windows-10/11-Kompatibilität).
Bibliotheken: `windowsapp, comctl32, comdlg32, uxtheme, msimg32, setupapi, cfgmgr32, sensorsapi, shell32, advapi32, ole32, oleaut32, gdi32, user32`.

## 4. Voraussetzungen zur Laufzeit
*Einstellungen > Datenschutz & Sicherheit > Standort*: **Standortdienste** an und **„Desktop-Apps den Zugriff auf Ihren Standort erlauben“** an. Dienst `lfsvc` muss laufen. Das Menü *Hardware > Windows-Standorteinstellungen öffnen* springt dorthin. Für GNSS-Empfang ins Freie gehen; der erste Fix kann Minuten dauern.

## 5. Dateien
| Datei | Inhalt |
|---|---|
| `main.cpp` | Hauptfenster, Menü, Ereignisverarbeitung, Export-Dialoge |
| `GeoService.*` | Geolocator-Kapselung (C++/WinRT, Coroutinen, thread-sicherer Event-Sink) |
| `Hardware.*` | SetupAPI, Sensor-API, Dienst- und Einwilligungsprüfung |
| `Theme.*` | Retro-Zeichnung (XP/Win7/Klassisch): Banner, Gruppen, Buttons, LED |
| `Export.*`, `Util.*`, `Types.h`, `Ids.h` | Export, Formatierung, Typen, IDs |

## 6. Prüfstand dieses Pakets
Der Code wurde nicht unter Windows kompiliert oder auf deiner Hardware getestet. Die Win32-Teile (alle Dateien außer `GeoService.cpp`) wurden mit Clang/MinGW auf Syntax geprüft; `GeoService.cpp` (C++/WinRT) konnte hier nicht geprüft werden. Falls beim ersten Build ein Fehler auftritt, schick mir die Fehlermeldung.
