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
Wenn du einen iPod auswählst, erscheint er rechts und die aktuelle Ansicht bleibt
geöffnet. Klicke rechts auf eine Kategorie, um die Inhalte des iPods zu sehen.
Medien lassen sich manuell übertragen oder nach Vorschau und Bestätigung
synchronisieren. Während der Übertragung siehst du den aktuellen Titel und, soweit
bekannt, den Interpreten oder die Podcastreihe.

Für eine Sammelübertragung markierst du mit **Strg** einzelne Titel oder mit
**Umschalt** einen Bereich. Wähle per Rechtsklick **Auf den iPod übertragen…**
oder ziehe die Auswahl rechts auf die passende iPod-Kategorie. In einer
gemischten Playlist übernimmt der Rechtsklick die Medienart jedes Eintrags.
Auch unter **Neueste** und **Geladen** kannst du Folgen verschiedener Podcasts
zusammenstellen. Für ganze Podcasts markiere links mehrere Einträge und wähle
per Rechtsklick **Geladene Folgen aus … Podcasts auf den iPod…**. Übertragen
werden lokale Downloads. Vor der Bestätigung kannst du die Titelliste prüfen.

Beim Beenden eines Podcast-Abos kannst du vorhandene Downloads behalten oder
löschen. Behaltene Folgen bleiben unter **Podcasts** mit dem Hinweis **Abo
beendet** abspielbar. Per Rechtsklick auf diesen Eintrag kannst du ihn später
samt Downloads **aus der Mediathek entfernen**.

Erkennt DeinTunes einen Titel oder eine Folge bereits auf dem iPod, kannst du
„Überschreiben“ oder „Überspringen“ wählen. „Überschreiben“ ersetzt die Audiodatei.
Der vorhandene Eintrag behält seine Playlists, Bewertungen und Hörstände.
„Überspringen“ lässt den Eintrag unverändert und setzt die Übertragung mit der
nächsten Datei fort. Auch Esc im Dialog überspringt den Treffer.

Die lokale Wiedergabe läuft im Player.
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
markieren, laden oder die Downloads entfernen. Bis zu 20 Folgen laden parallel.
Weitere Folgen kannst du jederzeit einreihen. Sie starten in der Reihenfolge
deiner Auswahl, sobald ein Platz frei wird. Rechts unter „Verwaltung“ siehst du
den Fortschritt und die wartenden Folgen. Esc bricht den gesamten Downloadlauf ab.
Die Warteschlange gilt für die laufende Sitzung. Scheitert ein Download, laufen
die übrigen weiter. „Fehlgeschlagene erneut versuchen“ lädt gezielt die fehlenden Folgen.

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
