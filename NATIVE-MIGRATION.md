# DeinTunes Desktop – nativer iOpenPod-Umbau

Die weitere Oberfläche basiert auf **iOpenPod 1.68.1 / Python / Qt 6**.
Es wird kein Browser, Node.js, Next.js-Build oder Flask-Server zum Start benötigt.
Die frühere Web-Anwendung und ihre Entwicklungsdateien wurden entfernt.
Vorhandene frühere Nutzerdaten können nach Vorschau aus einer alten `podsync.db` übernommen werden.

## Start und Installation

1. `release/DeinTunes-native.zip` vollständig in einen beschreibbaren Ordner entpacken.
2. `Installieren.bat` starten. Vorhandenes Python und Medienwerkzeuge werden erkannt.
   Fehlende Laufzeiten können portabel oder im Benutzer-Standardverzeichnis
   eingerichtet werden. Die Python-Pakete einschließlich Qt bleiben privat im
   Programmordner. Die Ersteinrichtung benötigt Internet.
3. `Start-DeinTunes.vbs` öffnet ohne Terminalfenster die native Oberfläche.

Im Entwicklungsordner kann die bereits eingerichtete Umgebung direkt starten:
`.venv\Scripts\python.exe deintunes_native.py`.

Die native Installationskonfiguration liegt in `runtime/installation-native.json`;
Einstellungen, Cache, Protokolle und Backups unter `runtime/native-state`.
Das Windows-Benutzerprofil wird vom nativen Launcher nicht umgebogen.
`PODSYNC_NATIVE_DATA_DIR` kann beim direkten Python-Start einen anderen Datenordner
festlegen. Die vorhandenen iOpenPod-Einstellungen und `podsync.db` bleiben erhalten.

## Übernommene Funktionen

Der angepasste iOpenPod-Quelltext liegt unter `native/src/iopenpod`.
`native/upstream-manifest.json` enthält Repository-Commit und SHA-256 jedes ursprünglichen
Quelldatei-/Ressourcenstands; die MIT-Lizenz liegt daneben. Abgesehen vom ausdrücklich
entfernten Scrobbling bleiben die übernommenen Upstream-Funktionsbereiche erhalten.
Abhängigkeiten behalten ihre eigenen Lizenzen.

| Bereich | Native Umsetzung |
|---|---|
| Layout | Bibliotheksnavigation links, Originalansichten mittig, Geräteinfos und Aktionen rechts |
| Podcasts | Originale Reihenliste links mit Zurück-Button; Episoden und Einstellungen mittig |
| Gerätebereiche | Musik, Podcasts, Hörbücher, Serien, Filme, Videos und Playlists rechts; Gerätefähigkeiten steuern die Verfügbarkeit |
| Musik | Alben, Künstler, Genres, Titel, Suche, Wiedergabe, Tag-Bearbeitung und Export bleiben erhalten |
| Playlists | Originaler normaler und intelligenter Playlist-Editor, Ordner, Auswertung und Geräte-Schreibweg |
| Smart Playlists | Echte MHOD50/51-Regeln in der iTunesDB, einschließlich Live-Update-Option; keine reine lokale Ergebnisliste |
| Medien | Fotos, Fotoalben, Hörbücher, Filme, TV-Sendungen und Musikvideos bleiben erreichbar |
| Wartung | Backups, Wiederherstellung, Tag-Normalisierung, Datenbankanalyse und Forensik |
| Synchronisation | Originale selektive Auswahl, Konvertierung, Sync-Vorschau, Fortschritt und Fehlerbehandlung |
| Drag & Drop | Lokale Titel, Albumkarten und Podcastfolgen auf die passende Kategorie rechts; reine manuelle Audioergänzungen starten direkt, sonst Vorschau und Bestätigung |
| Darstellung | DeinTunes Light/Dark sowie alle vorhandenen Themes und Einstellungen |

Das tatsächliche Live-Update intelligenter Regeln **auf dem Gerät** hängt vom
iPod-Modell, der Firmware und den Regeln ab. Das Schreiben und erneute Lesen der
binären Regelblöcke wird getestet; Hardwareverhalten ist noch nicht abgenommen.

## Schutz vor versehentlichen Änderungen

Jeder aus der Sync-Vorschau gestartete Plan bekommt eine zusätzliche abschließende
Bestätigung mit Zielpfad und tatsächlichen ausgewählten Aktionen. Abbrechen ist
Standard. Enthält der Plan Löschungen, Dateiersetzungen, Playliständerungen,
Fotoentfernungen oder automatische Bereinigungen verwaister Inhalte, muss zusätzlich
eine ausdrückliche Checkbox bestätigt werden. Die vorhandenen Vorschauen und
Backup-Funktionen bleiben bestehen. Playlist-Speichern und manuelle Smart-Playlist-
Neuauswertung fragen ebenfalls vor dem Schreiben. Bestehende native Dialoge für
Wiederherstellung und andere gezielte Wartungsaktionen bleiben erhalten.

## Grenzen des bisherigen Umbaus

- Musikverwaltung und Podcast-Abos funktionieren jetzt unabhängig vom Gerät;
  siehe [Lokale Mediathek](native/local-library.md). Die Übernahme von Abonnements und
  Playlists aus der früheren Web-Datenbank ist im Ablage-Menü nach Vorschau verfügbar;
  alte Queue-Einträge bleiben reine Historie.
  Die bisherigen Nutzerdaten werden weder überschrieben noch gelöscht.
- Die häufig verwendeten Oberflächen und Standarddialoge sind deutsch; einzelne
  technische Diagnose- und Wartungsansichten enthalten noch Originaltexte.
- Ein echter Geräte-Sync, Firmware-Live-Update und Drag & Drop mit realen Medien
  auf einen angeschlossenen iPod sind noch nicht als Hardwaretest abgenommen.
- Der Installer wurde lokal auf Syntax, Abhängigkeiten und Pfadgrenzen geprüft;
  eine neue Windows-Installation und der portable Python-3.13-Pfad sind noch nicht
  vollständig auf einem zweiten PC erprobt.

## Entwicklung und Prüfung

```
.venv\Scripts\python.exe -m pytest -q -p no:cacheprovider native/tests
.venv\Scripts\python.exe scripts/check_native_ui.py
.venv\Scripts\python.exe scripts/install_native.py --check
.venv\Scripts\python.exe scripts/package_native.py
```

Die Qt-Prüfung verwendet echte Widgets mit einem leeren, separaten Testprofil,
keinen erfundenen iPod und keine erfundenen Medien. Screenshots entstehen unter
`native/qa`. Das Paket enthält weder diese Testprofile noch Caches, Medien,
Python-/Qt-Laufzeiten oder Entwicklungsabhängigkeiten. Qt wird bei der Einrichtung
installiert; die ZIP-Größe ist deshalb nicht die fertig installierte Größe.

Repository-Abgleich: [native/upstream-review.md](native/upstream-review.md).
