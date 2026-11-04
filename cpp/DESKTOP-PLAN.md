# C++-Desktop: nächste Meilensteine

Stand: 2. November 2026. Desktop und Kern werden parallel weiterentwickelt.
Eine vollständig fertige Schreib- und Sync-Engine ist keine Voraussetzung für
die erste lesende Desktopanwendung.

## Bereits ausführbar

`deintunes_desktop_services` lädt echte iTunesDB-/iTunesCDB-Dateien auf einem
Hintergrundthread. Unveränderliche Datenstände behalten die ursprünglichen
Metadaten. Suchschlüssel werden einmal vorbereitet. Suche, Filter, Sortierung
und Seitenabfragen öffnen die Quelldatei nicht erneut und liefern Zeilenindizes
statt Kopien aller Medienobjekte.

Ein neuer Auftrag ersetzt den wartenden und bricht den aktiven ab. Veraltete
Ergebnisse werden verworfen. Höchstens ein Auftrag und eine Statusmeldung warten;
der Worker ruft keinen UI-Code auf. Fehler oder Abbruch erzeugen keine erfundene
leere Bibliothek. Der bisherige erfolgreiche Datenstand kann sichtbar bleiben.
Beim Schließen wird der Worker gestoppt und mit dem Hauptprozess verbunden.

Die startbare Qt/C++-Datenbankansicht liegt unter
`build-Qt-Release/app/DeinTunes.exe`. Der Starter `../Start-DeinTunes-CPP.vbs`
öffnet sie ohne Terminal. Sie kann den gespeicherten PC-Mediathekindex lesen,
enthält aber noch keine PC-Mediathekverwaltung. Eine
eingelesene iPod-Datenbank oder deren Sicherung ist eine Geräteansicht und wird
nicht als lokale PC-Mediathek ausgegeben. Es gibt keine Schreib-/Löschaktionen.

Für Geräteansichten zeigt das Fenster das Cover des ausgewählten Titels: die
MHII-Verknüpfung des Datensatzes wird über `read_artwork_preview` in der
`iPod_Control/Artwork/ArtworkDB` aufgelöst, der Rahmen aus der `.ithmb`-Datei
gelesen und über den nativen Rastercodec dekodiert. Fehlende Bilder, unbekannte
Formate und defekte Datenbanken blenden die Vorschau aus, statt eine
Ersatzgrafik zu erfinden. Das Bild wird erst bei der Auswahl geladen und für das
zuletzt gewählte Paar aus Gerät und Bild-ID zwischengespeichert.

Gehört die geöffnete Datenbank zu einem Geräteordner (`iPod_Control/iTunes`),
ergänzt der Fenstertitel das aus `SysInfo` erkannte Modell um Familie und
Generation. Die Auflösung liest nur die kleine `SysInfo`-Datei und wird je
Geräteordner zwischengespeichert; ein unbekanntes Modell bleibt ohne Zusatz.

## 1. Startbares lesendes Qt/C++-Fenster — umgesetzt

- Qt 6.11.3 mit zugehörigem MinGW 13.1.0 privat und prüfsummengeprüft eingerichtet.
  SDK und Compiler bleiben Entwicklungswerkzeuge im ignorierten Cache.
- Echte iTunesDB-/iTunesCDB-Dateien über den nativen Dateidialog öffnen.
- Virtuelle Tabellen- und Baummodelle, ohne Widgets pro Titel. Gefilterte und
  sortierte Zeilenindizes werden einmal auf dem Worker erzeugt.
- Native Menüs, Hell/Dunkel/System und Deutsch/Englisch. Keine globale QSS-
  Neuberechnung. Rechts stehen Musik, Podcasts, Hörbücher, Serien, Filme,
  Videos und Playlists für die tatsächlich geöffnete Datenbank.
- Der echte PC-Index der bisherigen Anwendung ist über Datei lesend zugänglich.
  Seine Kategorien stehen links; die Geräte-Datenbank bleibt rechts und beide
  Datenstände können ohne erneutes Einlesen gewechselt werden. Der Standard für
  PC-Musik ist eine Titelliste. Mehrere gespeicherte Scans werden ausdrücklich
  ausgewählt, nicht zusammengeführt. Nicht mehr referenzierte Cache-Einträge
  erscheinen nicht als Medienbestand.
- Kein simulierter Player oder physisch verbundenes Gerät. Der untere Player
  folgt mit dem echten Wiedergabedienst.

Abnahme bestanden: 17 native/Qt-Testsuiten, einschließlich Modellinvarianten,
4.096 sichtbaren Zeilen, Playlist-Reihenfolge, Unicode-Suche, Theme-/Sprachwechsel
und Fehlerbehandlung. Eine eigenständig gepackte Vorschau wurde unter Windows
ohne Python im PATH gestartet und mit dem Computer-Use-Skill visuell geprüft.
Die Sichtprüfung verwendete eine tatsächliche, nicht persönliche Prüfdatenbank.
Die PC-Anbindung liest echte Python-MediaIndex-Ausgaben, einschließlich laufender
WAL-Datenbanken. Fehler, Sperren, fehlende Snapshot-Zeilen, Sammlungswahl und
Byte-/Titelbudgets werden geprüft. Sie interpretiert keinen Index als aktuellen
Dateiscan oder als Quelle für Geräte-Schreibfreigaben.

## 2. Erster manueller Geräteworkflow

- Geräteidentität, Fähigkeiten, zulässige Pfade, Sperren und Schreibbereitschaft.
- Neue Tracks/Playlists und Löschungen in einem vollständigen Datenbank-Neuaufbau.
  Die strukturelle Komposition bestehender bekannter Listen ist umgesetzt:
  Einfügen, Entfernen, Umordnen, Zähler/Längen und explizite Entfernungsdeltas.
  Die begrenzte Referenzdiagnose erkennt ungültige Identitäten, Playlist- und
  Album-/Künstlerverweise, Master-Abdeckung, Podcast-Gruppen und Ordnerzyklen.
  Der erste durchgängige MP3-Erzeuger mit optionaler neuer Root-Playlist,
  kollisionsfreien IDs, Album-/Künstlerzeilen, Hauptindizes und Live-Smart-Refresh
  ist umgesetzt, ebenso die gemeinsame Vorbereitung mehrerer MP3-Titel mit
  geteilter Identitätsauflösung und einmaliger Aktualisierung der Haupt-/Smart-Listen.
  Weitere Medien-/Geräteprofile, Reparaturen,
  Kategorie-Finalisierung und gegebenenfalls neue Datensatzcontainer bleiben
  offen. Ein grüner Referenzbericht ist keine Geräte-Schreibfreigabe.
- Mediendateien, Cover und Datenbankentwürfe gemeinsam vorbereiten. Je nach Gerät
  Indizes, Kompression und Signaturen abschließen.
- Vorschau an einen überprüften Quellstand binden. Nichtmanuellen Sync und jede
  Löschung bestätigen; veraltete Pläne autorisieren keine Übertragung.
- Aktivierung, Fehler, Abbruch und Wiederherstellung gemeinsam testen.
  Bestehende Backup-Einstellungen davon getrennt erhalten.

Abnahme: Nach Format- und Fehlerfalltests auf realer Hardware prüfen. Standard
bleibt manuelle Verwaltung. Gehörte Folgen werden dadurch weder auf dem PC noch
auf dem iPod automatisch entfernt.

### Stand 4. November 2026

`prepare_media_batch_addition` erzeugt Musik-, Podcast- und Hörbuchdatensätze
(MP3/M4A/M4B) mit passenden Flags, MHOD-Texten, Gruppen in Datensatz 3 und den
Gerätekategorien Musik/Hörbücher. Vollständige MHIT-Bytes werden für die
Datenbankversionen 0x19/0x2d/0x4f gegen den Python-Writer geprüft
(`media_addition_parity.py`, 21 Fälle). Damit steht der Metadaten- und
Kategorie-Teil des manuellen Übertragungswegs.

**Umgesetzt am 4. November 2026:** Medienprüfung, Platzbudget und Dateistaging.
`probe_media_file` liest MP3- und MP4-Audiodateien direkt (kein externes
Werkzeug), `plan_transfer` vergibt kollisionsfreie Gerätepfade und prüft den
freien Speicher, `stage_transfer` kopiert größenverifiziert und räumt bei
Fehlern oder Abbruch vollständig auf. Die CTest-Suite
`media-probe-space-and-staging` deckt echte Dateien und alle Ablehnungspfade ab.

**Umgesetzt am 4. November 2026:** geschützter Schreibvorgang und Oberfläche.
`commit_transfer` prüft Gerät und Anfrage, setzt eine exklusive Sperre, signiert
HASH58-Geräte (nach Kompression), schreibt die Nutzdateien, sichert die alte
Datenbank und ersetzt sie atomar; jeder Fehler und jeder Abbruch setzt zurück.
Im C++-Fenster lassen sich MP3/M4A/M4B auf Musik, Podcasts oder Hörbücher
ziehen; eine Bestätigung mit Größe und Ziel steht davor, der Fortschritt läuft
in der Statusleiste, `Esc` bricht ab. Trägt eine Datei ein Cover und ist das
Gerätemodell bekannt, wird es auf die Formate dieses Modells skaliert, als
eigene Shards plus ArtworkDB geschrieben und im Titel über `artwork_id_ref`
verknüpft; der Status nennt „mit Cover" oder den Grund, warum es entfiel. Kapitel,
die die Datei selbst mitbringt (ID3 `CHAP`, MP4 `chpl`), wandern als MHOD 17 in
die Metadatenliste. Die Suiten
`device-lock-commit-and-rollback` und `transfer-controller-end-to-end` decken
Sperre, Signatur, Sicherung, Rücksetzen und einen vollständigen Lauf ab.

Damit ist der manuelle Übertragungsweg für **HASH58-Geräte** (iPod Classic,
Video, Nano 3G/4G) vollständig. Offen bleiben:

1. **Hardware-Abnahme** — erster Lauf am 4. November 2026 auf einem iPod mini 2G
   (Flash-Mod, 32 GB): Lesen, Playlists, Play Counts und Gerätezeit stimmen mit
   der Referenz überein; dabei wurde ein Zwei-Stunden-Fehler im Podcast-Pfad
   gefunden und behoben (`read_device_time`). Der erste Schreibversuch am
   4. November 2026 endete zweimal **vor** jedem Schreibzugriff: die
   Datenbankversion 0x73 fehlte im Autor (behoben, versionklassenbasiert wie die
   Referenz) und die Datenbank dieses Geräts hat keine Künstlerliste
   (Dataset 8), die der Autor verlangt. Letzteres ist der nächste Kernschritt:
   eine leere MHSD-8-Liste synthetisieren wie `write_mhli_empty`. Danach folgen
   Schreibtest und Sichtprüfung am Gerät sowie Ein-/Auswerfen. Automatische
   Tests ersetzen das nicht.
2. **HASH72/HASHAB** — Nano 5G/6G/7G und Shuffle brauchen die USB-Geräte-UUID
   beziehungsweise den HASHAB-Schlüssel; der Schreibweg weist sie derzeit
   ausdrücklich ab.
3. **Weitere Funktionen** — Cover-Vorschau, Kapitel-Metadaten und das Schreiben
   neuer Cover (Bilddatei → Geräteformate → neue Shards plus ArtworkDB, im Titel
   über `artwork_id_ref` verknüpft) sind vorhanden. Offen bleiben Video,
   Wiedergabe, Podcast-Abos und lokale Playlistverwaltung als eigene
   Arbeitspakete sowie ein Bilddatei-Decoder für JPEG/PNG-Eingaben (der Entwurf
   erwartet bereits dekodierte RGB-Frames).

Die Zahl grüner Formatprüfungen bleibt kein Fertigstellungsgrad der Anwendung.

## 3. Vollständiger Ersatz

Weitere Gerätewege wie SQLite-Datenbanken, HASHAB und Shuffle-Formate benötigen
eigene Implementierungen und Abnahmen. Lokale Mediathek, Podcast-Abos,
Feed-Import/Aktualisierung, Downloads, Wiedergabe, Einstellungen, Playlisteditor
und Installationspakete sind weitere Arbeitspakete. Deutsch/Englisch und die
bisherigen Funktionen bleiben Zielumfang.

Die Zahl grüner Formatprüfungen ist kein Fertigstellungsgrad der Anwendung.
Der vollständige, hardwaregeprüfte Ersatz bleibt ein mehrwöchiger
Entwicklungsumfang. Ein belastbarer Termin erfordert zunächst einen
durchgängigen Geräteworkflow und dessen Fehlerfalltests. Das sichtbare
Desktopfenster und lesende PC-Indexanbindung sind vorhanden. Der native
Ordnerimport ist umgesetzt: `import_media_folder` schreibt den PC-Index
Python-kompatibel (Sammlungsschlüssel und `PCTrack`-Zeilen), und
**Datei → Ordner importieren…** führt ihn im Hintergrund aus, meldet den
Fortschritt, bricht mit `Esc` ab und öffnet die neue Sammlung. Offen sind
Video/Fotos/Playlists im Import sowie Löschungen. Danach folgen der
Podcastkatalog und seine Aktualisierungs-/Downloaddienste. Feed-Leser
(`parse_podcast_feed`, RSS/Atom, gegen feedparser geprüft) und Abo-Speicher
(`subscriptions.json` auf dem Gerät, beidseitig gegen `PodcastFeed` geprüft)
sowie der Netzabruf mit eigener Content-Encoding-Behandlung (`fetch_feed`)
und der fortsetzbare Folgen-Download (`download_local_episode`, inklusive
verschränktem Fortsetzen mit der Referenz) sowie der Podcast-Bereich im Fenster
(`PodcastCatalog`: abonnieren, aktualisieren, herunterladen, entfernen) stehen
bereits. Geladene Folgen lassen sich über den geschützten Schreibpfad auf das
Gerät übertragen, und der Abgleich mit der Gerätedatenbank übernimmt Status,
Track-Nummer und Wiedergabe zurück ins Abo (`podcast_sync.cpp`, gegen
`PodcastTrackMatcher` geprüft) und die Ablage-Regeln
(`plan_podcast_slots` nach `build_podcast_managed_plan`, 17 Fälle gegen die
Referenz geprüft) stehen. Die Play-Counts-Datei wird gelesen und in den
Abgleich eingerechnet (`playcounts.cpp`, 14 Fälle gegen die Referenz geprüft),
aber noch nicht in die Datenbank zurückgeschrieben. Offen sind das *Anwenden*
der Ablage-Regeln (Titel aus der Gerätedatenbank entfernen), das Zurückschreiben
der Wiedergabezähler und das Bearbeiten der Einstellungen im Fenster.
Lokale Playlistdefinitionen und Wiedergabe
werden gesondert angebunden. Der sichere manuelle Geräteworkflow
bleibt parallel dazu der nächste große Kernmeilenstein.
