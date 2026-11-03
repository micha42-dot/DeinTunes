# An DeinTunes mitarbeiten

DeinTunes ist eine native Python-/Qt-Anwendung auf Basis von iOpenPod.
Der eigene Code steht unter MIT. Die ursprünglichen iOpenPod-Lizenzhinweise
und die eigenen Lizenzbedingungen der Komponenten müssen erhalten bleiben;
siehe [THIRD_PARTY.md](THIRD_PARTY.md).

## Einrichten unter Windows

Python 3.12 verwenden (die derzeitige Entwicklungsumgebung verwendet 3.12.14).
`requirements-dev.txt` verwendet die geprüften Versionen aus
`constraints-windows-py312.txt`. Änderungen dieser Auflösung bewusst prüfen.
Im Quelltextordner:

```powershell
py -3.12 -m venv .venv
.venv\Scripts\python.exe -m pip install -r native/requirements-dev.txt
.venv\Scripts\python.exe scripts/install_native.py --check
.venv\Scripts\python.exe deintunes_native.py
```

Programmcode und Ressourcen: `native/src/iopenpod`; Tests: `native/tests`;
Installations-, Build- und Prüfwerkzeuge: `scripts`.
Medienwerkzeuge wie FFmpeg sind für entsprechende Konvertierungsfunktionen
zusätzlich erforderlich; der Installationsassistent richtet sie bei Bedarf ein.

## Prüfen

```powershell
$env:PYTHONPATH = Join-Path $PWD 'native/src'
$env:PYTHONDONTWRITEBYTECODE = '1'
.venv\Scripts\python.exe -m ruff check native/src --config native/ruff.toml --no-cache
.venv\Scripts\python.exe -m pytest native/tests -q -p no:cacheprovider
.venv\Scripts\python.exe scripts/check_native_ui.py
.venv\Scripts\python.exe scripts/check_native_menus.py
.venv\Scripts\python.exe scripts/check_windows_controls.py
.venv\Scripts\python.exe scripts/check_publication.py
```

Tests verwenden temporäre Profile und schreiben nicht auf angeschlossene iPods.
UI-Prüfungen erzeugen Bilder unter `native/qa`; diese gehören nicht in Git.
`check_publication.py` prüft unter anderem das Vorhandensein der `LICENSE`.

## Gestaltung und Verhalten

Farben und Maße kommen aus `gui/styles.py` und den mitgelieferten Themes.
Native Menüs und Standarddialoge erhalten keine zusätzliche Menügestaltung.
Abstände folgen einem 4-Pixel-Raster; normale Befehle sind 32 Pixel hoch.
Medienaktionen verwenden echte Daten und Dateien. Neue Funktionen dürfen
keine erfundenen Geräte-, Download- oder Sync-Ergebnisse anzeigen.

Manuelle Geräteverwaltung bleibt der Standard. Automatische Synchronisation
zeigt eine Vorschau und benötigt Bestätigung; Löschungen auf dem Gerät
benötigen ausdrücklich Zustimmung. Verbesserungen daran zuerst mit temporären
Dateien prüfen; eine Hardware-Abnahme gesondert dokumentieren.

Das Update-Werkzeug benötigt jetzt einen expliziten Installationspfad:

```powershell
.venv\Scripts\python.exe scripts/update_desktop.py --target 'C:\Tools\DeinTunes'
```

Ohne `--apply` zeigt es ausschließlich eine Vorschau. Der Entwicklungsordner
darf nicht als Installationsziel verwendet werden.
