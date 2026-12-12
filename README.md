# DeinTunes Desktop (C++)

DeinTunes ist eine eigenständige Musik- und Podcast-Mediathek für Windows,
entwickelt von Michael Förtsch in C++ mit Qt 6. Für die iPod-Unterstützung
übernimmt DeinTunes unter anderem Datenbankdefinitionen, Gerätemodelle und
Coverformate aus iOpenPod 1.68.1 von John Gibbons.
Die [Herkunft der Komponenten](THIRD_PARTY.md#welche-teile-aus-iopenpod-stammen)
dokumentiert die übernommenen Daten, die C++-Portierungen und die Erweiterungen von DeinTunes.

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
Unter **Steuerung → Warteschlange** oder über das Listensymbol im Player kannst du
kommende Titel verschieben, entfernen oder per Doppelklick direkt abspielen.
„Liste leeren“ lässt den laufenden Titel weiterspielen. Beim Schließen merkt sich
DeinTunes den aktuellen Titel, die Hörposition und die folgenden Titel. Nach
dem Neustart setzt du die Wiedergabe mit Play fort. „Stoppen“ beendet die Warteschlange.
Fehlende Dateien überspringt DeinTunes beim Vor- und Zurückspringen.

Im Podcast-Bereich kannst du mehrere Folgen gemeinsam als gespielt oder ungehört
markieren, laden oder die Downloads entfernen. Scheitert ein Download, laufen die
übrigen weiter. „Fehlgeschlagene erneut versuchen“ lädt gezielt die fehlenden Folgen.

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
