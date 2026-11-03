# Lokale Mediathek und Windows-Paket

## Menüstruktur

- **Ablage:** neue Playlists, Podcast-Abos und Downloads, Musikordner und lokale Sicherungen.
- **Bearbeiten:** Auswahl entfernen, Playlistregeln, Podcast-Reiheneinstellungen, Markierungen und Einstellungen.
- **Ansicht:** PC-/Geräteansichten, Podcastdarstellung, Schnell-Buttons und Erscheinungsbild.
- **Steuerung:** Wiedergabe/Pause sowie vorheriger und nächster Titel.
- **iPod:** Gerät auswählen, manuelle Übertragung, Playlistübertragung, Sync-Vorschau, Geräte-Backups, Verwaltung und Auswerfen.
- **Hilfe:** Protokollordner und „Über DeinTunes“ mit Autor und Lizenzen.

Geräteaktionen sind ohne angeschlossenen iPod deaktiviert. Aktionen für Playlistregeln,
Podcast-Auswahl und Wiedergabe berücksichtigen die gerade aktive Ansicht und Auswahl.
„Auswahl löschen“ entfernt in einer lokalen Playlist ausgewählte Titel nur aus der
Playlist; die vollständige Playlist hat einen eigenen Löschbefehl und Bestätigung.

Die linke Bibliothek gehört ausschließlich zum PC und funktioniert ohne iPod.
Kategorien: **Musik, Podcasts, Hörbücher, Serien, Filme, Videos, Playlists**.
Die Geräteansichten werden über dieselben Kategorien rechts geöffnet.
**Musik** startet als Titelliste; Alben, Künstler und Genres sind innerhalb der
Musikansicht wählbar. Der dauerhafte SQLite-Index liest Tags unveränderter Dateien
nicht bei jedem Scan neu ein. Konfigurierte Ordner werden weiterhin tatsächlich
auf neue, geänderte und entfernte Dateien geprüft.

**Podcasts** zeigt Reihen als ausklappbare Gruppen. **Neueste Podcasts** zeigt
alle abonnierten Folgen des gewählten Zeitraums nach Veröffentlichungsdatum,
unabhängig vom Hörstatus (Standard: letzte 7 Tage, wählbar bis 90 Tage).
Abonnieren, Aktualisieren, Auswahl laden, Downloadliste und Downloadordner liegen
unter **Datei → Podcasts**. Downloads zeigen tatsächlich empfangene Bytes;
Abbruch und Wiederholung stehen in der Downloadliste zur Verfügung.
**Podcast abonnieren…** ist zusätzlich direkt in der Podcastübersicht erreichbar.
Abgebrochene Downloads behalten lokale Teildateien. Wiederholen nutzt HTTP Range
und ETag/Last-Modified, auch nach einem Neustart. Ohne passende Serverunterstützung
oder bei geänderter Datei beginnt der Download sicher von vorn. Erst eine vollständige
Übertragung wird als geladene Audiodatei veröffentlicht; Teilstände bleiben im Downloadordner.
Der Ordnerwechsel betrifft neue Downloads und verschiebt keine vorhandenen Dateien.
Der Standardordner liegt unter `runtime/native-state/data/library/podcasts/downloads`.

Titel und Albumkarten müssen auf **Musik**, Podcastfolgen auf **Podcasts** rechts
gezogen werden. Ein Ablegen auf dem Gerätebild oder einer falschen Kategorie
überträgt nichts. Geräte-Löschungen erfolgen erst nach **Ja/Nein**-Bestätigung,
auch bei Entf. PC-Dateien werden in den Papierkorb verschoben; das Abbestellen
einer Reihe behält ihre schon geladenen Audiodateien.

Der vollständige Episodenkatalog und die Abos liegen in
`runtime/native-state/data/library/podcasts/subscriptions.json`. Geschrieben
wird atomar. Ein beschädigter Katalog wird nicht still überschrieben.
Download-Dateien gehören nicht zum bereinigbaren Transcode-Zwischenspeicher.
Abbestellen löscht keine Audiodateien. Frühere native Geräte-Abos werden beim
ersten Einlesen des jeweiligen iPods ergänzend übernommen; das Gerät wird
dabei nur gelesen. Die Übernahme wird vermerkt, damit spätere Abbestellungen
nicht beim Wiederanschließen rückgängig gemacht werden.

**Playlists** enthält einen lokalen Editor für intelligente Playlists, einschließlich
Vorlagen für meistgehörte Titel, zuletzt geladene Podcasts und längste Titel.
Die Auswertung nutzt vorhandene Metadaten; Hörzahlen vom iPod werden nicht importiert.
Lokale Musik, Hörbücher und geladene Podcastfolgen spielen im unteren Player.
Ein linker Doppelklick startet die Wiedergabe; Rechtsklick bleibt das Kontextmenü.
Podcasts und Hörbücher setzen an der gespeicherten Position fort. Fortschritt wird
alle zehn Sekunden sowie bei Pause, Titelwechsel und Schließen in
`library/playback.sqlite3` gespeichert. Diese Datei ist vom Metadatenindex getrennt,
damit ein laufender Musikscan den Player beim Speichern nicht blockiert.
Ein natürlicher Abschluss zählt eine Wiedergabe, sofern mindestens 30 Sekunden
(bei kurzen Titeln die halbe Laufzeit) tatsächlich gespielt wurden. Seek-Sprünge
zählen nicht als gehörte Zeit. Diese lokalen Zähler stehen Smart Playlists zur Verfügung;
abgeschlossene Podcastfolgen werden lokal als gehört markiert. Es wird nichts gelöscht.
Videos bleiben im externen Standardplayer; dessen Wiedergaben werden nicht erfasst.
Bewertungen lokaler Titel werden weiterhin über den Tag-Editor geändert.
Lokale Smart Playlists und vorhandene M3U-Playlists werden als vollständige
Geräte-Playlists nach Vorschau übertragen. Unterstützte Regeln werden als native
Smart-Playlist-Regeln geschrieben. Bei „längste zuerst“ wird die ausgewertete
Reihenfolge fest übertragen, da diese Sortierung kein natives Live-Update erlaubt.

**Datei → Lokale Mediathek sichern / übernehmen** sichert lokale Einstellungen,
Abos, Playlistdefinitionen und lokalen Wiedergabefortschritt ohne Audiodateien. Eine geprüfte Wiederherstellung
wird beim nächsten Start angewandt; vorher wird der aktuelle Metadatenstand gesichert.
Die alte `podsync.db` kann nach Vorschau ergänzend übernommen werden. Vorhandene
Medien bleiben an ihrem bisherigen Ort. Die alte Sync-Queue wird nicht ausgeführt.

Backups vor dem Sync sind standardmäßig deaktiviert. Die Aufbewahrung lässt sich
auf 1–10 Snapshots je Gerät begrenzen (Standard 5; bisher unbegrenzt wird 10).
Bei deaktivierten Backups erscheint nach 50 Tagen ein kleiner, nicht blockierender
Hinweis für das wieder angeschlossene, eindeutig identifizierte Gerät. Der erste
Kontakt startet die Frist; ein erfolgreiches Backup oder ein angezeigter Hinweis
startet sie erneut. „Nicht mehr erinnern“ und der Schalter in den Backup-Einstellungen
deaktivieren den Hinweis. Alle Fristen werden lokal dauerhaft gespeichert.

## Intelligente Playlists

Die PC-Playlists stehen in der linken Bibliotheksleiste. Die Mitte zeigt Titel,
Interpret, Album/Podcast und Dauer als sortierbare, durchsuchbare Tabelle.
**Datei → Neu** bietet normale und intelligente Playlists; Vorlagen liegen auch
unter **Neue Playlist…** oben auf der Playlistseite. Regeln werden im separaten Editor
bearbeitet, Übertragung und Löschen sind im Kontextmenü erreichbar.
Normale lokale Playlists lassen sich mit Dateien aus dem Explorer oder über
**Zur Playlist hinzufügen** in der Titelliste befüllen. Entfernen eines Titels
aus einer solchen Playlist löscht nach Bestätigung nur dessen Zugehörigkeit.
Importierte M3U-/M3U8-Listen können direkt ergänzt werden, per Drag & Drop oder
über „Zur Playlist hinzufügen“. Kontextmenü und Entf entfernen nach Bestätigung
nur die ausgewählte Zugehörigkeit. Die Datei wird atomar ersetzt; Kommentare,
Stream-URLs, fehlende Einträge, Zeichenkodierung und Zeilenenden bleiben erhalten.
Ein zwischenzeitlich geänderter Inhalt oder ein Schreibfehler bricht das Speichern
ab. PLS-/XSPF-Dateien bleiben zum Anzeigen und Übertragen verfügbar.

Einlesen und Auswerten laufen im Hintergrund. Je Ansicht arbeitet höchstens
eine Berechnung; weitere Anforderungen werden auf die neueste zusammengefasst.
Veraltete Ergebnisse werden verworfen, geschlossene Editoren nicht aktualisiert.
Speichern wird erst mit passender Vorschau freigegeben. Titel werden in einer
virtuellen Tabelle angezeigt; ein regelmäßiger Refresh startet nur bei geänderten
Quelldaten oder zeitabhängigen Regeln eine neue Auswertung.

Der Editor unterstützt verschachtelte Alle-/Beliebige-Regelgruppen, passende
Text- und Zahlenoperatoren, Begrenzungen nach Titeln, Minuten, Stunden, MB oder
GB sowie die nativen Sortierungen. Andere lokale intelligente Playlists können
als Regel referenziert werden. Fehlende Referenzen und Zyklen werden gemeldet.
Die Vorschau verwendet echte lokale Metadaten; heruntergeladene Podcasts werden
auch außerhalb des Musikordners in den Metadatenindex aufgenommen.

Bei deaktiviertem automatischem Aktualisieren bleiben die beim Speichern
ausgewählten Dateipfade erhalten. Beim Übertragen werden native iPod-Regeln
und abhängige Playlists gemeinsam vorbereitet und vor dem Sync bestätigt.
Die Sonderauswahl „Längste Titel“ wird als feste Auswahl übertragen: Eine native
Live-Sortierung nach Länge ist im verwendeten iPod-Format nicht verfügbar.
Die Auswertung auf physischer Hardware bleibt geräteabhängig und ist durch
die Tests des binären Schreib-/Lesewegs allein nicht nachgewiesen.

Auch der Import einer Playlist direkt in der Geräteansicht läuft über die
gemeinsame Sync-Vorschau und abschließende Bestätigung.

## Netzwerkprüfung am 30. September 2026

Die vom Nutzer gemeldeten NPR- und Tagesschau-Adressen wurden mit dem echten
Feedparser erfolgreich abgerufen (jeweils eine aktuell angebotene Folge).
Der isolierte Downloadtest lud eine Tagesschau-Folge mit 2.405.131 Bytes und
150,3 Sekunden Laufzeit und prüfte Abonnement und Dateipfad nach erneutem Einlesen.
In der eingeschränkten Ausführungsumgebung scheiterten beide Anfragen mit
WinError 10013; außerhalb dieser Einschränkung funktionierten sie. DeinTunes
unterscheidet diesen Zugriffsfehler jetzt von einem nicht erreichbaren Server.
Firewall- oder Betriebssystemregeln werden nicht verändert.

Grundlagen: [Apple – intelligente Playlists](https://support.apple.com/de-de/guide/itunes/itns3001/windows),
[libgpod – native Felder und Grenzen](https://github.com/gtkpod/libgpod/blob/master/src/itdb.h),
[libgpod – Auswertung](https://github.com/gtkpod/libgpod/blob/master/src/itdb_playlist.c).

## Paketarten und Platzbedarf

`DeinTunes-native.zip` enthält Quelltext und den bisherigen Python-Installer.
Dieser installiert vollständige Abhängigkeiten in `.venv` beziehungsweise
`runtime/packages`. Der untersuchte Entwicklungsordner belegte vor dem
Release-Build etwa 402 MiB: 350 MiB Python-Pakete (davon 195 MiB Qt), 33 MiB
Quelltext/Tests/QA und 18 MiB Quelltext-ZIP. Das ist keine Messung eines
reduzierten Endnutzerpakets. Eine Installation optionaler FFmpeg-Werkzeuge
benötigt zusätzlich Platz (der Installer zeigt diesen separat an).

`DeinTunes-desktop-windows.zip` enthält stattdessen eine eigenständige
`DeinTunes.exe` mit den ermittelten Laufzeitabhängigkeiten. Python muss nicht
zusätzlich installiert werden. Entpacken und **Start-DeinTunes.vbs** reichen
für die PC-Mediathek. **Installieren.bat** prüft vorhandene Sync-Werkzeuge und
bietet deren portable oder Benutzer-Installation an. FFmpeg bleibt optional.
Das Original verwendet ebenfalls einen PyInstaller-Build:
https://github.com/TheRealSavi/iOpenPod/blob/main/iOpenPod.spec

Build: `python scripts/build_desktop.py` (private Entwicklungsumgebung mit
PyInstaller 6.16.0). Build-Dateien entstehen in einem temporären Verzeichnis.
Vor dem Verpacken werden die tatsächliche EXE und der PowerShell-Launcher
geprüft, einschließlich Offline-Navigation, Farbwechsel, WASM/HASHAB,
USB-Bibliothek und Multimedia. Gemessene Byte-Größen stehen in
`native/qa/desktop-build.json`. Ein Hardware-Sync wird dabei nicht ausgeführt.

## Prüfung der lokalen Bibliothek

`native/tests/test_local_library.py` prüft Persistenz, Datenverlustschutz,
einmalige Übernahme, Filter/Zeilenidentität und einen echten Scan einer
temporären Audiodatei. `scripts/check_local_podcasts_online.py` abonniert in
einem temporären Profil den echten Tagesschau-Feed, lädt eine kurze Folge,
prüft deren Audiodaten und lädt den gespeicherten Katalog erneut.

## Inhaltsangaben aus Podcastfeeds

Podcastreihen zeigen eine kurze Beschreibung des Formats unter Titel und Datum.
Episoden zeigen eine Themenvorschau. In der Reihenansicht lässt sich die einzelne
Folge nochmals aufklappen, um den vollständigen Text direkt darunter zu lesen;
lange Inhalte sind scrollbar. In „Neueste Podcasts“ erweitert „Details“ die
Vorschau innerhalb der Episode. Ausführliches RSS-/Atom-Content hat Vorrang vor
kurzen Untertiteln. HTML wird als Text mit Absätzen dargestellt, ohne Bilder,
Skripte oder andere externe Inhalte nachzuladen.

Bereits gespeicherte kurze Beschreibungen werden beim nächsten Feed-Update
durch den vollständigen angebotenen Text ersetzt. In der Geräteansicht wird
vorhandene iPod-Metadatenbeschreibung verwendet; bei einer bekannten übertragenen
Folge kann ihre lokal gespeicherte RSS-Inhaltsangabe ergänzt werden.

## Downloadorte und Auswahl

Beim Wechsel des Downloadordners bleiben vorhandene Dateien an ihrem Ort.
Bisherige Downloadwurzeln werden dauerhaft gespeichert. Der interne geschützte
Löschpfad akzeptiert nur Dateien innerhalb freigegebener Wurzeln und lehnt
Verknüpfungen aus diesen Verzeichnissen heraus ab. Das normale PC-Kontextmenü
verwendet weiterhin den Windows-Papierkorb unabhängig vom aktuellen Downloadort.

Mehrfachauswahl lässt sich gemeinsam in den Podcastbereich des iPods ziehen.
Sobald eine ganze Reihe zur Auswahl gehört, bleibt die Sync-Bestätigung Pflicht.
Eine Auswahl einzelner Folgen bleibt auch beim Aktualisieren einer eingeklappten
Reihe erhalten.

## Hörstatus-Journal

Ab Release 2026.10.21 werden manuell gesetzte Hörstände und abgeschlossene lokale
Podcast-Wiedergaben zusätzlich in `listening.sqlite3` im Podcast-Metadatenordner
verwaltet. Der Hörstatus wird sofort transaktional gespeichert, ohne die gesamten
RSS-Inhaltsangaben erneut zu schreiben. Beim Laden und bei vollständigen
Katalogspeicherungen werden diese neueren Zustände übernommen. Ein Fehler setzt
keinen Katalog zurück und wird angezeigt; nach einem verweigerten Schreibvorgang
zeigt die Oberfläche wieder den tatsächlich gespeicherten Zustand.

Intelligente Playlists erkennen Änderungen am Journal und lesen dessen Hörstände.
Metadatensicherungen enthalten es als `podcast-listening.sqlite3`. Eine ältere
Sicherung ohne Journal wird mit ihren eigenen Hörständen wiederhergestellt;
ein neueres Journal darf diese nicht überlagern. Vor der Wiederherstellung wird
weiterhin eine Sicherheitssicherung erstellt. Mediendateien werden nicht bewegt
oder gelöscht. Beschädigte oder unbekannte Journalversionen werden nicht
stillschweigend durch einen leeren Zustand ersetzt.

## Katalogformat und Codec

Release 2026.10.21.1 behält das vorhandene JSON-Format und das Hörstatus-Journal
bei. Der schnellere Encoder ändert keine Abos, Downloadorte oder Hörstände.
Große ältere Ganzzahlen sowie NaN-/Infinity-Werte bleiben über einen kompatiblen
Speicherpfad erhalten. Ungültige neue Daten oder eine beschädigte beziehungsweise
strukturell falsche bestehende Katalogdatei führen zu einem Fehler, bevor die
Katalogdatei ersetzt wird. Auch die vorherige Sicherungsdatei bleibt dann erhalten.
