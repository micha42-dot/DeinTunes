# DeinTunes Desktop (C++)

DeinTunes ist eine native C++-/Qt-Anwendung. Die Python-Referenz unter
`native/src/iopenpod` bleibt als Pruef-Orakel fuer Generatoren und
Parity-Programme erhalten. Die alte Python-/Qt-Oberflaeche wurde entfernt.

Die [C++-Dokumentation](cpp/README.md) beschreibt Kern und Anwendung.
Die [Desktop-Meilensteine](cpp/DESKTOP-PLAN.md) beschreiben die weitere
Umstellung.

DeinTunes verwaltet die PC-Mediathek, Podcast-Abos und Playlists auch ohne iPod.
Unter **Datei → iTunes-Mediathek importieren…** lässt sich eine binäre
`iTunes Library.itl` direkt öffnen. DeinTunes übernimmt die gespeicherten
Dateipfade, Playlist-Reihenfolgen sowie Podcast-Abos und archivierte Folgen.
Intelligente iTunes-Playlists werden mit ihrer gespeicherten Titelauswahl übernommen.
Angeschlossene iPods erscheinen rechts. Medien lassen sich manuell übertragen oder
nach Vorschau und Bestätigung synchronisieren. Die lokale Wiedergabe läuft im Player.
Für die Warteschlange einen oder mehrere Titel in der PC-Mediathek markieren und
per Rechtsklick „Als Nächstes spielen“ oder „Später spielen“ wählen. Während der
Wiedergabe kannst du die Ansicht wechseln und weitere Titel einreihen.
Der private Qt-/MinGW-SDK liegt unter `cpp/.cache/qt-sdk` (ignoriert).

Hinweise fuer Beitraege: CONTRIBUTING.md; Veroeffentlichung: GITHUB.md. DeinTunes hiess bisher PodSync.

## Start unter Windows

1. `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build_cpp_desktop.ps1 -Deploy`
2. `Start-DeinTunes-CPP.vbs` öffnen. Der Starter öffnet `cpp/build-Qt-Release/app/DeinTunes.exe` ohne Terminal.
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
