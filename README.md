# DeinTunes Desktop (C++)

DeinTunes ist eine native C++-/Qt-Anwendung. Die Python-Referenz unter
`native/src/iopenpod` bleibt als Pruef-Orakel fuer Generatoren und
Parity-Programme erhalten. Die alte Python-/Qt-Oberflaeche wurde entfernt.

Die [C++-Dokumentation](cpp/README.md) beschreibt Kern und Anwendung.
Die [Desktop-Meilensteine](cpp/DESKTOP-PLAN.md) beschreiben die weitere
Umstellung.

Die **startbare C++-Anwendung** oeffnet echte iTunesDB-/iTunesCDB-Dateien.
filtert und sortiert auf einem Hintergrundthread und zeigt Kategorien und Playlists.
`Start-DeinTunes-CPP.vbs` oeffnet die lokale Vorschau ohne Terminal.
Sie arbeitet ausschliesslich lesend.
Kategorien stehen links, die geoeffnete iPod-Datenbank rechts.
Der private Qt-/MinGW-SDK liegt unter `cpp/.cache/qt-sdk` (ignoriert).
Player und Geraete-Schreibweg folgen in Scheiben (Details: cpp/DESKTOP-PLAN.md).

Native iPod-Verwaltung als C++-/Qt-Anwendung: Bibliothek, Podcastreihen und Playlists links.

Hinweise fuer Beitraege: CONTRIBUTING.md; Veroeffentlichung: GITHUB.md. DeinTunes hiess bisher PodSync.

## Start unter Windows

1. `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build_cpp_desktop.ps1 -Deploy`
2. `cpp/build-Qt-Release/app/DeinTunes.exe` starten.
3. `.venv` liefert nur die Build-Werkzeuge.
   Details stehen in CONTRIBUTING.md.

Einstellungen liegen in `runtime/native-state` (siehe cpp/README.md).
Referenz: `native/src/iopenpod`, Pruefungen: `cpp/tests`, `scripts`.
Details: `cpp/README.md`, Build: `scripts/build_cpp_desktop.ps1`.

Stand: C++-App (Details: cpp/README.md).
Technische Grundlage ist iOpenPod (MIT). Details: THIRD_PARTY.md.

## Entwicklung

Python-Referenz: native/src/iopenpod. C++-Code: cpp/. Pruefungen: cpp/tests, scripts.

```
.venv\Scripts\python.exe scripts/generate_cpp_fields.py --check
.venv\Scripts\python.exe scripts/generate_cpp_authoring.py --check
.venv\Scripts\python.exe scripts/check_cpp_reference.py --build-dir cpp/build-Qt-Release
.venv\Scripts\python.exe scripts/check_publication.py
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build_cpp_desktop.ps1
```

Python-Abhaengigkeiten: cpp/requirements-desktop.txt. Qt-SDK: cpp/.cache/qt-sdk (ignoriert).
Tests veraendern keinen angeschlossenen iPod. Die Hardware-Abnahme steht aus.
