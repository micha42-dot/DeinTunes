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
Desktopfenster und lesende PC-Indexanbindung sind vorhanden; die nächsten
UI-Schritte sind native Datei-/Ordnerimporte, der Podcastkatalog und seine
Aktualisierungs-/Downloaddienste. Lokale Playlistdefinitionen und Wiedergabe
werden gesondert angebunden. Der sichere manuelle Geräteworkflow
bleibt parallel dazu der nächste große Kernmeilenstein.
