# DeinTunes Desktop

Die schrittweise Migration der iPod-Verwaltung nach C++ wird unter
[cpp/README.md](cpp/README.md) dokumentiert. Datenbankindex und erste Track-/Playlist-
Metadatenleser, Gerätezeiten, Smart-Playlist-/Text-/Kapitelcodecs, Datensatzbearbeitung,
Datenbankentwürfe im Speicher, Bibliotheksindizes, Smart-Playlist-Auswertung,
flache Playlist-Mitgliedschaften, abhängige Smart-Playlist-Aufträge,
Podcast-Gruppierung, HASH58/HASH72, iTunesCDB-Kompression, ArtworkDB-Metadaten
und ITHMB-Rastercodecs sowie der strukturelle Listenaufbau mit Einfügen,
Entfernen und Umordnen und eine Diagnose für IDs und Querverweise sind
implementiert. Ein erster Erzeuger bereitet neue MP3-Titel und normale Playlists
mit kollisionsfreien IDs, Album-/Künstlerdaten und aktualisierten Hauptindizes vor.
Mehrere MP3-Titel lassen sich in einem gemeinsamen Auftrag vorbereiten, mit
geteilten Album-/Künstlerzuordnungen und optionaler Playlist in Eingabereihenfolge.
Die Desktopanwendung verwendet
weiterhin den bisherigen Kern.

Die erste **startbare C++-Datenbankansicht** öffnet echte iTunesDB-/iTunesCDB-Dateien,
filtert und sortiert auf einem Hintergrundthread und zeigt Kategorien und Playlists.
`Start-DeinTunes-CPP.vbs` öffnet die getrennte lokale Vorschau ohne Terminal.
Sie arbeitet ausschließlich lesend. **Datei → PC-Mediathekindex öffnen…** lädt
einen vorhandenen `media-index.sqlite3` aus der bisherigen Anwendung. Die PC-
Kategorien stehen links, die geöffnete iPod-Datenbank rechts. Die Vorschau liest
den letzten gespeicherten Scan; sie scannt keine Ordner und verwaltet noch keine
Abos, lokalen Playlists oder Downloads. Player und Geräte-Schreibweg folgen.
Die [Desktop-Meilensteine](cpp/DESKTOP-PLAN.md)
beschreiben die weitere Umstellung; der normale Starter bleibt bei der bisherigen App.

Native iPod-Verwaltung auf Basis von **iOpenPod / Python / Qt 6**.
Bibliothek, Podcastreihen und Playlists links; Medien mittig; Geräteverwaltung rechts.

Hinweise für [Beiträge und lokale Entwicklung](CONTRIBUTING.md) sowie die
[Vorbereitung der GitHub-Veröffentlichung](GITHUB.md). DeinTunes hieß bisher
PodSync. Vorhandene Installationsordner, Mediatheken und Einstellungen bleiben
kompatibel; ein Umbenennen des bestehenden Ordners ist nicht nötig. Die alten
Start-PodSync-Starter und der Python-Einstieg bleiben als Weiterleitung erhalten.

## Start unter Windows

1. `release/DeinTunes-desktop-windows.zip` in einen beschreibbaren Ordner entpacken.
2. **Start-DeinTunes.vbs** starten (ohne Terminalfenster). **Start-DeinTunes.bat**
   bleibt als kompatibler Einstieg erhalten und schließt seine Konsole sofort.
   Die PC-Mediathek benötigt keinen iPod und
   kein zusätzlich installiertes Python.
3. **Installieren.bat** richtet bei Bedarf Sync-Werkzeuge ein. Der Assistent
   erkennt vorhandene Werkzeuge und bietet portable oder Benutzer-Standardpfade.

Alternativ enthält `release/DeinTunes-native.zip` den Quelltext mit Python-Installer;
dort zuerst **Installieren.bat** ausführen. Diese Variante installiert vollständige
Python-Pakete und belegt mehr Speicher als die eigenständige Desktop-Version.

Im eingerichteten Entwicklungsordner:
`.venv\Scripts\python.exe deintunes_native.py`.

Kein Browser, Webserver, Node.js oder Next.js erforderlich. Einstellungen,
Cache und Backups liegen in `runtime/native-state`. Podcast-Abos und Downloads
sind lokale Bibliotheksdaten. **Datei → Podcasts → Downloadordner…** wählt den Ablageort
neuer Folgen. **Datei → Musikordner festlegen…** öffnet die Musikverwaltung.

## Import und lokale Mediathek

- **Datei → Podcast-Abos importieren…** akzeptiert `.itl`, iTunes-Mediathek-XML
  und OPML. Eine Vorschau zeigt die gefundenen Feed-Adressen. Die Quelldatei
  bleibt unverändert; vorhandene Abos werden übersprungen. Nicht jede ITL-Version
  und nicht jede Bibliothek enthält lesbare Feed-Adressen; der Dialog benennt
  dies und bietet XML/OPML als Alternative an. Der Import lädt keine Audiodateien.
- **Datei → Dateien/Ordner zur Mediathek hinzufügen…** ergänzt einzelne Dateien
  oder weitere Ordner, ohne die übrigen Dateien im Elternordner zu importieren.
- **Neueste Podcasts → Alle Folgen · chronologisch** zeigt auch ältere Folgen
  aller abonnierten Reihen, unabhängig vom Hörstatus (neueste zuerst).
- Normale lokale Playlists lassen sich über **Playlist bearbeiten…** umbenennen,
  ergänzen und per Ziehen sortieren. Änderungen betreffen die Playlist, nicht
  die Mediendateien. Intelligente Playlists behalten ihren Regel-Editor.
- **Ansicht → Sprache / Language** wählt Deutsch oder Englisch für den nächsten
  Programmstart. Eigene Mediennamen und gespeicherte Regelwerte bleiben erhalten.
- **Datei → Podcasts → Alle Feeds aktualisieren** oder **F5** prüft alle
  abonnierten PC-Podcasts auf neue Folgen. Bis zu vier Abrufe laufen parallel;
  die Statuszeile zeigt den Fortschritt. Die Podcastansicht bleibt bedienbar,
  Downloads und Hörstände bleiben erhalten. Einzelne Abruffehler werden angezeigt.
- Rechtsklick auf lokale Episoden: herunterladen, Download entfernen oder
  **Auf den iPod**. Ganze Reihen benötigen weiterhin eine Änderungsvorschau.
- Laufende Übertragungen zeigen ihren aktuellen Schritt links in der Seitenleiste;
  Abbruch ist weiterhin möglich. Nichtmanueller Sync und Löschungen behalten
  ihre erforderlichen Bestätigungen.

## Oberfläche und Sicherheit

- Eine schmale Ortszeile kennzeichnet die aktuelle PC- oder iPod-Ansicht.
  Musik, Podcasts und Playlists verwenden gemeinsame Leisten und Statusflächen.
- Leere Tabellen unterscheiden fehlende Inhalte und erfolglose Suchfilter.
  Die Tabellenköpfe bleiben sichtbar; Playlist-Suche wird erst bei Auswahl verfügbar.
- Native Menüs und Hell-/Dunkel-Schalter.
- Einheitliche Windows-Kontextmenüs; gemeinsame Schrift-, Abstands- und
  Buttonregeln für Löschbestätigungen, Warnungen und Dialogaktionen.
- Unabhängige PC-Mediathek; Podcast-Abos und Downloads ohne angeschlossenen iPod.
- Links nur die PC-Mediathek, rechts die Gerätekategorien; Musik startet als Titelliste.
- Podcastreihen mit ausklappbaren Folgen sowie „Neueste Podcasts“ über alle Abos.
- Downloads mit echtem Fortschritt, Abbruch und erneutem Versuch.
- Download- und Löschaktionen in den Menüs; Entf öffnet die Löschbestätigung.
- Kompakter Player unten und animierte Schalter mit weißem Schiebeknopf.
- Kompakte Episodenzeilen, ausklappbare Details und Reiheneinstellungen.
- Gespeicherte Option für Schnell-Buttons im Menü Ansicht.
- Native Smart Playlists mit Vorschau und Geräte-Regeln.
- Sync-Vorschau plus Bestätigung; Löschungen und Ersetzungen verlangen Zustimmung.
- Weitere iOpenPod-Funktionen wie Fotos, Backups, Tags, Wiedergabe,
  Konvertierung bleiben erhalten. Scrobbling und externe Hörstatistik-Dienste sind entfernt.

Die frühere Web-Anwendung wurde entfernt. Über **Datei → Lokale Mediathek sichern / übernehmen** können
vorhandene alte Datenbanken nach einer Vorschau übernommen werden. Die alte Queue wird nur als
Historie aufbewahrt und führt keine Geräteaktionen aus. Native iPod-Abos werden beim ersten Einlesen
des Geräts ergänzend in die PC-Bibliothek übernommen.

Details: [Umsetzung und Grenzen](NATIVE-MIGRATION.md),
[Repository-Abgleich und Prüfungen](native/upstream-review.md).
PC-Bibliothek, Paketgrößen und Grenzen: [Lokale Mediathek](native/local-library.md).

Sync-Konfiguration: **iPod → Sync-Einstellungen und Vorschau**, auch in der
rechten Seitenleiste. Die [Beschreibung der Sync-Modi](native/sync-settings.md)
erklärt Quellen, Sitzungserkennung und Bestätigungen.

Backups vor dem Sync sind standardmäßig **aus**. Unter Einstellungen → Backups
lassen sich **1–10 Snapshots je Gerät** und ein abschaltbarer **50-Tage-Hinweis**
einstellen. Bestehende ausdrücklich gespeicherte Backup-Modi bleiben erhalten.
Ein neues erfolgreiches Backup setzt die Erinnerungsfrist zurück.

## Projekt und Lizenzen

Autor von **DeinTunes: Michael Förtsch**. Der eigene Projektcode steht unter der
[MIT License](LICENSE), Copyright © 2026 Michael Förtsch. Technische Grundlage
ist **iOpenPod** (MIT License, Copyright © 2025 John Gibbons). **Hilfe → Über DeinTunes…**
nennt die Grundlage und zeigt die lokal mitgelieferten Lizenztexte
der Komponenten, darunter PyQt6, Qt und Python. Die Lizenz des iOpenPod-Codes
ist von den jeweils eigenen Lizenzbedingungen dieser Komponenten zu unterscheiden.
PyQt6 und Mutagen bringen zusätzliche GPL-Pflichten für die Verteilung des
Gesamtpakets mit. Details: [Komponenten und Verteilung](THIRD_PARTY.md).

## Entwicklung

`native/src` enthält Programmcode und Ressourcen, `native/tests` die Tests,
`scripts` die Entwicklungs- und Installationswerkzeuge. `release` bleibt für
Pakete und vorhandene Rückfallsicherungen erhalten. Die private `.venv` ist die
Entwicklungsumgebung; ihre Abhängigkeiten stehen in `native/requirements-dev.txt`.
`native/qa` enthält neu erzeugte Prüfergebnisse und ältere lokale Forschungs-
und Prüfskripte. Nur erzeugte Ergebnisse dürfen pauschal bereinigt werden;
Quelltext und Werkzeuge bleiben erhalten. Die regulär gepflegten Prüfskripte
liegen unter `scripts`. `runtime` wird beim Start
für lokale Zustände erstellt und gehört nicht zum Quelltext.

Die fertig gepackte EXE und ihr `_internal`-Ordner gehören in einen separaten
Installationsordner. Sie werden für die Entwicklung nicht im Projektroot benötigt.

```
.venv\Scripts\python.exe scripts/install_native.py --check
.venv\Scripts\python.exe -m pytest -q -p no:cacheprovider native/tests
.venv\Scripts\python.exe scripts/check_native_ui.py
.venv\Scripts\python.exe scripts/check_upstream.py
.venv\Scripts\python.exe scripts/profile_native_ui.py current
.venv\Scripts\python.exe -m ruff check --config native/ruff.toml native/src/iopenpod
.venv\Scripts\python.exe scripts/package_native.py
.venv\Scripts\python.exe scripts/build_desktop.py
```

Die Originaltests benötigen zusätzlich `pytest`, `pytest-qt`; die Quelltextprüfung
benötigt `ruff`; das Windows-Paket wird mit `PyInstaller` gebaut. Einrichten:
`.venv\Scripts\python.exe -m pip install -r native/requirements-dev.txt`.
Diese Entwicklungswerkzeuge gehören nicht zur Laufzeitinstallation.
Tests verändern keinen angeschlossenen iPod. Die Hardware-Abnahme steht aus.

Windows-Builds und die Entwicklungsumgebung verwenden die geprüfte
Abhängigkeitsauflösung in `native/constraints-windows-py312.txt` für Python 3.12.
Die Windows-Tests unter `.github/workflows/windows-tests.yml` laufen nach einer
Veröffentlichung bei Pushes und Pull Requests. Lokal gibt es noch kein Remote;
es wird nichts automatisch hochgeladen.

Der Farbwechsel aktualisiert bestehende Ansichten, ohne die Mediathek neu
einzulesen. Messverfahren und Grenzen: [Performance-Prüfung](native/performance.md).
