# An DeinTunes mitarbeiten

DeinTunes ist eine native C++-/Qt-Anwendung. Die Python-Referenz unter
`native/src/iopenpod` bleibt als Prüf-Orakel für Generatoren und
Parity-Programme erhalten. Die alte Python-/Qt-Oberfläche (`gui/`,
`native/tests`, Installer-/Starter-Skripte) wurde am 7. November 2026 entfernt
(Variante A): C++-Build und Referenzkern bleiben, tote App-Hülle ist weg.
Der eigene Code steht unter MIT. Die ursprünglichen iOpenPod-Lizenzhinweise
und die eigenen Lizenzbedingungen der Komponenten müssen erhalten bleiben;
siehe [THIRD_PARTY.md](THIRD_PARTY.md).

## Einrichten unter Windows

Python 3.12 verwenden (die derzeitige Entwicklungsumgebung verwendet 3.12.14).
Im Quelltextordner:

```powershell
py -3.12 -m venv .venv
.venv\Scripts\python.exe -m pip install -r cpp/requirements-desktop.txt
.venv\Scripts\python.exe scripts/setup_cpp_qt.py --download
```

Programmcode: `cpp/desktop`, C++-Kern: `cpp/src`; Python-Referenz:
`native/src/iopenpod`; Generatoren und Prüfungen: `scripts`, `cpp/tests`.

## Prüfen

```powershell
.venv\Scripts\python.exe scripts/generate_cpp_fields.py --check
.venv\Scripts\python.exe scripts/generate_cpp_hash58.py --check
.venv\Scripts\python.exe scripts/generate_cpp_hash72.py --check
.venv\Scripts\python.exe scripts/vendor_cpp_zlib.py
.venv\Scripts\python.exe scripts/generate_cpp_unicode.py --check
.venv\Scripts\python.exe scripts/generate_cpp_ithmb_formats.py --check
.venv\Scripts\python.exe scripts/generate_cpp_timezones.py --check
.venv\Scripts\python.exe scripts/generate_cpp_authoring.py --check
.venv\Scripts\python.exe scripts/check_cpp_reference.py --build-dir cpp/build-Qt-Release --report cpp/build-Qt-Release/reference-report.json
.venv\Scripts\python.exe scripts/check_publication.py
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build_cpp_desktop.ps1
```

Der Qt-/C++-Build nutzt das geprüfte private SDK unter `cpp/.cache/qt-sdk`;
`.venv` liefert nur die Python-/Build-Werkzeuge. Tests verändern keinen
angeschlossenen iPod. Die Hardware-Abnahme steht aus.

## Gestaltung und Verhalten

Medienaktionen verwenden echte Daten und Dateien. Neue Funktionen dürfen
keine erfundenen Geräte-, Download- oder Sync-Ergebnisse anzeigen.

Manuelle Geräteverwaltung bleibt der Standard. Automatische Synchronisation
zeigt eine Vorschau und benötigt Bestätigung; Löschungen auf dem Gerät
benötigen ausdrücklich Zustimmung. Verbesserungen daran zuerst mit temporären
Dateien prüfen; eine Hardware-Abnahme gesondert dokumentieren.
