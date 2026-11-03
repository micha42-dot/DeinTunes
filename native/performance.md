# Performance-Prüfungen

## Paketimporte – 1. November 2026

Die Paketgrenzen `application` und `sync` laden öffentliche Dienste erst bei deren
erster Verwendung. Der Import reiner Playlist-Berechnungen zieht dadurch keine
Qt-Controller oder Fotofunktionen mehr nach. Öffentliche Exporte, Sternimporte und
Typinformationen für Editoren bleiben erhalten; der Desktop-Paketierer erfasst
die konkreten Module bereits als Hidden Imports.

664 C++-/Python-Vergleichsfälle laufen auch mit deaktivierten Site-Packages
(`python -S`), ohne Qt-, Pillow- oder Mutagen-Installation. Drei zusätzliche
Regressionstests prüfen die Abhängigkeitstrennung und die bisherige Paket-API.
Der gesamte App-Testlauf besteht mit 514 Tests, zwei übersprungenen Tests und
14 erfolgreichen Untertests. Eine neue Messung der GUI-Reaktionszeit oder ein
neues Desktoppaket wurde dafür nicht erstellt.

## GUI-Struktur – 8. Oktober 2026

Fensteraufbau und Navigation liegen jetzt in `gui/window_layout.py` und
`gui/library_navigation.py`. Die Fensterklasse delegiert den Aufbau und behält
die vorhandenen Service- und Sync-Schnittstellen. Gemeinsame Leisten und
Leerzustände liegen in `widgets/browserChrome.py` und `widgets/libraryChrome.py`.
Es werden keine Mediadaten wegen einer Farbänderung neu geladen.

Der abschließende isolierte Windows-Lauf (`perf-gui-refinement-quiet.json`)
benötigte 2.560 ms bis zur ersten Ereignisverarbeitung. Sechs Farbwechsel lagen
bei 89–125 ms, sechs Ansichtswechsel bei 11–30 ms. Diese Einzelmessung verwendet
ein leeres Profil und den Quellcode; sie belegt keine weitere prozentuale
Beschleunigung gegenüber den früheren Vergleichsläufen. Ein zuvor parallel
zur Testsuite aufgezeichneter Lauf ist wegen Rechnerlast nicht vergleichbar.

Die visuelle Prüfung verwendet eine temporäre Kopie echter Podcast-Metadaten
und Cover, ohne Geräteauswahl, Wiedergabe oder Netzwerkzugriffe. Prüfungen decken
helle/dunkle Darstellung, die Quellenanzeige, weiterhin erreichbare Navigation,
Suchfilter und die vorhandenen Playlist-, Download- und Sync-Klickpfade ab.

## Abo-Import – 7. Oktober 2026

Der Import wartet nicht mehr pro Feed auf RSS und Cover, bevor er den nächsten
beginnt. Eine eigene Warteschlange ruft maximal vier Feeds parallel ab; lokale
Importe hängen nicht mehr am Abbruchstatus eines früheren Geräte-Syncs.
Cover laden nach dem Import über den Hintergrund-Cache nach und bleiben auf
dem PC für spätere Offline-Anzeige gespeichert. Neue Abos werden in kleinen
Gruppen atomar gespeichert; vorhandene Abos werden nicht ersetzt.

Die Vorschau zeigt einen Status je Feed sowie erledigte und aktive Abrufe.
Abbrechen verwirft noch nicht gestartete Abrufe und übernimmt keine verspäteten
Ergebnisse; bereits gespeicherte Abos bleiben erhalten. Laufende Netzwerkabrufe
dürfen noch bis zum Antwort-/Netzwerk-Timeout auslaufen. Unerreichbare oder
langsame Anbieter können somit weiterhin Wartezeit verursachen.

iTunes-XML wird einmal fortlaufend gelesen und nicht zusätzlich als vollständige
Python-Mediathek aufgebaut. Testdatei mit 20.000 Musiktiteln und einer Feedadresse,
7,12 MB: Median aus drei Läufen 3.513 ms vorher, 1.940 ms nachher (rund 45 % weniger).
Dies misst ausschließlich das Lesen der lokalen Datei. Der Netzwerk-Test verwendet
einen echten lokalen HTTP-Server und prüft vier gleichzeitige Abrufe, Fehler eines
einzelnen Feeds, Abbruch und das Wiederherstellen gespeicherter Abos vom Datenträger.
Es ist keine Messung der Antwortzeiten öffentlicher Podcastanbieter.

## Start und Farbwechsel – 5. Oktober 2026

Backup-Browser, selektive Sync-Auswahl und Speicheranalyse werden jetzt erst beim
Öffnen erzeugt. Die Seitenindizes bleiben gleich; geöffnete Seiten werden
wiederverwendet. Farbwechsel, Änderungen an Cover-Einstellungen und das Beenden
laden diese Werkzeuge nicht nach. Die Schließsperre für laufende Backup-Aufträge
bleibt erhalten. Die Qt-Sprachdatei wird bei unveränderter Sprache wiederverwendet.

Lokale Styles verwenden für geeignete Farbrollen stabile Qt-Palettenreferenzen.
Dadurch müssen große Widget-Unterbäume beim Farbwechsel seltener neu gestylt
werden. Rich Text und spezielle Statusfarben behalten konkrete Farbwerte.
Die Profiling-Stichprobe zeigt 25 statt 42 Aufrufe von `setStyleSheet()` je Wechsel.

Vergleich mit dem Quellpaket des vorherigen Releases, drei abwechselnde Läufe
je Stand, echter Windows-Plattformtreiber und isolierte leere Profile:

| Messung | Vorher | Nachher |
| --- | ---: | ---: |
| Initialisierung bis zur ersten Ereignisverarbeitung, Median | 3.499 ms | 3.124 ms |
| Hell-/Dunkel-Wechsel, Median aus 18 Wechseln | 143 ms | 118 ms |
| Ansichtswechsel, Median aus 18 Wechseln | 23 ms | 24 ms |
| Erzeugte Oberflächenelemente nach dem Start | 1.273 | 978 |

Das entspricht in diesem Vergleich etwa 11 % weniger Startzeit und 18 % weniger
Zeit pro Farbwechsel. Für den Ansichtswechsel ist keine Verbesserung belegt.
Die Startwerte schwankten zwischen 3,47–5,58 s vorher und 3,00–4,39 s nachher.
Die Messung umfasst den Quellcode-Start bei gleichen Bytecode-Cache-Bedingungen;
sie ist keine Zusage für große Mediatheken, den gepackten EXE-Start oder iPod-Sync.
Der erste Aufruf eines zuvor unbenutzten Werkzeugs trägt dessen Aufbaukosten.

Reproduzierbar mit `scripts/profile_native_ui.py NAME windows`; `--trace` ergänzt
ein Startup-Profiling (dessen Zeitwert enthält Profiling-Aufwand). Über
`DEINTUNES_PROFILE_SOURCE` kann ein entpackter früherer `native/src`-Stand gewählt
werden. Die Ergebnisse liegen unter `native/qa/perf-<NAME>.*`; die Vergleichsläufe
heißen `final-before-1` bis `final-before-3` und `final-after-1` bis `final-after-3`.
Tests prüfen wiederholte Farbwechsel anhand gerenderter Pixel, verborgene Seiten,
unveränderte Eingaben, Navigation der verzögert aufgebauten Seiten und Backup-Sperren.

## Ursprüngliche Prüfung vom 24. September 2026

Der bisherige Hell-/Dunkel-Wechsel setzte das globale Qt-Stylesheet neu,
zerstörte sämtliche Seiten und baute sie wieder auf. Bei geladener Datenbank
folgte zusätzlich `onDataReady()` mit erneuter Befüllung der Bibliothek.
Einstellungen, Podcastansichten und Auswahlzustände waren ebenfalls betroffen.

Farb- und Akzentwechsel aktualisieren jetzt die bestehenden Widgets. Globale
Styles beziehen ihre Farben aus der Palette; lokale Styles behalten ihre
semantischen Farbnamen. Sichtbare Widgets werden neu eingefärbt, verborgene
Seiten vor ihrem nächsten Anzeigen. Icons und dynamische Coverfarben folgen
dem Theme, ohne die Mediendaten neu einzulesen. Änderungen an Schrift- oder
Kachelgrößen verwenden weiterhin den vorhandenen Layout-Neuaufbau.

## Messung

`scripts/profile_native_ui.py` verwendet echte Qt-Widgets, ein leeres temporäres
Profil und den tatsächlichen Header-Schalter einschließlich Speichern der
Einstellung und anschließender Ereignisverarbeitung. Kein iPod, kein Netzwerk,
keine künstliche Verzögerung und kein simulierter Sync. Ergebnisdateien und
cProfile-Auswertung liegen unter `native/qa/theme-profile-<Name>.*`.

Vier Wechsel unter Windows mit derselben Python-/Qt-Installation:

| Zustand | Dauer pro Wechsel |
| --- | --- |
| Vorher | 2827 / 2632 / 2719 / 2818 ms |
| Nachher, Zwischenmessung | 185 / 259 / 497 / 419 ms |
| Nachher, Abschlussmessung | 194 / 199 / 181 / 215 ms |

Der Median sank im Abschlusslauf von etwa 2,77 s auf 0,20 s (rund 93 %). Die Werte schwanken mit
der Rechnerlast; sie sind keine Garantie für jede Mediathek. Der ursprüngliche
Messlauf und der abschließende Lauf stehen in `theme-profile-before` und
`theme-profile-final`. Große reale Gerätemediatheken und Hardware-Transfers
sind durch diese Messung nicht abgedeckt.

## Absicherung

Qt-Tests prüfen die tatsächliche Hintergrunddarstellung, Farben in später
geöffneten Seiten, Rich Text, wiederverwendete Styles, Glyphen, den Erhalt von
Coverbildern und Eingaben sowie Tabellenfarben ohne erneutes Befüllen.
Der Oberflächencheck prüft außerdem, dass Bibliothek, Podcasts, Einstellungen,
Sync-Ansicht und Header beim Farbwechsel dieselben Objekte bleiben.
Bestehende Sync- und Löschbestätigungen werden nicht verändert.

Abschlussprüfung: 330 Upstream-Tests bestanden, 2 übersprungen; 42 lokale
Tests bestanden; Qt-Oberflächenprüfung, Ruff und Abhängigkeitsprüfung erfolgreich.
Die Podcastansicht wurde zusätzlich mit einem zuvor abgerufenen echten RSS-Snapshot
geprüft. Der Coverabruf war in der Testumgebung mit WinError 10013 blockiert;
der Fehler verhinderte weder Darstellung noch Farbwechsel. Ein erfolgreicher
Live-Netzwerkabruf ist damit nicht nachgewiesen.

## Weitere Prüfung am 28. September 2026

Ein erneutes Profiling der inzwischen erweiterten Oberfläche zeigte rekursive
Style-Aktualisierungen während des Farbwechsels. Die Aktualisierung ist jetzt
gegen Wiedereintritt geschützt; zusätzliches Polieren direkt nach
`setStyleSheet()` entfällt. Im selben leeren Profil sank der Median von rund
491 auf 383 ms (24 %). Die vier Werte vorher: 492/490/559/482 ms; nachher:
402/387/365/379 ms. Belege: `theme-profile-before-polish-fix.json` und
`theme-profile-after-polish-fix.json`. Dieser Vergleich betrifft den Farbwechsel,
nicht die Geschwindigkeit eines Hardware-Syncs.

Rechtsklicks und rechte Doppelklicks aktivieren keine Medienzeilen mehr.
Kontextmenüs verwenden den Windows-Stil und erben keine transparenten
Hintergründe der Podcastansichten. `scripts/check_native_menus.py` prüft die
tatsächliche Windows-Darstellung mit unsichtbaren Testfenstern in beiden
App-Farbschemata; die kopflose Qt-Plattform allein kann den Windows-Themenmotor
nicht korrekt darstellen.

## Playlist-Überarbeitung

Metadatenlesen, Vorschau und Übertragungsvorbereitung lokaler Playlists laufen
jetzt außerhalb des GUI-Threads. Der Auftragsmechanismus hält eine laufende und
höchstens eine wartende Berechnung. Eine neuere Auswahl verwirft ältere Ergebnisse;
Abbruch und geschlossene Editoren werden berücksichtigt. Die Titeltabelle verwendet
ein Qt-Modell statt eines Widgets je Zeile. Tests prüfen 50.000 Zeilen, weiterlaufende
GUI-Timer, verworfene Ergebnisse und echte Audiodateien außerhalb der Musikordner.

Der aktuelle leere Qt-Testlauf (`theme-profile-playlists-background.json`) misst
155–188 ms pro Farbwechsel und 2,68 s bis zur ersten Oberfläche. Das ist keine
Messung eines großen Gerätebestands oder einer Übertragung. Unveränderte alte
DeinTunes-Farbschemata werden beim Start auf die neutralen Flächen und den gemeinsamen
blauen Akzent aktualisiert; individuell bearbeitete Themes bleiben erhalten.

## Schlankere Desktop-Darstellung – 30. September 2026

Buttons, Eingabefelder, Comboboxen, Spinboxen, Tabellenköpfe und deren Zustände
werden überwiegend vom Qt-Standardstil gezeichnet. Eigene Farben bleiben für
Navigation, Cover, Status und Trennlinien. Der Player hat keine mehrschichtigen
Glanzflächen mehr. Hell/Dunkel liegt unter Ansicht → Erscheinungsbild; links
genügt die Überschrift „Auf diesem PC“. Standarddialoge verwenden die deutsche
Qt-Übersetzung.

Ein gemeinsamer Fusion-Stil bleibt in beiden Farbschemata aktiv. Ein experimenteller
Wechsel zwischen Windows-Themenrenderer und Fusion benötigte im Windows-Test
mehrere Sekunden und wurde verworfen. Die Kontextmenüs behalten ihre unabhängige
Windows-Darstellung. Es handelt sich nicht um einen Wechsel auf WinUI.

Die Einstellungen werden erst beim Öffnen aufgebaut. Der erste Farbwechsel lädt
sie nicht nach. Der vergleichbare leere Offscreen-Test sank von 2.869 auf 1.489 ms
bis zur ersten Oberfläche und von 1.931 auf 1.275 Widgets. Vier Farbwechsel lagen
vorher bei 187/220/186/177 ms, danach bei 153/118/124/106 ms. Belege:
`theme-profile-before-native-controls.json` und `theme-profile-lazy-settings.json`.
Das sind lokale Testmessungen, keine Zusage für jede Mediathek oder Hardware.

`scripts/check_windows_controls.py` prüft zusätzlich beide Darstellungen mit dem
echten Windows-Plattformtreiber in unsichtbaren Fenstern und eigenem Testprofil.
Der abschließende Lauf benötigte 3.607 ms für den ersten Fensteraufbau und
128/126/123/128 ms für vier Farbwechsel (`windows-controls-profile.json`).
Ein bislang außerhalb des Layouts sichtbarer Geräte-Podcastbaum bleibt nun bis
zum Öffnen seiner Geräteansicht verborgen.

Die Geräteübersicht verwendet einen kompakten Kopf mit Bild und Namen sowie
gleichmäßig ausgerichtete Aktionen „Auswählen…“ und „Auswerfen“. Technische
Details sind als dezente aufklappbare Zeile zugänglich; „Neu einlesen“ liegt
darin und weiterhin im iPod-Menü. Ohne Gerät bleiben die Geräteaktionen gesperrt.
Der zusätzliche allgemeine Einstellungsbutton unten rechts entfällt; der Zugang
über „Bearbeiten → Einstellungen…“ bleibt bestehen. „Neue Playlist…“ steht nun
direkt im Kopf der lokalen Playlistseite, mit normalen und intelligenten Listen
sowie Vorlagen. Playlist- und Musiktabellen verwenden dieselbe Zeilenhöhe.
Transparente Scrollflächen verändern nicht mehr die vererbte Feldpalette.
Im Smart-Playlist-Editor sind Containerstile begrenzt, damit Eingabefelder,
Regelgruppen und Kontrollkästchen auch nach einem Farbwechsel lesbar bleiben.

## Podcastreihen und aktuelle Folgen – 13. Oktober 2026

Der Podcastbaum erstellt zunächst nur die Reihen. Episodenzeilen werden beim
Aufklappen aufgebaut; die Auswahl einer geschlossenen Reihe umfasst weiterhin
deren vollständigen Bestand. Bereits offene Reihen, ausgewählte Folgen und
Downloadfortschritt bleiben beim Aktualisieren erhalten. Inhaltsangaben werden
erst für sichtbare Vorschauen oder geöffnete Details aus RSS-HTML aufbereitet.
Beim Öffnen einer Reihe bleiben deren Inhaltsangaben geschlossen.

Mit einem vorhandenen Katalog aus 61 Reihen und 23.799 Episoden sank die Zeit
für `PodcastTree.set_rows()` einschließlich Qt-Ereignisverarbeitung von
9.676/7.821/8.984 ms auf 355/46/41 ms. Die drei Messungen verwendeten denselben
Katalog und die Offscreen-Plattform; Median vorher 8.984 ms, nachher 46 ms.
Das misst den eingeklappten Baumaufbau, nicht den gesamten Programmstart,
Feedabruf oder Hardware-Sync. Die neuesten Folgen werden außerdem vor dem
Aufbau ihrer Ansichtszeilen nach Zeitraum und optionalem Hörstatus gefiltert;
der dabei unsichtbare Podcastbaum wird nicht neu aufgebaut.

## Reviewkorrekturen vom 15. Oktober 2026

Die Sync-Vorschau wird erst bei Bedarf aufgebaut. Einstellungen und Ordnerdialoge
werden später importiert. Ein lokaler Quelltextvergleich mit denselben Python-
Abhängigkeiten und leeren temporären Profilen ergab 880 statt 990 Widgets und
14.827 statt 26.294 ms bis zum Start. Der Bytecode-Cache war dabei deaktiviert;
dies ist eine einzelne Quelltextmessung, keine Messung der fertigen EXE.
Beim Themewechsel wurde keine Verbesserung nachgewiesen: Median 516 statt
499 ms. Weitere Beschleunigung muss separat gemessen werden.

Der lokale Katalog wird beim Laden nur einmal geparst. Kompakte JSON-Ausgabe
verringert das Schreibvolumen; atomare Sicherung und Wiederherstellung bleiben
erhalten. Vollständige Katalogspeicherungen sind weiterhin synchron. Eine
inkrementelle Persistenz bleibt eine eigene Architekturaufgabe.

## Einzelne Hörstatusänderungen (21. Oktober 2026)

Manuelle Hörstatusänderungen und abgeschlossene Podcast-Wiedergaben schreiben
nur die betroffenen Episoden in `library/podcasts/listening.sqlite3`. Eine
Mehrfachauswahl wird gemeinsam transaktional gespeichert. Der vollständige
RSS-Katalog und seine atomare Sicherung werden dabei nicht neu geschrieben.
Ein später eintreffender Feedstand kann diese Hörstatusänderungen nicht zurücksetzen.

Mit 24.000 erzeugten Testepisoden und einem 31.469.206 Byte großen Katalog ergaben
drei vollständige Schreibvorgänge 876/1.002/2.045 ms (Median 1.002 ms). Drei
Einzeländerungen benötigten 59/17/17 ms (Median 17 ms), einschließlich dauerhafter
SQLite-Transaktionen. Die erste Messung enthält auch das Anlegen des Journals.
Ein vorheriger Durchlauf ergab 1.137 gegenüber 13 ms. Das misst die Speicherung,
nicht die gesamte Bedienaktion, den Programmstart oder einen Hardware-Sync.
Reproduzierbar mit `scripts/profile_podcast_state.py`; echte Mediathekdaten
werden dafür nicht verwendet. Vollständige Feedänderungen schreiben weiterhin
synchron den JSON-Katalog. Für den Themewechsel wird hier keine Verbesserung behauptet.

## Vollständige Kataloge und stabile Stylesheets (2026.10.21.1)

Der lokale Katalog wird mit orjson direkt als UTF-8-Bytes kodiert. Die Validierung
der vorherigen Datei bleibt erhalten. Nicht-endliche Zahlen und Ganzzahlen über
64 Bit verwenden weiterhin den bisherigen Standardencoder, damit alte Werte
nicht stillschweigend zu null oder ungenauen Zahlen werden. Auch eine extern
ersetzte, syntaktisch gültige Datei mit falscher Katalogstruktur wird nicht
überschrieben. Beim Aufbau des PC-Katalogs entfällt die zuvor verworfene zweite
Serialisierung von Episoden für das Geräteformat. Das JSON-Schema bleibt Version 1.

Ein lokaler Vergleich ohne Profiler mit demselben 24.000-Folgen-Testkatalog ergab
1.544/1.616/1.870 ms vorher und 957/1.104/1.118 ms nachher; Mediane 1.616 und
1.104 ms. Der vollständige Speichervorgang ist damit in diesem Vergleich etwa
32 Prozent kürzer. Dateischreiben und atomare Sicherung bleiben synchron;
ein vollständig asynchroner Katalogdienst ist damit nicht implementiert.

Player, Titelleiste und Albumkarten übernehmen semantische Palettenregeln und
setzen unveränderte Stylesheets nicht erneut. Ein echter Qt-Pixeltest prüft
mehrere Farbwechsel ohne zusätzliche StyleChange-Ereignisse am geprüften Panel.
Im leeren Gesamtfenster sank die Zahl profilierter setStyleSheet-Aufrufe nur
von 28 auf 26. Die sechs Theme-Zeiten ergaben einen Median von 385 ms vorher und
429 ms nachher; eine Beschleunigung des gesamten Themewechsels ist damit nicht
nachgewiesen. Es wird auch keine Verbesserung der EXE-Startzeit behauptet.
