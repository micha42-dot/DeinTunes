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
nicht als lokale PC-Mediathek ausgegeben. Schreibaktionen sind der Dateiimport
per Ziehen und Ablegen, „Play Counts übernehmen…" und „Titel vom iPod
entfernen…" und „iPod auswerfen…" im Dateimenü; die erste plant den Entwurf,
fragt nach und schreibt erst nach der Bestätigung, die zweite prüft Pfad und
Volume-Wurzel, flusht, sperrt und übergibt das Laufwerk dem Betriebssystem.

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
   (Dataset 8), die der Autor verlangt. Beides ist umgesetzt: der Autor
   synthetisiert eine leere MHSD-8-Liste wie `write_mhli_empty` (bytegleich aus
   `generated_authoring.hpp`) und die 0x73-Klasse folgt der Referenz. Der
   Schreibtest auf dem Gerät ist gelaufen (506 → 507 Tracks, Künstlerliste
   angelegt), das Entfernen ebenfalls (507 → 506, alle 506 verbliebenen Tracks
   byte-identisch). Offen bleiben die Sichtprüfung am Gerät und der echte
   Unmount beim Auswerfen; die Ablehnungspfade sind getestet.
2. **HASH72/HASHAB** — HASH72 schreibt der Port seit §38: das Signaturmaterial
   liegt in `iPod_Control/Device/HashInfo` auf dem Gerät, nicht hinter einer
   USB-Abfrage. Offen bleibt **HASHAB** für den Shuffle — und zwar nicht wegen
   eines Schlüssels: die Referenz führt ein **WASM-Blob** aus
   (`itunesdb_writer/wasm/calcHashAB.wasm`, aus `dstaley/hashab`, The Unlicense),
   einen White-Box-AES. Der Quelltext liegt nicht bei, nur ein Prüfvektor
   (`tests/hashab-vectors.json`). Siehe §39.
3. **Weitere Funktionen** — Cover-Vorschau, Kapitel-Metadaten, das Schreiben
   neuer Cover (Bilddatei → Geräteformate → neue Shards plus ArtworkDB, im Titel
   über `artwork_id_ref` verknüpft, JPEG/PNG über Qt dekodiert), Video-Import in
   den PC-Index, lokale Wiedergabe samt Journal, Podcast-Abos mit Ablage-Regeln
   und lokale M3U/PLS/XSPF-Playlistbearbeitung sind vorhanden, ebenso die
   lesende Geräteprüfung (`check_device_integrity`, Referenz
   `sync/integrity.py`) und der iTunes-Schutz (`protect_from_itunes`, Referenz
   `sync/itunes_prefs.py`: manueller Sync, kein Auto-Start, History-Block),
   dazu die Geräteübersicht (`deviceSummary`: Modell, Identität, Signatur,
   Datenbank, Speicher, Zähler).
   Offen bleiben Fotos (eigener Foto-Datenbankpfad), Transkodierung fremder
   Container, die `iTunesPrefs.plist`-Totals und die Sichtprüfung am Gerät.

**Umgesetzt und am Gerät abgenommen am 5. November 2026:** Der Musikweg schreibt
jetzt wirklich auf einen iPod mini 2G. Fünf Blocker aus echten Apple-Daten sind
behoben: fehlende Künstlerliste (Container wird byte-gleich zur Referenz
angelegt und mit den bereits referenzierten Künstlern gefüllt), zu strenge
Referenzdiagnose für Geräte ohne Künstlerliste, unbekannte Indexkategorie 36,
Master ohne MHOD 53 und Podcast-Gruppen mit Album-Textvarianten. Ergebnis nach
zwei Schreibvorgängen: 507 Tracks, 263 Alben, 234 Künstler, 5 Playlists; die
Python-Referenz liest alles, `cpp/tests/device_diff_check.py` bestätigt 499
byte-identische Alt-Tracks und 7 gezielte Reparaturen. Details in `README.md`.

**Ebenfalls am Gerät abgenommen:** die Play Counts wandern zurück in die
Datenbank (`commit_play_counts`). Die Deltas werden über
`rewrite_database_records` gefaltet, die alte Datenbank gesichert, die Datei
atomar ersetzt und danach der Geräte-Sync-State gelöscht (`Play Counts`,
`iTunesStats`, `PlayCounts.plist`, `OTGPlaylistInfo`) — derselbe Ablauf wie in
der Referenz. Auf dem Gerät: 3 Tracks geändert, 504 von 507 byte-identisch,
Datei entfernt, zweiter Aufruf ohne Wirkung. Im Fenster: „Play Counts
übernehmen…" im Dateimenü.

Die Zahl grüner Formatprüfungen bleibt kein Fertigstellungsgrad der Anwendung.

## 2a. GUI-Vorgaben (verbindlich)

Das Fenster folgt **Layout und Funktionen der beibehaltenen Referenz**, nicht einem
eigenen Entwurf. Maßgeblich sind:

- `native/src/iopenpod/gui/app.py` — `MainWindow._build_ui` (Zeile ~736) und
  `self.centralStack` (QStackedWidget): die Referenz hat **Seiten** (Gerät,
  Bibliothek, Sync, Podcasts, Fotos, Einstellungen) statt einer einzigen Tabelle.
- `native/src/iopenpod/gui/window_layout.py` — Fenstergrößen, Splits, Ränder.
- `native/src/iopenpod/gui/styles.py` — Farben, Abstände, Zustände.
- `syncConfirmation.py`, `syncSummary.py`, `device_warnings.py`, `notifications.py`,
  `latestTask.py`, `podcastDrag.py` — die zugehörigen Dialoge und Rückmeldungen.

Vorgehen bei jedem UI-Schritt: **erst** die Referenzstelle lesen (Seitenaufbau,
Beschriftungen, Reihenfolge, Dialogtexte), **dann** im Qt-Fenster nachbilden und
im Qt-Test die Struktur prüfen (Objektnamen der Seiten/Aktionen, aktivierte
Zustände, Beschriftungen). Deutsch/Englisch bleibt wie in der Referenz doppelt.
Abweichungen nur, wenn eine Referenzfunktion im Port noch nicht existiert; dann
wird der Menüpunkt/die Seite sichtbar deaktiviert statt weggelassen.

**Struktur der Referenz (aus `app.py` abgeleitet, Vorgabe für den Umbau):**

- Links eine **Sidebar** (`self.sidebar`) mit Geräteinfo, Kategorien
  (Musik, Videos, Podcasts, Fotos) und Zuständen: `selectCategory`,
  `setEjectAvailable`, `setVideoVisible`/`setPodcastVisible`/`setPhotoVisible`,
  `setTagFixesAvailable`/`setTagFixCount`, `show_save_indicator`,
  `updateDeviceInfo`, `clearDeviceInfo`, `resetLibraryCategory`.
- Rechts ein **`QStackedWidget`** (`self.centralStack`) mit Seiten; Index 0 ist
  die Startseite, Index 5 die „Datenbank-Speicher"-Seite
  (`_DATABASE_STORAGE_PAGE_INDEX = 5`). Seitenwechsel über
  `centralStack.setCurrentIndex(...)`, Standardseite über
  `_refresh_default_page_state()`.
- Zustand wird beim Neuaufbau **wiederhergestellt**: aktuelle Seite
  (`restore_page`, geklemmt auf `count()-1`) und gewählte Kategorie
  (`restore_category`) werden nach einem Rescan erneut gesetzt.
- Umsetzung im Port: `sidebar_` (eigenes Widget mit denselben Methoden) +
  `central_` (`QStackedWidget`) in `window.cpp`; die Objektnamen der Seiten und
  Sidebar-Einträge werden im Qt-Test geprüft.
- **Bewährte Bauform für die Sidebar** (aus zwei verworfenen Anläufen):
  *kein* `Q_OBJECT`/eigenes Signal (Callback `std::function<void(int)>` statt
  moc), Kategorien als checkable `QPushButton` mit Objektnamen
  `sidebarCategory0…4` (keine `QListWidget::item()`-Nullzugriffe), Status als
  `QLabel` `sidebarEject`/`sidebarTagFixes`/`sidebarSave`, Geräteblock
  `sidebarDeviceName`/`sidebarDeviceDetail`; Zustand (Auswerfen verfügbar,
  Tag-Fix-Zähler) über dynamische Properties (`available`, `count`), damit
  `retranslate(bool)` die Texte ohne zusätzliche Member rekonstruieren kann.
  Datei zuerst in `deintunes_qt_view` eintragen und bauen, **bevor** `window.cpp`
  sie benutzt.

### Umgesetzt am 5. November 2026

`cpp/desktop/sidebar.{hpp,cpp}` trägt die Sidebar mit den oben genannten Methoden:
Kategorien Gerät, Musik, Videos, Podcasts, Fotos als `QPushButton`
`sidebarCategory0…4`, Auswurf, Tag-Fixes und Speicherzustand als `QLabel`
`sidebarEject`/`sidebarTagFixes`/`sidebarSave`, Geräteblock als
`sidebarDeviceName`/`sidebarDeviceDetail`/`sidebarDeviceSummary`. Der Callback
`std::function<void(int)> category_changed` ersetzt das pyqtSignal; `available`
und `count` liegen als dynamische Properties vor.

`window.cpp` setzt links die Sidebar und rechts `QStackedWidget` `centralStack`
mit sechs Seiten: `pageDevice` (Gerät; Tabelle, Suchfilter, beide Quellenbäume,
Covervorschau und Podcast-Dock), `pageLibrary`, `pagePodcasts` sowie
`pageSync`/`pagePhotos`/`pageSettings` als sichtbar deaktivierte Seiten
(`available=false`). Der Seitenwechsel läuft über die Sidebar-Kategorie
(`showCategory`; Musik und Videos committen zusätzlich ihre Medienart), `setPage`
klemmt wie `app.py:1216`, und `applyPageState` stellt Seite und Kategorie nach
Sprachwechsel oder erneutem Einlesen wieder her. Der Geräteblock wird aus dem
geladenen Datenstand gefüllt (`app.py:1456-1487`) und beim Schließen geleert; die
Kategorie „Fotos“ bleibt sichtbar, aber deaktiviert, weil der Foto-Schreibweg
fehlt.

Tests: `sidebar-tests` (`sidebar-structure-and-state`) und die erweiterten
`qt-window-tests` (Seitenreihenfolge, Umschaltung, Klemmung,
Deaktiviert-Zustände, Zustandserhalt).

**iTunesPrefs.plist-Totals (5. November 2026, erledigt):** `prefs_plist.{hpp,cpp}`
liest und schreibt `EstimatedDeviceTotals` bytegleich zu `plistlib`;
`protect_from_itunes` schreibt die Plist jetzt mit (eingebettetes `iPodPrefs`,
neu berechnete Totals, sechzehn Standard-Arrays, fremde Schlüssel bleiben), und
die Geräteübersicht zeigt die vom Gerät gemeldeten Totals.

**Foto-Writer (5. November 2026, Entwurf):** `build_photo_database` schreibt
`mhfd`/`mhsd`/`mhli`/`mhii`/`mhla`/`mhba`/`mhlf`/`mhif` bytegleich zum
Referenz-Serializer (`photos.py:1222-1414`), samt Pfad- und Basenamensregeln.
Die `.ithmb`-Kacheln fehlen noch (kein Bilddecoder im Kern), deshalb schreibt
der Port die Datenbank nicht auf ein Gerät und `pagePhotos` bleibt sichtbar
deaktiviert. Beim Bau wurde der Leser korrigiert (MHOD-Text ab `+12` wie
`_parse_mhod_string`).

**Sync-Plan light (5. November 2026, erledigt):** `desktop/sync_plan.{hpp,cpp}`
baut die Vorschau aus `plan_podcast_slots`, den Gerätegrößen, den
heruntergeladenen Dateien und dem freien Platz (Reihenfolge Entfernungen →
Übertragungen → fehlende Downloads, Bytes je Richtung, `fits` mit zuerst
freigegebenem Platz, DE/EN). `pageSync` ist damit eine echte Seite:
**Datei → Sync-Plan…** (`syncPlan`) zeigt Zusammenfassung und Zeilen in
`syncPlanText`, der Hinweis nennt „Ablage anwenden…“ als Schreibweg und den
fehlenden vollständigen Sync-Schreiber. `sync-plan-preview` und der Qt-Test
decken Plan, Texte, Aktion und Seitenwechsel ab.

**Foto-Seite (5. November 2026):** `pagePhotos` übernimmt `_build_ui` aus
`gui/widgets/photoBrowser.py`: Kopf mit „Neues Album…“, Drei-Spalten-Splitter
240/760/340 (Alben `photoAlbums`, Raster `photoGrid`, Betrachter
`photoViewerTitle`/`photoViewerPreview`/`photoViewerSummary`), Thumbnail-Verweise
im Leser (`PhotoEntry::thumbs`) und Kacheldekodierung in `photo_image`; die
Sidebar-Kategorie „Fotos“ ist nur bei gültiger `Photo Database` bedienbar.

**Foto-Export (5. November 2026, erledigt):** „Exportieren…“ folgt
`photoBrowser.py:1787-1810` (Speichern-Dialog mit den Referenzfiltern, Vorschlag
aus `_default_export_filename`, Vollbilddatei aus dem MHOD(5)-Block, sonst größte
Kachel) und ist nur bei ausgewähltem Foto aktiv.

**GUI-Stufe 1 (5. November 2026, erledigt):** Shell nach `window_layout.py`/
`podsyncHeader.py`/`podsyncShell.py`: 48-px-Kopf `podsyncHeader` mit Marke
`headerBrand`, links `podsyncLibrary` (Abschnitte „AUF DIESEM PC“/„AUF DIESEM
IPOD“, Kategorien `libraryCategory0…4`), Mitte `contentPane` mit `locationBar` +
`centralStack`, rechts die Sidebar. Kategorieklick setzt Seite und Ortzeile; der
Qt-Test prüft Struktur und Wechsel. Nächste Stufe: `musicBrowser`-Kategorien mit
`MBListView`-Spalten/Sortierung und die Detailspalte (`browserTrack`).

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
Fortschritt, bricht mit `Esc` ab und öffnet die neue Sammlung. MP4/M4V sind
inzwischen mit dabei: Die Dauer kommt aus dem Movie-Header, die Art aus dem
`stik`-Tag, und die Kategorie folgt der Referenz (`movies`, `tv_shows`,
`videos`). Fotos bleiben dem separaten Foto-Datenbankpfad vorbehalten
(`photos.py`), nicht dem PC-Index. Die Wartung des PC-Index (`set_index_checked`,
`invalidate_index_entries`, `record_index_play`, `remove_index_entries` samt
„Aus dem PC-Index entfernen…") und das Bearbeiten lokaler
M3U-Playlists steht bereits (`edit_m3u`, bytegleich gegen die Referenz geprüft,
mit `playlist_file_parity.py`) und ist als „Zu Playlist hinzufügen…"/„Aus
Playlist entfernen…" im Bearbeiten-Menü angebunden. Das lokale
Wiedergabe-Journal (`PlaybackStore`/`PlaybackJournal`, WAL-SQLite, gegen
`playback_store.py` geprüft) und die Wiedergabe im Fenster (Windows-MCI-Player,
Menü „Wiedergabe", Doppelklick, Fortschritt im Journal) stehen ebenfalls. Danach
folgen der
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
und inzwischen auch über „Play Counts übernehmen…" in die Datenbank
zurückgeschrieben (`commit_play_counts`, auf dem Gerät belegt). Ein einzelner
Gerätetitel lässt sich über „Titel vom iPod entfernen…" löschen
(`prepare_media_removal`/`commit_removal`, ebenfalls auf dem Gerät belegt).
Auch das Bearbeiten der Ablage-Einstellungen im Fenster
(`PodcastCatalog::update_settings`: Folgenzahl, Füllmodus, Altersgrenze,
Entfernungs-Methode) und das Anwenden der Regeln (`plan_podcast_slots` →
`commit_removal`, danach Transfer der bereits geladenen Folgen) sind umgesetzt.
Lokale Playlistdefinitionen und Wiedergabe
werden gesondert angebunden. Der sichere manuelle Geräteworkflow bleibt parallel dazu der nächste große Kernmeilenstein.

## 5. November 2026: Gestaltungsschicht und Menüs der Vorlage

Die Qt-Shell hat jetzt eine Token-Schicht (`desktop/design.hpp`) mit den Maßen
aus `gui/styles.py` (Metrics/Design) und den Farben aus
`themes/podsync-dark.json`. Fensteraufbau und Stylesheet lesen nur diese Tokens:
Kopf 48 px, Bibliotheksspalte 248 px mit Rand 12 und Abstand 8, Ortszeile
(16, 4, 16, 4) mit 28 px Mindesthöhe, Kategoriezeilen Radius 3 / Padding
`0 12px` / 32 px hoch / 10 pt, Abschnittsköpfe 9 pt DemiBold, Rahmen überall
`border.subtle`.

Die Menüs folgen in Reihenfolge und Verschachtelung `podsyncHeader.py:36-117`
(Datei mit Neu ▸ und Podcasts ▸, Bearbeiten mit Playlist ▸ und
Podcast-Reiheneinstellungen, Ansicht mit „Auf diesem PC“/„Auf diesem iPod“ und
je sieben Kategorien, Steuerung, iPod mit Verwaltung ▸, Hilfe). Die
Gerätebefehle liegen unter Verwaltung, nicht mehr im Dateimenü. Nicht portierte
Einträge sind sichtbar deaktiviert; jedes Menü setzt seine Zustände beim Öffnen
neu. Die Menüleiste sitzt als eigenes `QMenuBar`-Widget im Kopf (kein nativer
Menüweg) mit der Verbindungsanzeige rechts. `QMainWindow::menuBar()` wird nicht
mehr verwendet — der frühere Versuch, die Fenster-Menüleiste umzuhängen, stürzte
in `show()` ab.

Die Podcast-Seite zeigt die Abo- und Folgenliste (dieselben Modelle wie der
Gerätebereich), und „Alle Feeds aktualisieren“ (F5) arbeitet die Abos
nacheinander ab, ohne die Kette bei einem Fehler abzubrechen. Die Sidebar liegt
in der scrollbaren Gerätespalte `podsyncDevicePane` (Breite Sidebar + 18 = 306,
transparenter 2-px-Rahmen, Akzentrahmen während eines Ziehvorgangs).

Abnahme: Kernsuite 31/31, Qt-Suite 47/47. Der Widget-Wächter vergleicht jetzt
die Widgetzahl vor und nach 4.096 Titeln (281/281) und beweist damit direkt,
dass Zeilen keine Widgets erzeugen.

Offen bleiben Foto löschen, Foto-Import mit zweitem Shard, Cover und
bearbeitbare Tag-Felder, Alben-/Künstleransichten, Playlist-Editor,
Einstellungsseite und der vollständige Sync-Schreiber; alle sind im Fenster
sichtbar deaktiviert.

## Foto löschen

Die Fotoansicht kann jetzt löschen. `remove_photo` (`photo_database`) nimmt den
Bilddatensatz und alle Album-Mitgliedschaften aus dem Modell, das Fenster fragt
mit den Referenztexten nach, löscht die vollauflösende Datei über den im
Datensatz gespeicherten relativen Pfad (fehlende Datei ist kein Fehler) und
schreibt die Photo Database über den geschützten Weg mit Sicherung, Temp-Datei
und Rename. Thumbnail-Shards bleiben unverändert, wie in der Referenz. Ohne
Auswahl ist die Aktion gesperrt (`_update_action_states`).

Abnahme: Kernsuite 31/31, Qt-Suite 47/47, Foto-Parität 19 Prüfungen. Offen
bleiben Foto-Import mit zweitem Shard, Cover und Tag-Felder, Alben-/
Künstleransichten, Playlist-Editor, Einstellungsseite und Sync-Schreiber.


## Fotos importieren

`import_photo_to_device` schreibt die vollauflösende Kopie als JPEG (Qualität 92,
atomar ersetzt) und je Geräteformat einen Thumbnail-Rahmen. Die Formate kommen
aus der Fotodatenbank (Dataset 3); ein Gerät ohne Formate wird abgelehnt statt zu
raten. Rahmen landen im Shard, den die Datenbank für das Format nennt — ein
vorhandenes zweites Shard (`F<id>_2.ithmb`) wächst so weiter, ohne erfundene
Namen; nur ein Format ganz ohne Shard bekommt `F<id>_1.ithmb`. `add_photo` nimmt
den Datensatz auf, trägt ihn in die Master-Alben ein und lehnt doppelte IDs ab;
das Fenster vergibt die nächste freie ID und legt die Datenbank über den
geschützten Weg neu ab. Knopf „Fotos hinzufügen“ neben „Neues Album…“.

Abnahme: Kernsuite 31/31, Qt-Suite 47/47, Foto-Parität 19 Prüfungen; der neue
`photo_image_test`-Fall prüft Pfad, JPEG-Größe, zwei Rahmen, Offset 0, das
Anhängen an ein bestehendes Shard und die Ablehnung formatloser Geräte sowie
unlesbarer Bilder. Offen: Shard-Größen-Vorprüfung (`require_file_size_supported`)
und der vollständige PC-Foto-Sync mit Bild-Hash-Abgleich.


## Auswahl löschen, Neu einlesen, manueller Transfer

Drei Menüeinträge sind jetzt verdrahtet: „Auswahl löschen…“ folgt der offenen
Ansicht (Gerätetitel → bestätigtes Entfernen, PC-Titel → Verlassen des Index,
Dateien bleiben), „Neu einlesen“ liest die geöffnete Bibliothek aus ihrer
Quelldatei neu (Gerätedatenbank bzw. PC-Index mit derselben Sammlungskennung, ohne
Schreibzugriff) und „Medien manuell auswählen und übertragen…“ startet für
ausgewählte Dateien und das gewählte Ziel den bestehenden, bestätigten und
abbrechbaren Übertragungsweg. Alle drei hängen an der Referenz
(`podsyncHeader.py:96-104`, `:296-311`) und sind ohne passenden Zustand gesperrt.

Abnahme: Qt-Suite 47/47, Kernsuite 31/31 mit neuen Zustandsprüfungen. Bewusst
offen: die Playlistverwaltung (SQLite-Regel-Playlists mit eigenem Auswerter) und
die Einstellungsseite (der Port hat noch keine persistierten Einstellungen);
beide bleiben sichtbar deaktiviert.


## Einstellungsdatei und Einstellungsseite

`desktop/settings_store` liest und schreibt `settings.json` am Referenzort
(`PODSYNC_NATIVE_DATA_DIR/settings`, sonst `%APPDATA%\iOpenPod`), folgt der
`settings_dir`-Umleitung, schreibt atomar und behält alle Schlüssel, die der Port
nicht auswertet. Interpretiert werden `ui_language`, `theme_mode` (mit `auto` als
Rückfall und `theme` als Migrationsquelle) und `log_dir`. Die Seite ersetzt den
letzten Platzhalter: Sprache, Erscheinungsbild, Protokollordner, Dateipfad; jede
Änderung wird sofort gespeichert und wirkt direkt. Der Start übernimmt Sprache und
Farbschema aus der Datei, `--language` gewinnt weiterhin; „Protokollordner öffnen“
nutzt `log_dir`.

Abnahme: Kernsuite 31/31, Qt-Suite **48/48** mit neuem
`settings-file-roundtrip` (Standardwerte, Umleitung, unbekannte Felder,
atomares Speichern, unlesbare Datei unangetastet) und Seitenprüfungen im
Fenstertest.


## Lokale Playlists

`desktop/playlist_store` arbeitet auf `<Bibliotheksordner>/playlists.sqlite3` mit
dem Referenzschema (`playlists (id INTEGER PRIMARY KEY, payload TEXT NOT NULL)`,
`application/local_playlists.py:29-52`) und der ID-Regel
`secrets.randbits(61) | (1 << 61)`; der Payload bleibt Text, unbekannte Schlüssel
gehen unverändert durch. „Neu ▸ Playlist…“ legt eine reguläre Playlist an,
„Playlist löschen…“ entfernt eine gespeicherte nach Rückfrage und ist nur frei,
solange der Store mindestens eine enthält. Regel-Editor und Auswertung bleiben
offen (Regeln bearbeiten…, Intelligente Playlist…).

Abnahme: Kernsuite 31/31, Qt-Suite **49/49** mit `playlist-store-tests` und der
zweiseitigen Parität gegen `LocalPlaylistStore` (Port schreibt → Python liest,
Python schreibt → Port liest).


## Musikordner festlegen

„Datei ▸ Musikordner festlegen…“ hängt den gewählten Ordner als
`{directory, recurse, media_types}` an `media_folders` in `settings.json`
(`settings_schema.py:214-215`, `infrastructure/media_folders.py`) — ohne
Doppelaufnahme — und startet danach den bestehenden Ordnerimport in den PC-Index.
Ein altes `media_folder`-Feld (String) wird als ein Eintrag mit den vier
Standard-Medientypen gelesen, ohne die Datei umzuschreiben. „Dateien zur
Mediathek hinzufügen…“ bleibt aus: der Port importiert Ordner, nicht einzelne
Dateien.

Abnahme: Qt-Suite 49/49, Kernsuite 31/31 mit Eintrag-Rundlauf, Legacy-Migration
und Menüzustand.


## Detailspalte der Bibliothek

Die Detailspalte zeigt Cover, Titel, Künstler, Album, Genre, Jahr, Dauer und die
Datei- bzw. Cover-Kennung; leere Werte werden ausgeblendet, die Dauer steht im
Listenformat (`m:ss`/`h:mm:ss`), das Jahr kommt aus dem Gerätezeitstempel. Das
Cover nutzt dieselbe `read_artwork_preview`-Auflösung und denselben
Zwischenspeicher wie die Geräteseite; ohne Artwork bleibt es aus (keine
Ersatzgrafik). Die Felder sind Anzeige — die Referenz bearbeitet Datei-Tags über
ihren Track-Editor, einen ID3-/MP4-Tag-Writer hat der Port nicht.

Abnahme: Qt-Suite 49/49, Kernsuite 31/31 mit Prüfungen auf Modellgleichheit,
Auswahlfolge und ausgeblendete Leerwerte.


## Alben- und Künstleransicht der Bibliothek

Ein dritter Schalter in der Filterzeile (`libraryGroup`: Titel / Alben /
Künstler) blendet links eine Gruppenliste (`libraryGroups` in
`libraryGroupPane`) mit Namen und Titelzahl ein; ein Eintrag filtert die Tabelle
über einen `QSortFilterProxyModel` auf dem virtuellen `TrackModel`. Die
Detailspalte bildet die Zeile über `mapToSource` zurück, ein neuer
Bibliotheksstand baut die Liste neu auf und hebt den Filter auf. Eigene
Alben-/Künstlerkategorien in der Seitenleiste (mit Covern und Drilldown) bleiben
offen.

Abnahme: Qt-Suite 49/49, Kernsuite 31/31 mit Proxy-, Gruppen- und Filterprüfungen.


## Shard-Größen-Vorprüfung beim Foto-Import

Vor dem ersten Schreibzugriff prüft der Import, ob jeder Thumbnail-Rahmen in
seinen Shard passt: Die MHNI speichert Offset und Größe 32-bittig, also bricht
`photo_shard_fits` den Import ab, statt einen nicht adressierbaren Shard zu
erzeugen. Die Referenz prüft ebenfalls vorab (`photos.py:2118-2177`), aber gegen
die Dateisystemgrenze des Geräteprofils; der Port kennt kein Profil und nutzt
deshalb die Grenze seines eigenen Datensatzformats.

Abnahme: Qt-Suite 49/49 mit Grenzwertprüfungen im `photo_image_test`.


## Wiedergabe-Warteschlange

Ein Start nimmt die sichtbare Liste als Warteschlange (Bibliotheksseite über den
Album-/Künstlerfilter zurückgerechnet, sonst die Gerätezeilen) und die gewählte
Zeile als Einstieg. „Voriger/Nächster Titel“ gehen einen Schritt innerhalb der
Warteschlange; am Ende eines Titels startet der nächste, der letzte beendet sie.
Ein neuer Bibliotheksstand verwirft die Warteschlange, solange nichts spielt.

Einschränkung: nur die Sperre ohne Wiedergabe ist automatisiert getestet; das
Durchschreiten mit echter Audiodatei bleibt ein manueller Prüfschritt (der Test
startet kein Audio).

Abnahme: Qt-Suite 49/49, Kernsuite 31/31.


## Nur ungespielte Folgen

„Podcastdarstellung ▸ Nur ungespielte Folgen“ filtert beide Folgentabellen über
einen `QSortFilterProxyModel` ohne `Q_OBJECT` (`PodcastEpisodeFilter`). Kriterium
wie in der Referenz: `listened_override` gewinnt, sonst `play_count > 0` oder
`last_played > 0`. Das Modell beantwortet dafür `ListenedRole`; „Folge
herunterladen…“ rechnet die sichtbare Zeile mit `mapToSource` zurück. Freigabe nur
bei geöffnetem Podcast-Bereich. Nebenbefund: `invalidateRowsFilter()` ist in
Qt 6.11 veraltet und scheiterte an `-Werror` — jetzt
`beginFilterChange()`/`endFilterChange(Direction::Rows)`.

Abnahme: Qt-Suite 49/49, Kernsuite 31/31; der Fenstertest prüft 3 → 2 → 3 Zeilen
beim Umschalten mit einer gespielten Folge.


## Ungespielt-Ansicht und Podcast-Kontextmenü

„Nur ungespielte Folgen“ schaltet die Podcast-Seite jetzt auf die flache
**Ungespielt**-Liste: `PodcastPresentation::unplayed` sammelt alle ungehörten
Folgen aller Abos, neueste zuerst. Die drei Tabellenspalten weichen der Karte aus
`PodcastRowDelegate` (Cover links, Sendungsname in der Akzentfarbe, Folgentitel
fett, Datum, zwei Zeilen Inhaltsangabe, Dauer rechts). `ShowTitleRole`,
`DateTextRole` und `DurationTextRole` liefern die Angaben, die im Baum der
Sendungsname als Elternzeile trägt. Der Tooltip der flachen Zeile zeigt die
vollständige Inhaltsangabe, weil dort keine Beschreibungszeile aufklappt.
„Podcastreihen“ und „Neueste Podcasts“ verlassen die Ansicht und holen die
Spalten zurück.

Die Karte ist bedienbar: „mehr“/„weniger“ klappt die Inhaltsangabe in der Zeile auf
(`PodcastTreeModel::toggleCardExpanded`, `ExpandedRole`; die Zeilenhöhe berechnet
`cardHeight()` aus dem umbrochenen Text), und das Play-Symbol rechts startet die
Folge, wenn eine lokale Datei vorliegt, sonst den Download (`PlayableRole`,
`play_requested`). Der Delegate meldet die Klicks über `editorEvent`; die Aktionen
bleiben im Fenster.

Das Kontextmenü von Abo-Baum, Abo-Tabelle und Folgenliste bietet die Einträge der
Vorlage: **Folge laden**, **Als gespielt/ungehört markieren**,
**Podcastinformationen…**, **Zu Favoriten hinzufügen**, **Gefällt mir nicht**,
**Folge speichern…**, **Kopieren** und **Podcast-URL kopieren** („Im iTunes Store
anzeigen“ gibt es hier nicht und bleibt deshalb weg). Favorit (Abo) und Dislike
(Folge) wandern als `favorite`/`disliked` in `subscriptions.json`, überleben den
Refresh und laufen wie die Hör-Marken durch dieselbe Kette (eine Katalogaufgabe
zur Zeit).

Zum selben Schritt gehört die Ausgrauung: `QWidget:disabled` und vor allem
`QMenu::item:disabled` fehlten im Stylesheet, weshalb nicht-klickbare
Schaltflächen und Kontextmenü-Einträge im normalen Textton blieben. Jetzt graut
das Blatt deaktivierte Steuerelemente (auch Menüleiste und Menüpunkte) ein. Das
Podcast-Menü führt alle Einträge und deaktiviert sie nur, wenn sie nichts tun
können; die Bibliotheksleiste und ihre Kontextmenü-Befehle werden ohne PC-Index
bzw. ohne lokale Auswahl ausgegraut, und das Schließen der Datenbank deaktiviert
die Podcast-Aktionen (vorher blieben sie klickbar).

Abnahme: `podcast-tree-tests` prüft die flache Liste samt Kartenrollen (inkl.
Auf-/Zuklappen und „abspielbar“), `podcast-store-tests` den JSON-Umlauf und die
Merge-Erhaltung, der Fenstertest den Umschaltweg 1 → 2 → 1 Zeilen und die
ausgeblendeten Spalten.


## Zähler bei Podcastreihen

Die Abo-Tabelle hat eine Zählerspalte mit den beiden Modi der Referenz
(`podsyncHeader.py:208-214`): „Ungehört“ zählt nach
`podcast_episode_is_listened` (Markierung, sonst `play_count`/`last_played`),
„Noch nicht auf diesem iPod“ zählt Folgen ohne `ipod_db_track_id`. Die Wahl liegt
als `podsync_podcast_badge` in `settings.json` (Default „unplayed“) und wird beim
Start angewandt; ein Moduswechsel setzt das Modell zurück, damit Kopf und Spalte
sofort stimmen.

Abnahme: Qt-Suite 49/49, Kernsuite 31/31; der Fenstertest prüft „2 unplayed
episodes“ → „3 not on this iPod“ → zurück, samt gespeichertem Wert.
## Podcastdarstellung, Gerätescan, Speicher und Backups (Abschluss Paket 5)

Vier Einträge des Menüs sind jetzt echte Funktionen statt Platzhalter:

- **Podcastdarstellung**: „Podcastreihen“ hebt die Sortierung auf (`sort(-1)`),
  „Neueste Podcasts“ sortiert die Folgenliste nach Datum absteigend
  (`sort(1, DescendingOrder)`) — die Datumsspalte trägt ISO-Text, das Quellmodell
  bleibt unberührt (`podsyncHeader.py:201-202`).
- **iPod auswählen…** (`podsyncHeader.py:96`): `desktop/device_scan.hpp/.cpp`
  sucht Einhängepunkte mit `iPod_Control/iTunes/iTunesDB` (Windows: alle
  Laufwerke, sonst `/media`, `/run/media`, `/Volumes`, `/mnt`); die Auswahl geht
  durch `openDatabase`, ohne Fund erscheint ein Hinweis.
- **Speicherverwaltung…** (`podsyncHeader.py:107`): `desktop/storage_report.*`
  meldet Komponente/Größe/Grenze/Details wie `databaseStorageBrowser.py:112-156`
  — klassische Datei, sechs `.itdb` bei SQLite-Geräten, Artwork- und Foto-Shards,
  freier Platz. Die Byte-Aufteilung der klassischen Datenbank ist seit §29
  portiert (`desktop/storage_breakdown.*`).
- **Geräte-Backups…** (`podsyncHeader.py:105`): `desktop/backup_store.*` kopiert
  `iTunesDB`/`iTunesCDB`/`ArtworkDB`/`Photo Database` nach
  `<Einstellungen>/backups/<Gerät>/<Zeitstempel>/` samt atomarem `snapshot.json`.
  Kein content-addressable Speicher, kein Wiederherstellen, kein Löschen.

Von dieser Liste sind die Schnell-Buttons in Zeilen (§29), „Tags
normalisieren…“ (§24, §27) und der vollständige Sync-Schreiber (§20, §25)
inzwischen gebaut, ebenso der Gruppenbaum mit der aboübergreifenden
„Neueste Podcasts“-Liste (§30).

Ein Punkt dieser Liste war falsch eingeordnet: „Tags normalisieren…“ schreibt in
der Referenz **keine** Datei-Tags (ID3/MP4), sondern nur iPod-Datenbankfelder —
so ist es auch hier portiert. Datei-Tags schreibt allein der **Track-Editor**
(`gui/widgets/trackEditorDialog.py` mit `application/jobs.py:1676-1760`, über
mutagen). Der ist im Port nicht vorhanden und damit auch kein Rest dieses
Pakets, sondern ein eigenes.

Abnahme: Qt-Suite 52/52 (`device-discovery`, `storage-report`, `backup-store`
neu), Kernsuite 31/31; der Fenstertest prüft die Sortierumschaltung, die
Aktivierung aller drei Geräteeinträge und den gespeicherten Zählermodus.

### 17. Seitenhinweise korrigiert: 5. November 2026

Zwei Hinweise aus `retranslate()` beschrieben einen überholten Stand:

- `syncPageNote` wurde **zweimal** gesetzt; der zweite Text („Der Sync-Planer ist
  noch nicht portiert.“) überschrieb die richtige Beschreibung, obwohl
  `refreshSyncPlan` den echten Plan zeigt **und** „Ablage anwenden…“
  (`applyPodcastSlots`) ihn längst umsetzt. Der zweite Aufruf ist entfernt; der
  verbleibende Satz nennt den echten Stand: umsetzen ja, vollständiger
  Bibliotheks-Sync (`sync_session.py`) noch nicht.
- Die Fotos-Seite hatte **kein** Notiz-Widget, nur einen Text in `retranslate()`.
  Sie bekommt eine eigene, deaktivierte Fußzeile `photoPageNote` (wie die
  Sync-Seite) mit dem portierten Import (`Window::addPhotos`) und den offenen
  Punkten (Alben, Album-Pflege, Export).

Abnahme: Qt-Suite 52/52, Kernsuite 31/31; `qt_window_test.cpp` prüft beide Texte,
den Sprachwechsel und dass die Fotos-Seite den Import nennt.

### 18. Bibliotheks-Sync, Scheibe 1: Policy und Vorschau

`desktop/sync_policy.*` und `desktop/sync_review.*` bilden den rechnenden Teil
von `application/sync_policy.py`, `infrastructure/media_folders.py`,
`application/sync_review_model.py`, `gui/syncSummary.py` und
`gui/syncConfirmation.py` ab — ohne Geräteschreiben:

- Moden `manual`/`mirror`/`session` (Podcasts zusätzlich `rules`), Ordner-Normalisierung
  mit Aliassen und Dedupe, Gerätekennung `firewire_guid:` → `serial:` → `volume:`,
  SQLite-Policies je Gerät, Ordner-Inventar (Fehler statt leerer Spiegel, keine
  Links/Junctions, `recurse` flach) und eine Sitzungs-Baseline für `session`.
- Vorschau mit den Matcher-Gewichten der Referenz (Album 40, Titel 30, Künstler 25,
  Track 15, Disc 8, Jahr 4, Länge 12/7/3, gleicher Dateiname 1000): Zugänge,
  Entfernungen nur im Mirror (nur Musikzeilen), Datei-Ersatz bei Größenunterschied,
  Metadaten-Diff; dazu Scope (`manual` leer, `session` nur Neuzugänge), Bindung an
  Gerät/Kennung/DB-Generation sowie Zusammenfassung, destruktive Aktionen, Zeilen
  und Mediengruppen in beiden Sprachen.

Offen und dokumentiert: die Referenz erkennt Titel über einen akustischen
Fingerabdruck (`fpcalc`/Chromaprint) mit `iOpenPod.json`-Mapping; der Port nutzt
deren eigenen Metadaten-Matcher (`existing_track_matcher.py`) plus Dateiname und
Größe. Die Ausführung der Bibliotheks-Vorschau (Stapel über `commit_transfer`,
Wiederaufnahme) und der Regel-Dialog (`syncPolicyDialog.py`) sind Scheibe 2/3.

Abnahme: Qt-Suite 53/53 (`sync-library-policy-and-review` neu), Kernsuite 31/31.





### 19. Bibliotheks-Sync, Scheibe 2: Vorschau in der Oberfläche

`desktop/library_sync.*` liefert die Daten, `Window::librarySyncPreview` und
`Window::showLibrarySyncDialog` zeigen sie:

- `read_pc_track_facts` liest die Tags der gefundenen Dateien über
  `ipod::read_media_tags` (Größe immer aus der Datei); nicht lesbare Dateien
  landen in `unreadable` statt zu verschwinden. Der Tag-Leser ist injizierbar,
  damit Tests ohne echte Tags auskommen.
- `read_device_library_tracks` projiziert die MHIT-Zeilen (Titel 1, Location 2,
  Album 3, Künstler 4, Genre 5, `size`, `length`, `track_number`, `disc_number`,
  `year`, `media_type`) in `DeviceTrackFacts`.
- `device_policy_key` bildet die Gerätekennung aus `inspect_device`
  (FireWire-GUID → Seriennummer → Einhängepunkt), `sync_policy_database_path`
  legt die Policies neben `settings.json`.
- `build_library_sync` führt Inventar (bzw. Sitzungs-Neuzugänge), Tags und
  Gerätezeilen zusammen, wendet `scope_review` an und bindet die Vorschau.

Die Sync-Seite hat dafür eine eigene Zeile: Modus-Auswahl (`librarySyncMode`,
Manuell/Spiegel/Sitzung, gespeichert je Gerät), „Sync-Vorschau…“
(`librarySyncReview`) und eine Statuszeile (`librarySyncHint`) mit Kennung,
Modus und Ordnerzahl. Der Dialog zeigt die Zusammenfassung aus
`syncSummary.py`, die Zeilen, die destruktiven Aktionen und die Zahl der
übersprungenen Dateien; „Jetzt übertragen“ bleibt sichtbar **deaktiviert**, weil
das Anwenden Scheibe 3 ist.

Abnahme: Qt-Suite 53/53, Kernsuite 31/31. `qt_window_test.cpp` öffnet ein Gerät
mit FireWire-GUID, prüft die Zeile (Modus „manuell“, aktiv), dass die manuelle
Vorschau leer bleibt aber die Gerätezeilen meldet, dass „Spiegel“ die Ordner aus
`settings.json` übernimmt, dass eine Datei ohne Tags als Zugang und eine Datei
mit kaputtem ID3-Kopf als „übersprungen“ erscheint, dass die unpaarige
Musikzeile zum Löschen vorgeschlagen wird und dass der Wechsel zurück auf
„manuell“ gespeichert wird.

### 20. Bibliotheks-Sync, Scheibe 3: Ausführung

`Window::applyLibrarySync` setzt eine freigegebene Vorschau um, in der
Reihenfolge der Referenz (`sync/sync_executor.py`: erst entfernen, dann
kopieren, dann **eine** Datenbankschreibung):

- `desktop/library_sync_exec.*` plant die Aktionen aus den markierten Zeilen
  (`plan_library_sync_actions`): Entfernungen der alten Gerätezeilen; ein
  UPDATE_FILE wird zur Entfernung plus frischer Kopie, wie die Referenz eine
  geänderte Datei neu kopiert. UPDATE_METADATA und die Zählaktionen bleiben bis
  zum Tag-Schreiber unberücksichtigt.
- `apply_library_sync_removals` entfernt in einem abgesicherten Commit: erst die
  Datenbank (mit Sicherung), danach die Nutzdateien.
- Die Zugänge laufen über den bestehenden `TransferController` (Prüfen → Probe →
  Staging → Authoring → eine DB-Schreibung mit Sicherung) und sind über die
  Fortschrittsanzeige abbrechbar. `library_sync_transfer_sources` liefert die
  echten Tags der Datei, der Dateiname ist der Titel-Rückfall der Referenz.
- Ein manueller Import erbt nie Entfernungen (`sync_policy.py:178-186`).

Abnahme: Qt-Suite 54/54. Der Fenstertest fährt Entfernen **und** Kopieren über
den echten Transfer-Controller. Dafür muss der Fixture-Stand zwei Vorgaben der
Authoring-Pipeline erfüllen: **jeder** Master (Dataset 2 **und** 3) listet alle
Tracks, und die 64-Bit-DB-Identität bei Offset 36 ist gesetzt. Der bei einem
fehlgeschlagenen Transfer **innerhalb** des Timer-Callbacks gezeigte modale
`QMessageBox::critical` blockiert den `processEvents`-Loop; ein `QTimer`, der im
verschachtelten Dialog-Loop feuert, protokolliert und schließt ihn.

### 21. Playlist-Sync, Scheiben 1 und 2: Erkennung und Planung

Die Playlist-Dateien der Medienordner werden wie in der Referenz erkannt und zu
Add/Edit/Remove-Entscheidungen verdichtet — ohne Geräteschreiben:

- `src/blake2b.cpp` / `include/deintunes/ipod/blake2b.hpp`: BLAKE2b nach RFC 7693
  mit wählbarer Digest-Länge. Die Länge steht im Parameterblock, ein 5-Byte-Digest
  ist also **keine** Kürzung des 64-Byte-Digests; Qts feste `Blake2b_*`-Varianten
  und OpenSSLs `EVP_blake2b512` können ihn deshalb nicht liefern. Geprüft gegen
  `hashlib.blake2b(..., digest_size=5)` inklusive Blockgrenzen 128/129/300 Byte.
- `desktop/sync_playlist_files.*`: Scan der Ordner mit Medientyp „playlists"
  (`.m3u/.m3u8/.pls/.xspf`, `recurse` beachtet, `._*`/`.DS_Store` übersprungen,
  Dedupe über den stabilen Pfadschlüssel, sortiert), Auflösung der Einträge zu
  vorhandenen Dateien, Video-Zulassung als Schalter, Titel nach
  `playlist_parser._derive_name` (`str.title()`-Semantik: Ziffern und Apostrophe
  trennen Wörter, „Imported Playlist" als Rückfall) und die verwaltete Identität
  `0x494F50 << 40 | BLAKE2b-40(stable_path_key)`.
- `desktop/sync_playlist_planner.*`: Geräteprojektion der MHYP-Zeilen
  (`playlist_id`, `master_flag`, `parent_folder_playlist_id`, Smart-MHOD 50/51,
  Dataset 3 = Podcast, 5 = Kategorie), Identitätsindex mit Alias-Map für
  Dubletten, Payload-Bildung, Update-Regel (Titel, Reihenfolge, noch
  hinzuzufügende Tracks) und Entfernung **nur** verwalteter IDs. Master-Zeilen
  werden nie entfernt; eine Auswahlbeschränkung plant nur die gewählten Dateien,
  ohne die Geräteplaylists der übrigen Quelldateien zu löschen.

Bewusst offen: die **Commit-Schicht** der Playlists. Die Referenz führt sie als
Zeilen-Dictionary-Merge auf dem Vorher-Stand der Datenbank aus
(`_apply_playlist_commit_actions`), der Port arbeitet byte-genau auf dem
vorhandenen Dokument. Nötig sind daher: Entfernen von MHYP-Zeilen aus den
Datasets 2/3/5, Ersetzen der Einträge einer bearbeiteten Playlist über
`materialize_flat_playlist`, und das Anlegen einer neuen Zeile mit verwalteter ID
und Titel (`fresh_playlist` + `write_playlist_entry` + `DatabaseListAddition`).
Dazu kommen Einbindung in den Sync-Ablauf, Sicherung, Wiederaufnahme und Abbruch.

Abnahme: Qt-Suite 54/54 (`sync-playlist-file-discovery` neu); die Suite prüft
BLAKE2b-Vektoren, Titel-Ableitung, ID-Präfix, den echten Ordner-Scan (Formate,
übersprungene Einträge, Video-Zulassung, flacher Scan, fremde Medientypen) sowie
Add/Edit/Remove samt Alias, Pending-Track, Auswahl und Master-Schutz.

### 22. Playlist-Commit-Schicht (ergänzt Abschnitt 21)

Die in Abschnitt 21 offen gelassene Commit-Schicht ist jetzt gebaut:
`desktop/sync_playlist_commit.cpp` setzt einen `SyncPlaylistPlan` in einen
Datenbank-Entwurf um, byte-genau auf dem vorhandenen Dokument statt auf
Zeilen-Dictionaries.

- **Entfernen** läuft zuerst (wie `_apply_playlist_commit_actions`): nur
  verwaltete IDs, nie eine Master-Zeile, und die Spiegel-Regel von
  `removal_applies` (Ziel-Dataset, bestehendes Dataset, gespiegelter Fall 2/3).
- **Bearbeiten** liest die vorhandene MHYP-Zeile, materialisiert die neuen
  Einträge über `materialize_flat_playlist` und ersetzt sie nur bei
  `content_changed`.
- **Anlegen** authoring eine neue Zeile mit `author_new_playlist_row`
  (`src/playlist_authoring.cpp`): MHYP mit verwalteter ID, Titel-MHOD, MHIPs aus
  `NewManagedPlaylist`, Datensatz-Positionen fortlaufend, `master_flag`/`mhod_smart`
  explizit 0.
- Das Ergebnis geht als eine `DatabaseListEdit` je geändertem Dataset durch
  `rebuild_database_lists`; die fertigen Bytes stehen in `draft.database`.
- Beim gespiegelten Dataset 3 wird jede reguläre Playlist mitgeschrieben, sofern
  das Gerät einen Podcast-Master trägt (`mirrorIntoDataset3`).

Abnahme: Qt-Suite 54/54; `sync-playlist-file-discovery` prüft zusätzlich das
Entfernen einer verwalteten Zeile bei intaktem Master, das Anlegen mit beiden
Track-IDs, das Bearbeiten bei geänderter Reihenfolge, das Überspringen
unbekannter Tracks und den Dataset-3-Spiegel.

### 23. Laufzeit-DLLs und qt.conf für die Tests

Der Befund „Tests mit der Exe funktionieren nicht, weil die DLLs nicht gefunden
werden" hatte zwei Ursachen, beide in `CMakeLists.txt` behoben:

1. `ctest` vererbte den PATH des Aufrufers. Die Test-Binaries liegen im
   Build-Verzeichnis, die Qt-/MinGW-DLLs im SDK, also starb jeder Test vor
   `main()` mit `0xc0000135` (`STATUS_DLL_NOT_FOUND`). Jetzt bekommt jeder Test
   über `ENVIRONMENT_MODIFICATION` (`PATH=path_list_prepend:...`) das
   Compiler-`bin` und das Qt-`bin` vorangestellt; `ENVIRONMENT` mit
   `QT_QPA_PLATFORM=offscreen` bleibt unangetastet, weil beide Eigenschaften
   zusammenspielen statt sich zu überschreiben.
2. Ein direkter Start (`.\foo-tests.exe`) löst DLLs zuerst im Programmverzeichnis
   auf. Deshalb werden die 15 Laufzeit-DLLs einmal beim Konfigurieren neben die
   Binaries kopiert. Da Qt seinen Plugin-Pfad relativ zur geladenen
   `Qt6Core.dll` auflöst, schreibt der Build zusätzlich eine `qt.conf` mit
   absolutem `Plugins=`-Pfad — sonst bricht der GUI-Test mit „no Qt platform
   plugin could be initialized" ab. Das App-Bundle löst dasselbe mit
   `Plugins=.` neben seinem eigenen `platforms`-Ordner.

Abnahme: `ctest` mit reinem System32-PATH → 54/54 in 14 s; direkter Start von
`sync-playlist-files-tests.exe` (Exit 0) und `qt-window-tests.exe`
(Erfolgsmeldung im Log, nur eine harmlose Font-Warnung).

### 24. iPod-Tag-Normalisierung (Datenbank-Metadaten, nicht Datei-Tags)

Der Menüpunkt „Tags normalisieren…“ meint nicht ID3-/MP4-Datei-Tags, sondern die
**Metadaten im iPod-Datenbank-Index**. Das Dialogfeld heißt in der Referenz
`IpodLibraryTagFixDialog` und arbeitet auf Track-Dictionaries. Portiert ist die
Vorschlags-Schicht in `desktop/tag_normalizer.{hpp,cpp}`.

- **Feld-Abbildung**: `TagField` bildet die zwölf Scan-Felder der Referenz
  (`_IPOD_TAG_SCAN_FIELDS`) auf die MHOD-Typen aus `generated_fields.hpp` ab:
  Titel 1, Album 3, Artist 4, Composer 12, Album Artist 22, Sort Artist 23,
  Sort Title 27, Sort Album 28, Sort Album Artist 29, Sort Composer 30,
  Sort Show 31. `compilation_flag` hat keinen MHOD-Typ; es ist das Header-Byte
  bei Offset 30.
- **Textbereinigung** (`clean_tag_text`): Steuerzeichen entfernen, Weißraum
  zusammenfassen, Ränder trimmen — dieselbe Regel wie `_clean_text`.
- **Regeln** (`suggest_ipod_library_tag_fixes`): Textbereinigung für jedes
  Profil; danach nur bei Nicht-Shuffle-Profilen Kompilations-Erkennung
  (`Various Artists` + Flag), explizite Kompilations-Normalisierung,
  Featured-Artist-Verschiebung aus dem Artist- ins Titel-Feld, Album-Artist-
  Vereinheitlichung, eindeutige Album-Titel bei Kollisionen (`Album (Artist)`)
  und Sort-Konsistenz (`The Beatles` → `Beatles, The`).
- **Profil-Gates**: `supports_album_artist_reliably` (SQLite oder touch)
  überspringt die Artist-zentrierten Regeln; `is_shuffle` überspringt alle
  Strukturregeln und lässt nur die Textbereinigung laufen. Beide Gates
  erzeugen die Warnungen der Referenz.
- **Datenbank-Scan** (`read_tag_scan_tracks`): liest die zwölf Felder je Track in
  Quellreihenfolge. Zwei MHODs desselben Typs gelten als mehrdeutig und bleiben
  leer, statt zu raten — derselbe Vertrag wie in `desktop_library.cpp`.

Abnahme: `ctest` → 55/55, davon `tag-normalization-rules` neu; der Test prüft
Textbereinigung, Feld-Abbildung, Profile (Cover Flow, SQLite, Shuffle),
Kompilations-Erkennung, Featured-Artists, Album-Artist-Vereinheitlichung,
Album-Kollisionen, Sort-Konsistenz, Warnungen und den echten Datenbank-Scan
inklusive Mehrdeutigkeits-Regel.

Noch offen in diesem Bereich: die Anwendung der Vorschläge auf einen
Datenbank-Entwurf (Commit-Schicht) und der Dialog selbst. Datei-Tags
(ID3/MP4) bleiben ein separates, hier nicht begonnenes Thema.

### 25. Playlist-Sync in der Oberfläche

Die Erkennung, Planung und Commit-Schicht aus §21/§22 sind jetzt auch in der
Sync-Seite verdrahtet. Unter der Bibliotheks-Sync-Zeile steht eine eigene
Playlist-Sync-Zeile (`playlistSyncScope`, `playlistSyncReview`,
`playlistSyncHint`).

- **`refreshPlaylistSyncControls`** spiegelt die Bibliotheks-Zeile: der Knopf
  ist nur bei geöffneter Gerätedatenbank nutzbar; der Hinweis nennt die Zahl der
  konfigurierten Playlist-Ordner (Medientyp `playlists`).
- **`showPlaylistSyncReview`** sammelt die Playlist-Ordner aus
  `settings.json`, ruft `discover_sync_playlist_files`, liest die Gerätezeilen
  mit `read_device_playlists` und baut den Plan mit
  `build_sync_playlist_plan`. Die Zuordnung PC-Pfad → Geräte-Track-ID entsteht
  über den Dateinamen: das Gerät speichert
  `:iPod_Control:Music:F00:Name.mp3`, die Playlist nennt die PC-Datei. Ein
  Name, der auf mehrere Geräte-Tracks passt, bleibt unzugeordnet statt zu raten.
- **`showPlaylistSyncDialog`** zeigt Hinzufügen/Bearbeiten/Entfernen mit
  Titel und Trackzahl; „Jetzt anwenden“ bestätigt.
- **`applyPlaylistSync`** plant erneut (das Gerät kann sich seit der Vorschau
  geändert haben), baut mit `build_sync_playlist_commit` den Datenbank-Entwurf
  und schreibt ihn über `commit_removal` mit leerer Nutzdatei-Liste — der Pfad
  für eine reine Playlist-Änderung. Ein Dataset 3 wird gespiegelt, wenn das
  Gerät es trägt. Danach wird die Datenbank neu geladen.

Abnahme: `ctest` → 55/55; der Port baut ohne Warnungen (`-Werror`). Der
Playlist-Sync ist damit von der Erkennung bis zum Geräte-Schreiben geschlossen.

Noch offen bleibt der Inhalt der Playlists selbst (der Commit schreibt Mitglieder,
aber keine neuen Tracks — die kommen aus dem Bibliotheks-Sync). Der
Fortschrittsdialog für große Playlists ist seit §32 gebaut.

### 26. Backup: Wiederherstellen und Löschen

§16 hat das Wiederherstellen und Löschen als bewusst offen geführt; beides ist
jetzt portiert (`backup_store.cpp`).

- **`restore_device_backup`** liest das Manifest, prüft jede Zeile gegen die vier
  Snapshot-Dateien (`k_device_files`) und kopiert sie dann einzeln zurück. Jede
  Datei wird neben ihr Ziel gestaged (`*.restore.tmp`) und atomar umbenannt: ein
  abgebrochener Lauf lässt die ersetzte Gerätedatei unangetastet. Zeilen, die
  nicht in der Liste der Gerätedateien stehen, werden ignoriert — ein Manifest
  kann eine Wiederherstellung nie aus dem Gerätebaum herauslenken.
- **`delete_device_backup`** entfernt das Snapshot-Verzeichnis rekursiv. Der
  Bezeichner ist ein reiner Verzeichnisname; Schrägstriche und `..` werden
  abgewiesen, damit kein Pfad aus `<backups>/<gerät>` ausbrechen kann. Beide
  Funktionen teilen sich denselben Suchpfad (`find_snapshot`): genau eine
  Verzeichnisebene unter einem Geräteordner, mit lesbarem `snapshot.json`.

Abnahme: `ctest` → 55/55; `backup-store-tests` prüft Snapshot, Manifest, Liste,
Wiederherstellung (Datei wird verändert, dann zurückgesetzt), Löschen und die
Ablehnungen (unbekannte ID, Pfad-Ausbruch, doppeltes Löschen).

### 27. Tags normalisieren: Commit-Schicht und Dialog

§24 hat die Vorschlags-Schicht beschrieben und Commit plus Dialog als offen
geführt; beides ist jetzt gebaut.

- **`apply_ipod_tag_fixes`** (`tag_normalizer.cpp`) setzt einen
  `TagFixSuggestion` in einen Datenbank-Entwurf um. Für jede geänderte Zeile
  wird das MHIT-Record über den Quell-Offset gelesen, ein vorhandenes MHOD des
  Feldtyps wird **an Ort und Stelle** ersetzt (die Reihenfolge bleibt), ein
  fehlendes wird angehängt. Ein Feld, das zu leer bereinigt wurde, hinterlässt
  kein MHOD. `compilation_flag` wird als Header-Byte bei Offset 30 gesetzt.
  Alle Ersetzungen gehen als eine `rewrite_database_records`-Transaktion in den
  Entwurf; Quelldatenbank und Datei bleiben unberührt.
- **„Tags normalisieren…"** (`Window::showTagNormalization`) ist aktiviert,
  sobald eine Gerätedatenbank offen ist. Es liest Profil (Familie/Generation aus
  SysInfo, SQLite über `iTunes Library.itlp`, Shuffle über die Familie), scannt
  die Tracks, füllt die Sidebar-Zählung (`setTagFixesAvailable`/`setTagFixCount`)
  und zeigt den Review-Dialog mit jeder Änderung (`#Zeile Feld = Wert`) und den
  Profil-Warnungen. „Jetzt anwenden" schreibt den Entwurf über `commit_removal`
  (Sicherung inklusive) und lädt die Datenbank neu.

Abnahme: `ctest` → 55/55; `tag-normalization-rules` prüft zusätzlich den
Commit-Entwurf: eine unsaubere Zeile wird bereinigt, ein unverändertes Feld
bleibt, und ein leerer Vorschlag schreibt nichts.

### 28. „Nur Auswahl": die Auswahlquelle für den Playlist-Sync

§25 hat den zweiten Eintrag des Scope-Menüs ohne Auswahlquelle gelassen; jetzt
hat er eine.

- **`showPlaylistSelectionDialog`** zeigt die gefundenen Playlist-Dateien als
  Checkliste (Titel und Datei, der volle stabile Pfad als Tooltip), dazu
  „Alle“/„Keine“/„Übernehmen“. Ohne gemerkte Antwort ist alles angehakt; nach
  einer Antwort startet die Liste mit genau dieser Auswahl.
- **`applyPlaylistSyncScope`** überträgt die Auswahl auf den Planer
  (`restrictToSelection` + `selectedPlaylistSourceKeys`). Die Trennung von Flag
  und Menge ist nötig, weil **eine leere Auswahl eine echte Antwort ist**:
  `plan.empty()` und damit „nichts zu tun“ statt „alles“. Der Dialog meldet das
  vorher als „Keine Playlist ausgewählt.“
- Der Scope-Wechsel zurück auf „Alle Playlists“ löscht die gemerkte Auswahl,
  damit kein alter enger Satz weiterwirkt; der Hinweis unter der Zeile nennt die
  Zahl der gewählten Playlists, solange die Auswahl gilt.
- Die Vorschau (`showPlaylistSyncReview`) fragt die Checkliste **vor** dem
  Planen, die Anwendung (`applyPlaylistSync`) plant mit derselben gespeicherten
  Auswahl erneut.

Wie die Referenz (`sync_playlist_planner.py:95-126`) beschränkt sich die
Auswahl auf **Hinzufügen und Bearbeiten**. Die Entfernen-Liste hängt weiter an
`discovery.source_playlist_ids`, also an allen gefundenen Dateien: eine nicht
ausgewählte Playlist, deren Datei noch existiert, wird nicht entfernt.

Abnahme: `ctest` → 55/55; `sync-playlist-files-tests` prüft zusätzlich, dass
eine leere Auswahl nichts plant und nichts entfernt — die Zusicherung, die den
Flag rechtfertigt.

### 29. Speicher-Aufschlüsselung und Feld-Inspektion

§16 hat zwei Einträge offen geführt, die in der Referenz **eine** Funktion sind:
die Chunk-Aufteilung des Speicherberichts und die „Inspect…“-Knöpfe in dessen
Zeilen. Beides ist jetzt portiert (`desktop/storage_breakdown.*`), gelesen aus
`application/database_storage.py`.

- **`build_classic_storage_tree`** läuft die Chunk-Kette der logischen Datenbank
  ab (`mhbd` → `mhsd` → `mhlt`/`mhla` → `mhit` → `mhod`) und summiert je
  Container Kopfbytes, Nutzlast und Anzahl. Die Knoten tragen die Kennungen der
  Referenz (`classic_database`, `chunk_header`, `mhod_group`, `mhod`, `unknown`,
  `error`) und ihre Beschriftungen aus `identifier_readable_map` /
  `mhod_type_map` — englisch in beiden Sprachen, wie im Original.
- **Gruppierung wie im Original**: Geschwister werden über ihre *Beschriftung*
  zusammengefasst, nicht über ihre Identität. Alle Tracks einer Liste landen
  deshalb in einem Knoten „Track Item“ mit Zähler, nicht in tausend Knoten. Das
  ist der Grund, warum der Baum bei einer vollen Bibliothek brauchbar bleibt.
- **Zwei bewusste Abweichungen**: Die Rekursion ist bei Tiefe 64 gedeckelt, damit
  eine kaputte Datei den Stack nicht sprengt, und eine zu kleine oder unlesbare
  Datei liefert einen `error`-Knoten statt einer Ausnahme.
- **`read_storage_field_values`** listet alle Werte eines kürzbaren Feldes
  (Typen 7, 8, 10, 13, 14, 18, 20, 21, 24, 25) mit ihren Nutzbytes. UTF-16LE
  wird ohne Ausrichtungsannahme dekodiert; ein abschließendes NUL fällt weg.
- **Dialog**: Der Speicherbericht hat eine fünfte Spalte „Aktion“. Unter der
  Zeile „iTunesDB“ hängen die Aufschlüsselungszeilen; kürzbare MHOD-Zeilen tragen
  dort „Inspizieren…“, das die Werte zeigt. Seit §31
  kann derselbe Dialog sie auch kürzen.

Abnahme: `ctest` → 56/56, neu `storage-byte-breakdown`; der Test baut eine
Mini-iTunesDB (ein Dataset, eine Trackliste, zwei Tracks mit Titel und Kommentar)
und prüft Beschriftungen, die kürzbaren Typen, die Knotensummen samt
`Unattributed bytes`, die gelesenen Feldwerte und die beiden Fehlerknoten.

### 30. Podcast-Gruppenbaum und „Neueste Podcasts“

§16 hat einen Gruppenbaum für Podcastreihen und eine aboübergreifende
„Neueste Podcasts“-Liste als offen geführt. Beides ist jetzt ein Modell:
`desktop/podcast_tree_model.*`, gelesen aus `gui/widgets/podcastTree.py`
(`set_rows`, `_populate_group`) und `podsyncHeader.py:201-202`.

- **`PodcastPresentation::shows`** ist der Gruppenbaum: eine Zeile je Abo, die
  Folgen entstehen **erst beim Aufklappen** (`canFetchMore`/`fetchMore`, wie
  `_populate_group`). Eine Bibliothek mit tausend Folgen kostet deshalb nichts,
  solange sie zugeklappt ist.
- **`PodcastPresentation::latest`** ist die zweite Liste: alle Folgen aller Abos,
  nach Datum absteigend, mit stabilem Sortieren — die Reihenfolge der Referenz
  (`sort(1, DescendingOrder)`). Beide Ansichten teilen sich ein Modell, weil sie
  dieselben Zeilen nur anders gruppieren.
- **Jede Zeile nennt ihren Katalogplatz** (`PodcastTreeModel::Location`:
  `feed`/`episode`) im internen Zeiger des Modellindex. Der Fenstercode braucht
  deshalb keinen zweiten Datensatz: er liest die Position und setzt die beiden
  Tabellen des Docks. Ein Index beschreibt damit einen **Ort**, keine Referenz.
- **Die Seite zeigt den Baum, das Dock behält die Tabellen.** Alle bestehenden
  Aktionen (laden, senden, entfernen, Ablage anwenden) arbeiten weiter auf den
  Dock-Tabellen; ein Klick im Baum spiegelt dorthin. Die Folgezeile wird dabei
  über den Filter zurückgerechnet, weil das Dock nur das gewählte Abo listet.
- **Erhaltung wie im Original**: ein Refresh baut das Modell neu, merkt sich aber
  vorher die aufgeklappten Abos und klappt sie wieder auf (`PodcastTree.set_rows`
  tut dasselbe). „Podcastreihen“, „Neueste Podcasts“ und „Nur ungespielte Folgen“
  schalten das Modell mit; die Sprache erreicht Kopfzeile und Statusspalte.

Nicht portiert bleibt die **Widget**form der Beschreibungszeile
(`_DescriptionView`, `podcastTree.py:15-58`): die Referenz setzt dort ein eigenes
Textfeld in die Zeile. Der Port zeigt die Inhaltsangabe als **eine gespannte
Zeile** im Baum (§37).

Abnahme: `ctest` → 57/57, neu `podcast-show-tree`; der Fenstertest öffnet ein
Abo und prüft, dass die Seite genau eine Abo-Zeile zeigt und ihre drei Folgen
erst nach dem Aufklappen erscheinen.

### 31. Speicherfelder kürzen

§29 hat die Feld-Inspektion bewusst nur lesend gebaut und das Kürzen der
Referenz als offen ausgewiesen. Jetzt ist es portiert:
`desktop/storage_trim.*`, gelesen aus `database_storage.py:247-299`
(`truncate_track_mhod_values`, `_truncate_text_to_bytes`) über
`jobs.py:2856-2930` (`DatabaseStorageTrimWorker`).

- **`truncate_utf16_to_bytes`** behält die längste Folge ganzer Zeichen, deren
  UTF-16LE-Nutzlast in die Grenze passt. Die Referenz schneidet Bytes und geht
  zurück, bis das Präfix dekodiert; in UTF-16 ist das dasselbe wie „ein hohes
  Surrogat ohne Partner fällt weg". Ein Grenzwert von 0 leert das Feld.
- **`plan_storage_trim`** läuft über den Katalog und sammelt je Track den einen
  Wert des Feldes, dazu die Tracks, bei denen nur noch die `lyrics_flag` steht
  (MHOD 10): die Referenz räumt diese Flagge ohne Text mit auf. Byte-Bilanzen
  kommen aus dem echten Schreiber (`write_mhod_text`), nicht aus einer Annahme
  über den Kopf.
- **`apply_storage_trim`** ersetzt das MHOD an Ort und Stelle, entfernt es bei
  leerem Text, setzt bei Typ 10 die Flagge auf 0 und schreibt alles als **einen**
  `rewrite_database_records`-Entwurf. Die Quelle bleibt unberührt.
- **Dialog**: unter den Werten steht jetzt eine Byte-Grenze (0 = „Feld
  entfernen") mit einer Vorschau „N Wert(e) betroffen: X → Y" und dem Knopf
  „Kürzen…". Nach der Rückfrage schreibt `applyStorageTrim` den Entwurf über
  `commit_removal` (Sicherung inklusive) und lädt die Datenbank neu.

Ein bewusster Unterschied zur Referenz: sie kürzt über die `TrackInfo`-Felder
im Speicher, der Port über den Katalog und nennt das Record selbst. Dadurch
braucht der Plan keinen zweiten Datenbestand, und der Test kann den geschriebenen
Entwurf wieder einlesen.

Abnahme: `ctest` → 58/58, neu `storage-field-trim`; der Test prüft die
Byte-Grenze samt Surrogatpaar, einen Plan über lange, kurze und verwaiste
Lyrics, die Fortsetzung der `lyrics_flag`, dass eine andere Feldart derselben
Regel folgt, dass ein Titel gar nicht kürzbar ist und dass eine Quelle ohne
Änderung nichts schreibt.

### 32. Fortschritt beim Playlist-Scan

§25 hat einen eigenen Fortschrittsdialog für große Playlists als offen geführt.

- **`discover_sync_playlist_files`** kennt jetzt einen Fortschrittssenken-Parameter
  (`SyncPlaylistProgress`): „scan" meldet jede gelesene Datei, „entries" jede
  aufgelöste Referenz — dieselben zwei Schritte, die
  `planning_stages.py:159-205` an sein Panel meldet.
- **Der Gesamtwert ist echt.** Dafür werden die Dateien erst geparst und dann
  aufgelöst, statt beides in einem Durchlauf zu tun: die Zahl der Einträge steht
  fest, bevor der erste Pfad geprüft wird. Ohne diesen Schritt wäre der
  Fortschritt eine Schätzung pro Datei.
- **`Window::scanPlaylists`** legt den `QProgressDialog` darüber, mit
  „Abbrechen" auf einem `std::stop_source` — die Erkennung hält an und markiert
  das Ergebnis als `incomplete`. Die Vorschau sagt das dann in der Statuszeile.
  Die `QProgressDialog::setMinimumDuration(400)` sorgt dafür, dass kleine
  Bibliotheken und Tests gar keinen Dialog sehen.
- **Ein Wächter gegen Doppelstart**: der Dialog pumpt die Ereignisschleife, also
  kann ein zweiter Klick auf „Playlist-Vorschau…" während des Scans eintreffen.
  `playlist_scan_active_` weist ihn ab, statt einen zweiten Scan zu starten.

Abnahme: `ctest` → 58/58; `sync-playlist-files-tests` prüft zusätzlich, dass
jede Datei und jeder Eintrag genau einmal gemeldet wird, dass die Summe der
Einträge vor dem Auflösen feststeht und dass ein abgebrochener Scan als
`incomplete` ohne geparste Playlist zurückkommt.

### 33. Track-Editor: der Datenkern

Der **Track-Editor** ist das nächste Paket: die Referenz schreibt dort
Datenbankfelder **und** Datei-Tags (`gui/widgets/trackEditorDialog.py`, 3018
Zeilen; `application/jobs.py:1656-1760`). Ein Paket dieser Größe beginnt mit
seinem Datenkern, und der steht jetzt: `desktop/track_editor.*`.

- **`track_field_specs`** bildet `build_track_field_specs` nach: erst die 28
  Zeichenkettenfelder (`_STRING_FIELDS`) mit ihrer MHOD-Nummer, Gruppe und
  Langtext-Markierung, dann die Kopfzeilenfelder, die der Track **wirklich**
  trägt. Ein Name, der beides ist (`filetype`), behält seinen
  Zeichenketten-Eintrag — genau wie die `seen`-Sperre der Referenz.
- **Bearbeitbarkeit** folgt `_SAFE_EDITABLE_FIELDS`: alles, was dort nicht
  steht, wird angezeigt und nicht geschrieben. `Location` und `filetype` sind
  damit lesbar, aber gesperrt; Kennungen, Größen und technische Felder ebenso.
  Ein roher Bytebereich (`ByteRange`) ist `literal` und nie editierbar.
- **`humanize`** ersetzt `_humanize_key`: die Tabelle `_LABEL_OVERRIDES` zuerst
  (§37), dann Unterstriche zu Leerzeichen, jedes Wort groß und die Kürzel
  `id`/`db`/`eq`/`bpm` in Versalien.
- **`read_track_fields`** liefert je Feld den Wert: Zeichenketten aus dem MHOD,
  Zahlen und Flaggen aus dem Record-Kopf, gerendert wie im Editor.
- **`apply_track_fields`** schreibt **einen** Entwurf. Ein Zeichenkettenfeld
  ersetzt sein MHOD, leerer Text entfernt es; ein Kopffeld geht durch den Setter,
  dessen Art den Namen akzeptiert (die Setter prüfen gegen das Schema, also
  gewinnt der erste, der nicht wirft). Unbekannte Felder, gesperrte Felder und
  Werte, die das Feld nicht annimmt, kommen als Warnung zurück statt zu werfen.
  Die Quelldatenbank bleibt unberührt.

Abnahme: `ctest` → 59/59, neu `track-editor-fields`; der Test prüft die
Feldreihenfolge und Gruppen, die humanisierten Beschriftungen samt Kürzel, die
gelesenen Werte, einen Entwurf mit zwei Änderungen, die Kopffelder für Jahr,
Flagge und ein vorzeichenbehaftetes Feld, das Entfernen eines geleerten MHOD und
die drei Ablehnungen (unbekannt, gesperrt, unverändert).

**Nicht portiert und bewusst:** der Dialog selbst und der Datei-Tag-Schreiber
(ID3/MP4 über mutagen). Beides ist der nächste Schritt dieses Pakets und hängt an
diesem Kern.

### 34. Track-Editor: der Dialog

Der Dialog aus §33 steht jetzt und hängt vollständig am dortigen Datenkern.

- **„Titel bearbeiten…"** (`editTrackInfo`) sitzt im Gerätemenü neben „Titel vom
  iPod entfernen…" und folgt derselben Freigabe: nur bei offener
  Gerätedatenbank **und** gewählter Zeile. Ein PC-Index bietet ihn nie an.
- **Die Zeile wird über die Track-ID gefunden** (`find_track_row`), nicht durch
  Rückrechnen eines Proxy-Index. Damit ist es gleichgültig, ob der Nutzer den
  Titel über den Baum, die Suche oder eine Playlist geöffnet hat.
- **Der Dialog** zeigt je Feld eine Zeile: gesperrte Felder als grauen Text,
  Flaggen als Schalter, alles andere als Eingabefeld (Langtextfelder breiter).
  Gruppen sind fett überschrieben, ein Filterfeld blendet nach Schlüssel aus.
- **Beim Übernehmen** wandern nur die Felder in den Entwurf, deren Wert sich
  wirklich geändert hat. Warnungen des Kerns (unbekannt, gesperrt, unpassender
  Wert) erscheinen als Hinweis; geschrieben wird über `commit_removal`, danach
  wird die Datenbank neu geladen.

Bewusst offen bleibt der **Datei-Tag-Schreiber** (ID3/MP4). Die Referenz nutzt
dafür mutagen und schreibt beim Speichern zusätzlich die Medien-Datei
(`application/jobs.py:1656-1760`); der Port ändert bisher nur die Datenbank. Das
ist der letzte Teil dieses Pakets.

Abnahme: `ctest` → 59/59; der Fenstertest prüft, dass der Eintrag ohne Gerät und
ohne Auswahl gesperrt ist und mit gewählter Gerätezeile freigegeben wird.

### 35. Datei-Tags: der ID3v2-Schreiber

Der letzte Baustein des Pakets ist der Schreiber, den die Referenz über mutagen
nutzt (`application/jobs.py:1656-1760`). Portiert ist die **ID3v2-Seite** für
MP3/WAV/AIFF: `desktop/file_tags.*`.

- **`FileTagSet`** sind die zehn Werte, die die Referenz in die Datei kopiert:
  Titel, Interpret, Album, Album-Interpret, Genre, Komponist, Kommentar, Jahr,
  Track-Nummer/Anzahl, Disc-Nummer/Anzahl. `file_tags_from_fields` füllt sie aus
  den Werten des Editors — dieselben, die auch die Datenbank bekommt.
- **`write_id3v2_tag`** schreibt **ID3v2.3**: ein vorhandener Kopf wird ersetzt,
  die Frame-Größen sind dort einfache 32-Bit-Werte und das Jahr steht in `TYER`
  statt `TDRC`. Text geht als UTF-16 mit Byte-Order-Mark (Encoding-Byte 1) raus —
  das liest jeder iPod-Ära-Player; die Referenz lässt mutagen UTF-8 schreiben.
- **Fremde Frames bleiben.** Der Schreiber besitzt elf IDs (`TIT2`, `TPE1`,
  `TALB`, `TPE2`, `TCON`, `TCOM`, `TYER`, `TDRC`, `TRCK`, `TPOS`, `COMM`); alles
  andere wird übernommen, mitgezählt (`frames_kept`) und in der Reihenfolge
  belassen. Ein zweiter Lauf ersetzt die eigenen Frames, statt sie zu stapeln.
- **Die Audiodaten werden nie berührt:** hinter dem alten Tag wird byteweise
  kopiert, ein Polster von 1024 Bytes hält den nächsten Schreibvorgang klein.
- **Ein Tag, den der Port nicht lesen kann** (ID3v2.2 mit seinen
  Sechs-Byte-Köpfen, oder ein unsynchronisierter/extended Kopf), bleibt
  **unangetastet**: lieber nichts tun als Frames verlieren, die man nicht kennt.
- **`read_id3v2_text_frames`** liest die geschriebenen Frames zurück; der Test
  prüft damit jeden Wert und nicht nur die Byte-Zahl.

Abnahme: `ctest` → 60/60, neu `file-tag-writer`; der Test prüft den Tag-Satz
eines Titels, die zehn Frames, den ID3-Kopf, die unversehrten Audiodaten, den
erhaltenen Fremd-Frame, den zweiten Lauf ohne Doppel-Frames, die Null-Wirkung
eines leeren Satzes und das unangetastete ID3v2.2-Tag.

**Zur Verdrahtung:** §36 hat sie nachgeholt. Der Grund, sie zunächst nicht zu
machen, war die **Dateigröße**: ein Tag im Datei-Kopf ändert sie, während das
Feld `size` im MHIT den alten Wert behält — die Integritätsprüfung des Ports
(`device-integrity`) hätte genau das als Abweichung gemeldet. Beides gehört
deshalb in einen Schritt, und so ist es jetzt gebaut.

### 36. Datei-Tags verdrahtet: Datei und `size` in einem Schritt

Der Track-Editor schreibt jetzt beides.

- **`TrackEditOptions::media_size`**: der Entwurf schreibt neben den Feldern auch
  das MHIT-Feld `size`. Es ist in `_SAFE_EDITABLE_FIELDS` bewusst nicht
  enthalten — es ist keine Nutzereingabe, sondern die Folge einer Dateiänderung.
  Deshalb kommt es über die Option und nicht über das Änderungs-Map.
- **Reihenfolge: erst die Datei, dann die Datenbank.** Der Dialog schreibt das
  neue Tag atomar (`*.tags.tmp` + `rename`), und **nur wenn das gelungen ist**
  bekommt der Entwurf die neue Größe. Scheitert der Dateischreibvorgang, bleibt
  die Datenbank unangetastet — es entsteht kein halber Zustand, den die
  Integritätsprüfung später als Fehler melden müsste.
- **Die Datenbank bleibt die Quelle der Wahrheit.** Fehlt die Musikdatei, ist sie
  kein MP3 oder lässt sie sich nicht schreiben, erscheint das als Hinweis in der
  Statuszeile und die Felder werden trotzdem geschrieben.
- **MP3 und MP4.** ID3v2.3 für MP3, ilst-Atome für MP4/M4A/M4V/MOV; andere
  Formate bekommen nur die Datenbank (§37).

Abnahme: `ctest` → 60/60; `track-editor-fields` prüft zusätzlich, dass eine
Größenangabe im Entwurf landet, dass sie **allein** schon einen Entwurf
rechtfertigt und dass sie nicht als Feldänderung gezählt wird.

### 37. Die drei letzten Punkte: MP4-Tags, Beschriftungen, Beschreibungszeile

- **MP4-Schreiber** (`file_tags.cpp`, `write_mp4_tags`): Die Referenz schreibt für
  MP4/M4A die ilst-Atome über mutagen (`jobs.py:1749-1800`). Der Port macht das
  selbst: `moov/udta/meta/ilst` werden gesucht, die zehn eigenen Atome
  (`©nam`, `©ART`, `©alb`, `aART`, `©gen`, `©wrt`, `©day`, `trkn`, `disk`,
  `©cmt`) ersetzt, fremde Atome übernommen. Fehlt die Kette `udta`/`meta`/`ilst`,
  wird sie mit einem passenden `hdlr` angelegt; die Größen aller Container werden
  von innen nach außen neu gerechnet. `trkn`/`disk` sind binär (Nummer/Anzahl),
  Text ist UTF-8 im `data`-Atom. Was der Port nicht versteht — kein `moov`, ein
  64-Bit-Atom —, bleibt unangetastet und wird benannt.
- **`_LABEL_OVERRIDES`** (`track_editor.cpp`): die 26 Sonderbeschriftungen der
  Referenz, verbatim, vor der Worthülle. Ein Eintrag ist dort deutsch
  („Zusätzlicher Gerätezähler") und bleibt es.
- **Beschreibungszeile im Podcast-Baum** (`podcast_tree_model.*`): Eine Folge mit
  Inhaltsangabe bietet ein Kind an, das erst beim Aufklappen entsteht
  (`podcastTree.py:149-167`) und die **eine** gespannte Zeile füllt
  (`setFirstColumnSpanned`). Der Text kommt aus `podcast_plain_description`:
  Tags weg, Entitäten zurück, Leerraum zusammengezogen. Die Zeile ist
  **nicht selektierbar** — sie zeigt etwas an, sie ist kein Ziel für Aktionen.
- **Der Editor kennt jetzt beide Wege**: `.mp3` → ID3v2.3, `.m4a`/`.m4v`/`.mp4`/
  `.mov` → ilst. Alles andere bekommt die Datenbank ohne Dateischreiben, und die
  Statuszeile sagt es.

Abnahme: `ctest` → 60/60; `file-tag-writer` prüft zusätzlich den MP4-Rundlauf
(zehn Atome, `trkn`/`disk` als „3/12" und „1/2"), den erhaltenen Fremdatom, den
zweiten Lauf ohne Doppel-Atome, die Ablehnung einer Datei ohne `moov` und die
unversehrten Medienbytes; `podcast-show-tree` prüft die Beschreibungszeile samt
Klartext, Elternteil, Position und Sperre; `track-editor-fields` prüft eine
Beschriftungs-Ausnahme („File Format").

### 38. HASH72-Geräte werden beschreibbar

Der Schreibweg hat HASH72-Geräte (Nano 5G/6G/7G, Classic 6G) mit der Begründung
abgewiesen, dafür brauche es „die Host-USB-Geräte-Identität". **Das war falsch.**
Die Referenz holt das Signaturmaterial aus einer **Datei auf dem Gerät**:

| Quelle | Inhalt |
|---|---|
| `iPod_Control/Device/HashInfo` | „HASHv0", dann UUID (20), Zufallsteil (12), IV (16), optionaler Rest (`device/info.py:1356-1374`) |
| vorhandene Signatur | Rückfall, wenn die Datei fehlt: Zufallsteil und IV stecken in der Signatur und lassen sich mit `extract_hash72_info` zurückrechnen (`device/info.py:1376-1390`) |

- **`DeviceInfo`** trägt jetzt `hash72_uuid`, `hash72_random`, `hash72_iv` und
  `has_hash72_info`. `inspect_device` liest die Datei; fehlt sie und ist die
  Datenbank unverschlüsselt, versucht es den Rückfall — einmalig, nur für
  HASH72-Geräte ohne Material, und ein Fehlschlag bleibt ein „kein Material"
  statt einer Ausnahme.
- **`sign_for_device`** ersetzt drei kopierte HASH58-Blöcke: HASH58 wie bisher,
  HASH72 mit `sign_hash72` + `verify_hash72`. Signiert wird **nach** der
  iTunesCDB-Komprimierung, denn die Signatur deckt die Bytes auf der Platte.
- **`refuse_unsigned`** ersetzt drei kopierte Ablehnungen und nennt jetzt den
  echten Grund: HASHAB ist nicht portiert, HASH72 ohne Material wird abgewiesen.

Abnahme: `ctest` → 60/60; `device-write-tests` prüft jetzt: eine HASH72-Datei
ohne `HashInfo` wird **abgewiesen**, mit `HashInfo` wird sie **signiert und
verifiziert**, dasselbe für eine **komprimierte** `iTunesCDB` (der echte
Nano-Fall), und nach dem Löschen der `HashInfo` wird das Material aus der
eigenen Signatur zurückgewonnen und ein weiterer Commit signiert.

**Offen bleibt HASHAB** (Shuffle): `itunesdb_writer/hashab.py` ist nicht
portiert — es fehlt die Krypto selbst, nicht die Identität.

### 39. „Dateien zur Mediathek hinzufügen…" — und warum HASHAB nicht dazukam

**HASHAB ist keine Portierungsaufgabe, sondern eine Beschaffungsfrage.** Die
Referenz rechnet nicht: sie lädt `itunesdb_writer/wasm/calcHashAB.wasm` über
wasmtime und ruft `compute_hashab(sha1, uuid)` auf. Das Modul stammt aus
`dstaley/hashab` (The Unlicense) und ist ein **White-Box-AES**: vier Phasen,
190-Byte-Schlüsselmaterial, 57-Byte-Signatur an `0xAB`. Im Baum liegt nur das
Binärmodul und **ein** Prüfvektor. Eine Portierung bräuchte entweder die
Upstream-Quellen (Lizenz erlaubt es, Vendor-Entscheidung nötig) oder eine
WASM-Laufzeit als Abhängigkeit. Beides ist eine Entscheidung, keine Fleißarbeit —
deshalb steht es hier und nicht im Code.

**Gebaut ist stattdessen der Datei-Import**, der letzte graue Eintrag im
Dateimenü:

- **`import_media_files`** (`host_index_writer.*`) schreibt ausdrücklich gewählte
  Dateien in den PC-Index. Jede Datei tritt der Sammlung **ihres eigenen Ordners**
  bei — demselben Schlüssel, den ein Ordner-Import dieses Ordners erzeugt. Damit
  gilt: ein späterer Ordner-Import erweitert dieselbe Sammlung, statt eine zweite
  anzulegen, und ein Datei-Import **verkürzt nie** eine bestehende Sammlung
  (die Pfadliste wird zusammengeführt, nicht ersetzt).
- **Mehrere Ordner in einer Auswahl** landen in mehreren Sammlungen; geöffnet
  wird die erste, die Statuszeile nennt die Gesamtzahl. Das ist die ehrliche
  Variante: eine Sammlung ist pro Ordner definiert, und das zu verwischen hätte
  den Index mehrdeutig gemacht.
- **„Dateien zur Mediathek hinzufügen…"** (`addLibraryFiles`) ist freigeschaltet:
  Dateidialog mit Medienfilter, dann derselbe Worker wie der Ordner-Import
  (`importSources`: leere Dateiliste = Ordner scannen, sonst Dateien hinzufügen).
  Während eines Laufs sind beide Einträge gesperrt.

Abnahme: `ctest` → 60/60; `host-import-tests` prüft, dass eine Datei in der
Sammlung ihres Ordners landet (gleicher Schlüssel wie der Ordner-Import), dass
eine zweite Auswahl diese Sammlung **erweitert** statt ersetzt, dass eine Datei
aus einem anderen Ordner ihre eigene Sammlung bekommt, und dass eine Auswahl
ohne Mediendatei abgelehnt wird; der Fenstertest prüft, dass der Eintrag
freigeschaltet ist.


## 40. Lokale Mediathek sichern / übernehmen (`library_backup.*`)

„Lokale Mediathek sichern / übernehmen…" (`podsyncHeader.py:46`) war der letzte
gesperrte Eintrag im Datei-Menü. Die Referenz (`application/library_backup.py`)
packt ihre Metadatendateien in ein ZIP mit `manifest.json`, kopiert die
SQLite-Dateien über die Backup-API und **merkt** eine Wiederherstellung nur vor;
angewandt wird sie beim nächsten Start, bevor irgendein Store seine Datenbank
öffnet. Genau dieses Vormerken ist der Kern: die Stores des laufenden Fensters
halten ihre Verbindungen offen, ein Ersetzen im Betrieb wäre das Rezept für eine
korrupte Datenbank.

Der Port übernimmt das Verhalten, nicht das Format: statt ZIP ein Verzeichnis pro
Sicherung unter `<Einstellungen>/backups/library/<Zeitstempel>/` mit
`manifest.json` — dieselbe Konvention wie die Geräte-Backups (`backup_store.*`),
damit es im Port nur *eine* Sicherungsform gibt.

- **`library_metadata_files`** nennt fünf Dateien: `settings.json` und
  `sync-policies.sqlite3` im Einstellungsordner, `media-index.sqlite3`,
  `playlists.sqlite3` und `playback.sqlite3` im Mediathekordner. Fehlende Dateien
  werden übersprungen — ein Store, den es noch nicht gibt, ist keine Lücke.
- **SQLite-Kopien über `VACUUM INTO`**, nicht als Byte-Kopie: mit einem
  Write-Ahead-Log ist eine Byte-Kopie nicht konsistent, `VACUUM INTO` ist es. Der
  Test liest die Kopie und findet die Zeile darin.
- **Eine halbe Sicherung wird wieder gelöscht**, statt als Kandidat stehen zu
  bleiben. Zwei Sicherungen in derselben Sekunde bekommen `-2`, `-3`, … — sonst
  würde die zweite das Manifest der ersten überschreiben und die Dateien mischen.
- **`schedule_library_restore`** schreibt `.pending-restore.json`. Die Kennung muss
  ein Verzeichnisname sein (keine Trenner, kein `..`), sonst wird sie abgelehnt.
- **`apply_pending_library_restore`** läuft in `main.cpp` *vor* dem Fenster: jede
  Datei wird neben ihr Ziel gestaged und per `rename` ersetzt, veraltete
  `-wal`/`-shm`-Dateien fallen weg, erst danach verschwindet die Markierung. Ein
  Manifest kann nur Namen aus `library_metadata_files` schreiben und nichts
  darüber hinaus. Nach einer Wiederherstellung wird `settings.load()` wiederholt,
  damit eine zurückgeholte `settings.json` auch gilt.
- **Dialog** (`libraryMaintenance`): Liste der Sicherungen, „Sicherung anlegen",
  „Übernehmen" (nur vormerken, mit Hinweis auf den nächsten Start), „Ordner
  öffnen". „Übernehmen" ist gesperrt, solange eine Wiederherstellung aussteht.

Abnahme: `ctest` → 61/61; `library-backup-tests` prüft Sicherung (nur vorhandene
Dateien, lesbare SQLite-Kopie, Manifest), Listung bei zwei Sicherungen in
derselben Sekunde, Ablehnung von Pfad-Kennungen und unbekannten Kennungen, und
dass `apply_pending_library_restore` eine zwischenzeitlich zerstörte Datenbank
zurückholt, die Markierung entfernt und beim zweiten Start nichts mehr tut. Der
Fenstertest prüft, dass der Menüeintrag ohne geöffnetes Gerät freigeschaltet ist.

## 41. Intelligente Playlists authorieren (`smart_rules.*`, `playlist_rules_dialog.*`)

„Intelligente Playlist…" (`podsyncHeader.py:40`) und „Regeln bearbeiten…" (`:52`)
waren die letzten beiden gesperrten Einträge. Die Referenz hat dafür den
größten Dialog der Anwendung (`gui/widgets/playlistEditor.py`, 2148 Zeilen:
`SmartRuleRow`, `SmartRuleGroup`, `SmartPlaylistEditor`), gespeist aus den
Tabellen in `itunesdb_shared/mhod_defs.py:422-750`. Der Port teilt das wie
§33/§34 in eine **Datenseite** und einen **Dialog**.

### Datenseite (`smart_rules.hpp`)

- **`smart_fields()`** ist die Auswahlliste des Editors in der Reihenfolge von
  `_FIELD_OPTION_IDS` (50 Felder, mit den deutschen Labels aus
  `_FIELD_LABEL_OVERRIDES`), und trägt pro Feld Typ
  (`SPL_FIELD_TYPE_MAP`), `authorable` (`SPL_AUTHORABLE_FIELD_IDS`) und
  `choice` (`SPL_CHOICE_FIELD_IDS`). Podcast, TV-Show und Staffel sind
  auswertbar, aber **nicht** authorierbar; Video-/Albumwertung, iCloud-Status und
  die „Favorite/Suggest Less"-Felder ebenso — sie erscheinen ausgegraut, statt
  Playlists zu erzeugen, deren Mitgliedschaft der Port nicht berechnen kann.
- **`smart_actions(field)`** entscheidet in der Reihenfolge der Referenz: erst
  0x85 (Ort), dann Auswahlfelder, dann der Feldtyp. Ein unbekanntes Feld bekommt
  die Integer-Liste (`case _`) — genau das Verhalten von
  `_actions_for_field`.
- **Wertumrechnung** wie `playlistEditor.py:246-302`: Wertung als Sterne
  (Schritte von 20, Obergrenze `+9`), Größe in MB, `from_date` als negative Zahl,
  `from_value / from_units` als zweite Darstellung des relativen Datums,
  Mac-Zeitstempel ↔ Unix.
- **`SmartRule` / `SmartRuleGroup`** halten das JSON-Payload
  (`field_id`, `action_id`, `string_value`, `from_value`…`to_date`) und **jede
  Schlüsselgruppe, die der Port nicht interpretiert** (`unk052`…`unk068`, bei
  Gruppen `group_marker`/`header_bytes`), verbatim — ein Speichern verliert also
  keine Geräte-Evidenz. Abgeleitete Anzeigeschlüssel (`field`, `action`,
  `field_type`, `units_name`, `*_stars`) werden beim Einlesen verworfen und nicht
  wieder geschrieben.
- **Verschachtelung**: eine Gruppe steht als `{"group": {…}, "field_id": 0,
  "action_id": 1, …}` in der Liste. Der Port behält die **Dokumentreihenfolge**
  (Kindliste statt zwei getrennter Vektoren) und legt die Identitätsfelder in den
  Wrapper, wo `rules_from_parsed` sie liest. Tiefe ist auf 32 begrenzt.
- **`smart_playlist_dependencies` / `smart_playlist_cycle`**: die Referenz
  verweigert Regelwerke mit Zirkelbezug (`local_playlists.py:186-205`); der Port
  erkennt ihn, bevor er speichert. Eine fehlende Playlist ist *kein* Zirkel.
- **`smart_playlist_preset`** sind die drei Vorlagen aus
  `local_playlists.py:220-232` (Meistgehörte Titel, Zuletzt geladene Podcasts,
  Längste Titel — die Namen bleiben wie in der Referenz deutsch).
- **`smart_rule_text` / `smart_rules_summary`** sind `format_smart_rule` /
  `format_smart_rules_summary`; sie speisen die Zusammenfassung im Dialog.

### Dialog (`playlist_rules_dialog.hpp`)

- **`SmartRuleRowWidget`** = Feld, Aktion und die Wert-Widgets des Feldtyps
  (Textfeld, Auswahl, Zahl, „bis"-Bereich, Datum, relativer Zeitraum, Ja/Nein
  ohne Wert). Ein Feldwechsel baut die Wertzone neu und **setzt die Wertzellen
  zurück** wie `get_rule_data` (`same_rule_kind`); ein unbekannter `action_id`
  bleibt als Eintrag erhalten, statt still zu verschwinden.
- **`SmartRuleGroupWidget`** ist der rekursive UND/ODER-Block mit „Regel
  hinzufügen", „Gruppe hinzufügen" und (außer der Wurzel) „Gruppe entfernen".
  Eine entfernte Gruppe meldet sich beim Elternteil ab, damit keine Zeiger in
  der Reihenfolge zurückbleiben.
- **`SmartPlaylistDialog`** ergänzt Titel, Grenze (Wert, Einheit, Sortierung),
  „Live aktualisieren", „Nur markierte Titel" und die Zusammenfassung. „OK" ist
  gesperrt, solange kein Titel da ist. `payload()` gibt das vollständige
  Playlist-Payload zurück und **behält** alles, was der Dialog nicht zeigt
  (`playlist_id`, `sort_order`, `local_paths`, `local_order`) — eine bearbeitete
  Playlist behält also ihre Id.
- **Fenster**: `openSmartPlaylistEditor` ist der gemeinsame Rumpf für „Neu ▸
  Intelligente Playlist…", die drei Vorlagen und „Regeln bearbeiten…" (Auswahl
  der gespeicherten intelligenten Playlists). Vor dem Speichern läuft der
  Zirkeltest über alle gespeicherten Playlists; danach schreibt
  `PlaylistStore::save` das Payload.

Bewusste Abweichungen: Die Vorlagen-Namen bleiben in beiden Sprachen deutsch
(so hält es die Referenz), und der Editor zeigt Feld- und Aktionsnamen auf
Deutsch, die Zusammenfassung dagegen auf Englisch (so liefert es
`format_smart_rule`). Das **Auswerten** einer gespeicherten intelligenten
Playlist beim Sync ist nicht Teil dieses Schritts — es braucht den
JSON-zu-`SmartRules`-Weg von `spl_evaluator.spl_update_from_parsed` und die
Zeilenabbildung `local_playlists.library_rows`.

Abnahme: `ctest` → 63/63; `smart-playlist-rules` prüft Vokabular (50 Felder,
Authorierbarkeit, Aktionen je Typ, Auswahlwerte, Grenzen, Datumseinheiten),
Umrechnungen, JSON-Rundreise inklusive unbekannter Schlüssel und
verschachtelter Gruppe, Voreinstellungen, Abhängigkeiten/Zirkel, Vorlagen und
die Textformate; `smart-playlist-editor` prüft den Dialog offscreen: gespeichertes
Payload bleibt erhalten (`playlist_id`, `sort_order`, Grenzen), neue Regeln
landen im Payload, „OK" bleibt ohne Titel gesperrt, Gruppe und zweite Regel
erscheinen, und eine Wertungsspanne wird als Sterne angezeigt und als
20er-Schritte zurückgeschrieben. Der Fenstertest prüft, dass beide Menüeinträge
und die drei Vorlagen freigeschaltet sind.


## 42. Kapitel-Zeitstrahl im Titel-Editor (`chapter_timeline.*`, `track_editor.*`)

Der Titel-Editor kannte `chapter_data` bisher **gar nicht**: der Schlüssel stand
in den importierten Tabellen (`group_of`, `humanize`, `is_safe_editable`), aber
es gab keine Zeile dafür — das MHOD 17 einer Hörbuch-/Podcast-Datei war unsichtbar
und damit auch nicht bearbeitbar. Der Codec war längst da
(`read_chapter_data`/`write_chapter_data` im MHOD-Codec), es fehlte die Datenseite
und das Widget.

**Datenseite (`track_editor.*`)**

- **`TrackFieldKind::chapters`** ist der fünfte Zeilentyp neben text/number/flag/literal.
- **`read_track_chapters`** liest die `chap`-Atome unter dem `sean`-Wurzelknoten:
  Startzeit aus dem Atom, Titel aus dem `name`-Kind (der Titel steht **nicht** am
  `chap`-Atom — genau daran ist der erste Testlauf gescheitert), sortiert nach
  Start. Eine Timeline, die der Codec nicht lesen kann, bleibt unsichtbar statt
  eine Feldliste zu sprengen.
- **Die Zeile erscheint nur, wenn die Spur ein MHOD 17 hat** — wie in der
  Referenz, wo der Schlüssel aus dem geparsten Track-Dict kommt. Sie hat keinen
  eigenen `mhod_type`, weil der Zeitstrahl das ganze Objekt ersetzt.
- **`TrackEditOptions::chapters`** trägt die neue Liste in denselben Draft:
  unverändert ⇒ keine Änderung; leer ⇒ MHOD entfernt; sonst wird das Objekt
  ersetzt. Die **Präambel** eines vorhandenen Zeitstrahls bleibt erhalten (nur
  eine neue Timeline bekommt Nullen), weil dort Gerätebytes stehen, die der Port
  nicht erfinden darf.
- **Ein Textwert für `chapter_data` wird abgelehnt** ("edited as a timeline"),
  damit niemand versehentlich Text über den Zeitstrahl schreibt.
- **`format_chapter_time` / `parse_chapter_time`** sind
  `_format_chapter_time_for_editor` / `_parse_chapter_time_text`: `0:00`,
  `1:23.5`, `1:02:03.500`, `83s`, `62500ms`, rohe Millisekunden, `0x…`; negative
  Werte, `1:60` und Text werden mit Meldung abgelehnt.

**Widget (`chapter_timeline.*`)**

Eine Tabelle (Start, Titel) mit „Kapitel hinzufügen" (startet bei der letzten
Startzeit, damit die Reihenfolge gültig bleibt), „Kapitel entfernen" (alle
markierten Zeilen) und „Nach Zeit sortieren". `chapters()` liefert die Liste und
verlangt **aufsteigend und ohne Dubletten**; das Sortieren prüft die Reihenfolge
bewusst nicht (`collect(error, false)`), sonst könnte es sich selbst nicht
reparieren. Der Dialog sammelt den Zeitstrahl getrennt von den Textwerten und
schickt ihn als `options.chapters` mit; ein ungültiger Eintrag verhindert das
Speichern der ganzen Änderung, wie in der Referenz.

Abnahme: `ctest` → 64/64; `track-editor-fields` prüft Lesen, Zeile, Ablehnung als
Text, Unverändert-bleibt-unverändert, Schreiben mit erhaltener Präambel,
Entfernen der Timeline und den Zeittext in beide Richtungen;
`chapter-timeline-editor` prüft offscreen das Laden, die Zeitdarstellung, die
Dubletten-Ablehnung, das Sortieren und das Entfernen der markierten Zeile.

## 43. Feldgruppen, Lesesperren und Tooltips (`track_field_help.*`)

Der Editor hatte weder die vollständigen Gruppen der Referenz noch ihre
Erklärungen. Beides ist reine Tabelle, aber es ändert, was der Benutzer sieht:

- **`group_of` ist jetzt vollständig** (`_GROUP_OVERRIDES`, 299-406): die
  Identifier-, Store-, Artwork-, Dates-, File-, Metadata- und Video-Felder landen
  dort, wo die Referenz sie zeigt. Vorher fielen sie alle nach „Advanced" — eine
  stille Abweichung, die niemand bemerkt hätte, der die Referenz nicht daneben
  legt. `bpm` steht in der Referenz zweimal (Playback **und** Metadata); Python
  nimmt den letzten Eintrag, der Port deshalb Metadata.
- **`track_field_read_only`** ist `_READ_ONLY_FIELDS` (45 Schlüssel: Location,
  filetype, size, bitrate, artwork_*, store_*, source_*, podcast_flag …) und
  **`track_field_structural`** ist `_is_structural_key` (`unk*`, `hash_*`,
  `sort_mhod_indicators`). **`track_field_editable`** ist die Schnittmenge:
  `_SAFE_EDITABLE_FIELDS` minus Lesesperren minus Struktur — genau
  `_is_field_editable`. Damit ist `size` auch dann nicht editierbar, wenn ein
  späterer Eintrag es versehentlich in die erlaubte Menge aufnähme.
- **`track_field_help` / `track_field_read_only_reason` / `track_field_tooltip`**
  sind `_FIELD_HELP` (50 Texte, englisch wie in der Referenz — der eine deutsche
  Eintrag bleibt deutsch), `_READ_ONLY_REASON_BY_KEY` plus die Regeln aus
  `_read_only_reason_for_key` (strukturell → „unknown or raw structural",
  Identifiers/Store/Artwork → „generated or preserved by the database writer",
  sonst „computed from the media file or another database"). Der Tooltip zeigt
  Hilfe **und** Sperrgrund in einem Text („Help\nRead-only: reason.").

Abnahme: `ctest` → 64/64; `track-editor-fields` prüft die Gruppenzuordnung
(Identifiers/File/Artwork/Dates/Store/Metadata/Chapters/Advanced, inklusive der
`bpm`-Doppelung), Lesesperren und Strukturschlüssel, `_is_field_editable` und die
vier Tooltip-Varianten (Hilfe allein, Hilfe + Grund, Grund allein, eigener Grund
für Location).


## 44. Intelligente Playlists auswerten (`smart_selection.*`)

§41 hat den Editor gebaut, aber eine gespeicherte intelligente Playlist blieb
inhaltlich leer: `local_paths` wurde nie gefüllt, weil die Auswertung fehlte. Die
Referenz wertet an drei Stellen aus
(`application/local_playlists.py:40-48/150-183`, `sync/spl_evaluator.py`); der
Port schließt die Lücke beim **Speichern** — genau dort, wo
`LocalPlaylistStore.save(data, rows)` in der Referenz die Treffer in
`local_paths` schreibt.

Der wichtigste Punkt dabei: **es gibt keinen zweiten Evaluator.** Der Port hatte
die Auswertung längst (`include/deintunes/ipod/smart_evaluation.hpp`:
`evaluate_smart_playlist_detailed` mit `SmartTrack`, `SmartPreferences`,
`SmartRules`); was fehlte, war die Brücke von JSON zu diesen Strukturen und von
den Treffern zurück zu Dateipfaden.

- **`smart_preferences_of` / `smart_rules_of`** sind `prefs_from_parsed` /
  `rules_from_parsed`: Textregeln über `set_smart_rule_text` (UTF-16), Zahlen- und
  Datumsregeln über `set_smart_rule_numeric` — letzteres normalisiert ein
  relatives Datum selbst in die Markerform, die das Gerät erwartet.
- **Eine Gruppe** muss `field = 0`, `action = 1`, `marker = 0x01000000` tragen.
  Der Struct-Default für `field` ist **2**, nicht 0 — daran ist der zweite
  Testlauf gescheitert ("Unknown nested smart rule marker").
- **`track_of`** (in `select_smart_playlist`) füllt nur, was der PC-Index
  wirklich hat: Titel, Album, Künstler, Genre, Dauer, Medienart, Aufnahmedatum,
  Cover-Referenz und „markiert". **Alles andere wird als `mark_unavailable`
  markiert**, damit eine Regel auf ein nicht indiziertes Feld (z. B. Wertung)
  *laut* abgelehnt wird, statt still nichts zu treffen — dieselbe Haltung wie der
  Evaluator selbst. Playlist-Verweise (Feld 0x28) brauchen die
  Mitgliedschaftstabelle und werden ohne sie abgelehnt.
- **Zeilen ohne Dateipfad fallen raus**, bevor die Ids vergeben werden: eine
  lokale Playlist kann nur Dateien enthalten, die es gibt.
- **Das Fenster** wertet nach dem Speichern aus, wenn ein PC-Index geöffnet ist,
  schreibt `local_paths` ins Payload und nennt die Trefferzahl in der
  Statuszeile. Ohne Index bleibt die Playlist unverändert (kein stilles Leeren).
  Ein Fehler wird *gemeldet*, die Regeln bleiben gespeichert — eine Playlist ist
  auch dann gültig, wenn der Port ihre Mitgliedschaft gerade nicht berechnen kann.
- **`applicable == false`** meldet „diese Playlist wird nicht von Regeln
  bestimmt": ohne Regelobjekt oder bei abgeschalteten Regeln (`check_rules`
  false) sind die **gespeicherten Pfade** die Liste, so wie
  `local_playlists.py:155-160` es hält. Der Aufrufer fasst `local_paths` dann
  nicht an; das ist kein Fehler, sondern der dritte Zustand neben „berechnet" und
  „nicht berechenbar".

Nicht Teil dieses Schritts: die **Live-Aktualisierung in der Bibliotheksansicht**
(`live_update` in `localPlaylists.py:269-278`) und die Reihenfolge nach
`sort_order`; der Port ordnet nach der Limit-Sortierung des Evaluators.

Abnahme: `ctest` → 65/65; `smart-playlist-selection` prüft Text-, Zahlen- und
verschachtelte ODER-Regeln gegen einen synthetischen PC-Index, den Ausschluss
von Zeilen ohne Dateipfad, die Ablehnung eines nicht indizierten Feldes
(Wertung) und einer Playlist-Referenz ohne Mitgliedschaft, das Refusieren eines
Payloads ohne Regeln bzw. mit abgeschalteten Regeln und die Umrechnung der
Voreinstellungen (Grenze, Nur-markierte).


## 45. Bekannte Grenze: HASHAB (Shuffle) bleibt schreibgeschützt

Der einzige Punkt, an dem der Port eine Funktion der Referenz **nicht** anbietet,
und das ist eine Entscheidung, keine Lücke im Code:

- **Was fehlt.** Ein Shuffle signiert seine iTunesDB mit HASHAB (White-Box-AES
  über `dstaley/hashab`). Im Baum liegt dafür ausschließlich
  `itunesdb_writer/wasm/calcHashAB.wasm` und **ein** Testvektor — keine Quellen,
  keine Tabellen. Ohne Quellen wäre jede Portierung Raten gegen einen einzigen
  Prüfwert; ein falscher Signaturwert macht die Datenbank unlesbar, und das ist
  ein Datenverlust, kein Schönheitsfehler.
- **Was der Port tut.** `commit_transfer`/`commit_removal` prüfen
  `DeviceInfo::hashing_scheme` und **verweigern** den Schreibvorgang bei
  `3` (HASHAB) mit „This device needs HASHAB signing, which is not ported;
  refusing to write" (`src/device_write.cpp:188-190`). Der Fehler läuft durch die
  normale Fehlerbehandlung des Fensters, es wird also nichts halb geschrieben.
  HASH58 (1) und HASH72 (2) sind schreibbar, HASH72 wird nach dem Signieren
  **verifiziert** (`verify_hash72`), damit ein stiller Fehlschlag auffällt.
- **Was nötig wäre.** Entweder die Upstream-Quellen (Unlicense) unter
  `vendor/hashab/` mit einem dünnen C++-Wrapper, oder eine WASM-Laufzeit
  (z. B. wasm3, MIT) plus Lade- und Aufrufpfad für den vorhandenen Blob. Beides
  ist eine bewusste Entscheidung über eine neue Abhängigkeit — deshalb steht es
  hier statt im Code.
- **Folge für Benutzer.** Shuffles werden erkannt, gelesen und in der Oberfläche
  angezeigt; nur Schreiben wird abgelehnt, mit Begründung. Alle anderen
  Geräteklassen sind nicht betroffen.


## 46. Was ein Praxistest am 2026-11-06 gefunden hat

Drei Befunde, die kein Unit-Test zeigt und die erst auffallen, wenn man die App
gegen ein **feindliches Datenverzeichnis** startet
(`PODSYNC_NATIVE_DATA_DIR` = Ordner mit kaputter `settings.json` und
`.pending-restore.json` mit `"id": "../evil"`):

1. **Die App überlebt beides** — sie startet, liest die kaputten Settings nicht,
   fasst die Dateien nicht an. Das war die gute Nachricht.
2. **`stderr` ist für den Benutzer unsichtbar.** `qt_add_executable(... WIN32 ...)`
   baut ein GUI-Subsystem-Binary; `std::fprintf(stderr, …)` landet nirgends, auch
   nicht in einer umgeleiteten PowerShell. Die §40-Meldung „Wiederherstellung
   fehlgeschlagen" war damit **stumm** — der Port hat den Fehler korrekt erkannt
   und ihn nur niemandem erzählt. Jetzt zeigt `main.cpp` ihn in der Statuszeile
   **und** als Meldungsfenster (de/en nach `--language`), direkt nach `show()`.
3. **Ein unbrauchbarer Marker blockierte das Feature dauerhaft.** Der Marker ist
   das Einzige, was „Übernehmen" im Sicherungsdialog sperrt
   (`has_pending_library_restore`). Ein Marker mit ungültigem Namen oder mit
   einem längst gelöschten Snapshot wurde zwar abgelehnt, blieb aber liegen —
   also blieb der Knopf für immer grau. Jetzt gilt: **was nie erfüllbar ist, wird
   verworfen und gemeldet** (`"… names an invalid backup; it was dropped."` bzw.
   `"… is unreadable (the backup is gone); it was dropped."`); ein Fehler
   *während* der Wiederherstellung behält den Marker für den nächsten Versuch.
   Zusätzlich prüft `apply_pending_library_restore` die Kennung jetzt **selbst**
   (`valid_snapshot_id`, dieselbe Regel wie `schedule_library_restore`), statt
   sich darauf zu verlassen, dass am aufgelösten Pfad kein Manifest liegt.

Abnahme: `ctest` → 65/65; `library-metadata-backup` prüft zusätzlich beide
unmöglichen Marker (ungültige Kennung, fehlender Snapshot): Ablehnung mit Grund
**und** Entfernen des Markers. Der GUI-Smoke gegen das feindliche Verzeichnis
startet weiterhin und lässt die Bibliothek unangetastet.


## 47. UI-Durchgang: tote Einträge statt fehlender Funktionen

Der Eindruck „vieles halbfertig, Dinge nicht klickbar" hatte eine **messbare**
Ursache, und sie war unangenehmer als erwartet: mehrere Funktionen waren
vollständig implementiert, aber **nicht erreichbar**. Die Prüfung war mechanisch
(für jeden Eintrag: gibt es einen Freischalt-Pfad? einen Handler?), nicht
optisch — ich sehe die Oberfläche nicht.

Ergebnis der Bestandsaufnahme in `window.cpp`: von 37 beim Bau deaktivierten
Einträgen hatten 33 einen echten Freischalt-Pfad über `updateDeviceActions` /
`updatePlaylistActions` / `updatePlaybackActions`. **Vier hatten keinen**, und
zwei weitere Stellen waren sachlich falsch beschriftet.

- **`Auswahl markieren` / `Markierung aufheben`** (podsyncHeader.py:57-58, :169-178)
  waren tot, obwohl `set_index_checked` (die `unchecked`-Spalte des PC-Index)
  längst portiert und getestet war. Jetzt: Handler `Window::setLocalChecked`,
  freigeschaltet über denselben Zustand wie „Zu Playlist hinzufügen" (lokaler
  Index **und** Auswahl), inklusive Neu-Laden der Sammlung, damit Ansicht und
  Index übereinstimmen. Das ganze Menü „Lokale Titel für intelligente Playlists"
  folgt mit (`podsyncHeader.py:244`).
- **`Ausgewählte Playlist übertragen…`** (podsyncHeader.py:102, :243) hatte keinen
  Handler. Der Port hat für Playlists genau einen Geräteweg — die
  Playlist-Sync-Vorschau; der Eintrag öffnet jetzt dieselbe Vorschau und folgt
  demselben Freischalt-Zustand wie der Knopf in der Seitenleiste.
- **`Schnell-Buttons in Zeilen`** (podsyncHeader.py:75-82) war ein Häkchen ohne
  Wirkung: die Referenz zeigt damit Knöpfe *in jeder Zeile*, was der Port nicht
  hat (er hat ein Kontextmenü). Ein Schalter, der nichts schaltet, ist schlimmer
  als ein fehlender Eintrag — der Eintrag ist **entfernt** und der Grund steht im
  Code. Der Fenstertest prüft, dass er nicht zurückkommt.
- **Die Tag-Fix-Zeile der Seitenleiste war hart auf `false` verdrahtet**
  (`setTagFixesAvailable(false)`), obwohl Scanner, Vorschlag, Dialog und
  Schreibpfad portiert sind — die Funktion war also fertig und unsichtbar. Jetzt
  rechnet `updateSidebarInfo()` beim Laden die Zahlen
  (`suggest_ipod_library_tag_fixes`), die Zeile zeigt sie, und **ein Klick öffnet
  den Normalisierer**. Weil ein `QLabel` kein Signal hat und der Port keinen
  moc-Lauf hat, geht das über einen Event-Filter der Seitenleiste
  (`tag_fixes_activated`), inklusive Hand-Cursor und der Regel „nur wenn
  verfügbar".
- **`Neues Album…`** auf der Foto-Seite war der letzte tote Knopf: der Handler
  (`create_photo_album` + `changePhotoModel`) war da, freigeschaltet wurde er nie.
  Er hängt jetzt an derselben Bedingung wie „Fotos hinzufügen" (gültige, schreibbare
  Fotodatenbank).
- **Zwei Beschriftungen sagten die Unwahrheit** und sind korrigiert: der Fußtext
  der Foto-Seite behauptete „Alben anlegen, Album-Pflege und Export sind noch
  nicht portiert" (alles drei ist implementiert), und zwei Kommentare im Code
  sagten „Regel-Editor nicht portiert" bzw. „Datei-Tags nicht portiert" (§37/§41
  haben beides gebracht).

Abnahme: `ctest` → 65/65. `sidebar-structure-and-state` prüft jetzt zusätzlich
den Klick: eine nicht verfügbare Zeile reagiert nicht, eine verfügbare löst genau
einen Aufruf aus, und der Cursor ist ein Zeiger. `qt-viewer-state-and-models`
prüft die drei Menüzusagen: markieren/wieder aufheben vorhanden und **gesperrt**
ohne lokale Auswahl, `podcastQuickActions` **weg**, Playlist-Übertragung
synchron zum Sync-Knopf.

**Grenze dieses Durchgangs:** geprüft sind Erreichbarkeit, Zustandslogik und
Beschriftung — statisch und über die Tests. Layout, Abstände, abgeschnittene
Texte und die Optik mit echtem Fenster kann ich nicht sehen; dafür brauche ich
deine Rückmeldung (oder einen Screenshot).


## 48. Sehen statt raten: `ui-shots` und der Blick in die Oberfläche

Bis hierher war „ich sehe die Oberfläche nicht" eine Ausrede, keine Grenze: Qt
rendert auch ohne Bildschirm. `tests/ui_shots.cpp` ist deshalb ein
Entwicklerwerkzeug (kein Test) und macht zwei Dinge:

1. **PNGs**: `QWidget::grab()` je Seite (`ui-shots/01-window-initial.png` …).
   Brauchbar für Größen und Anordnung — der Text erscheint im *offscreen*-Plugin
   allerdings als Kästchen, weil dort keine echte Font-Datenbank hängt. Das ist
   ein Artefakt des Werkzeugs, kein Fehler der App.
2. **Der Dump** (`ui-shots/ui-dump.txt`): der komplette Widget-Baum mit Klasse,
   Objektname, Position/Größe, `HIDDEN`/`DISABLED` und **Text**, je Seite, plus
   die Liste **jeder** QAction mit Haken `[x]`/`[ ]`. Das ist der Teil, der
   wirklich Fehler findet.

Was der erste Durchgang damit gefunden hat:

- **Regression aus §47, sofort gefunden**: „Auswahl markieren" und „Markierung
  aufheben" waren beim Start **aktiv**, weil ich das `setEnabled(false)` beim Bau
  entfernt und durch den Connect ersetzt hatte — solange `updatePlaylistActions()`
  nicht läuft, war der Qt-Default (aktiv) sichtbar. Beides ist wieder gesperrt.
- **Die linke Leiste war der eigentliche „Durcheinander"-Ort.** Unter „AUF DIESEM
  PC" standen die **fünf Sidebar-Kategorien** („Gerät, Musik, Videos, Podcasts,
  Fotos") und riefen `showCategory()` — einen *anderen* Indexraum als das Menü
  (`openLibraryCategory`). „Gerät" ist eine Geräte-Kategorie und hatte unter „PC"
  nichts zu suchen; Hörbücher/Serien/Filme/Playlists fehlten ganz, obwohl das
  Menü sie anbietet. Und der Abschnitt „AUF DIESEM IPOD" war **leer** — eine
  Überschrift ohne Inhalt.
  Jetzt tragen beide Abschnitte dieselben **sieben Medienkategorien** wie das
  Menü (`libraryLocal0..6` → `openLibraryCategory`, `libraryDevice0..6` →
  `openDeviceCategory`), mit den Labels aus derselben Tabelle („Hörbücher",
  „Serien", „Filme"), und sie folgen der geöffneten Quelle: lokale Zeilen nur mit
  PC-Index, Gerätezeilen nur mit Gerät. `openDeviceCategory` benennt die Kategorie
  jetzt auch in der Standortleiste — vorher blieb dort „Gerät" stehen.
- Der Fenstertest prüft das: 7+7 Zeilen, alte `libraryCategory*`-Zeilen **weg**,
  lokale Zeilen gesperrt ohne PC-Index, Klick auf „Musik" öffnet die Geräte-Seite
  und schreibt „Music" in die Standortleiste.

Abnahme: `ctest` → 65/65. `ui-shots` läuft nach jedem UI-Schnitt und liefert
PNGs plus Dump; der Dump ist die schnellste Art, „ist der Eintrag überhaupt
erreichbar?" zu beantworten.

**Was auch das nicht kann:** die Optik mit echter Schrift (Abstände, Fettungen,
Farbkontraste) und das Verhalten mit einem echten Gerät. Dafür bleibt dein Blick
nötig — aber ab jetzt kann ich jeden Verdacht vorher selbst nachsehen.

## 49. Der Dump konnte nicht rechnen — und fand dann zwei echte Abschneider

Der `ui-shots`-Dump aus §48 hatte einen Messfehler: er verglich jede Textbreite mit
`horizontalAdvance(text) + 8`. Damit galt **jedes** Label als „CLIPPED", das genau so
breit ist wie sein Text — die Kopfmarke und alle vier Formularlabels der
Einstellungsseite zum Beispiel. Die Zahlen des Laufs: 23 `CLIPPED`, 24 `HEIGHT` (der
Zuschlag von 4 px) und 102 `ZERO SIZE` (verborgene Qt-Interna wie
Scrollarea-Viewports) — **ein** echter Befund darunter. Ein Werkzeug, das fast immer
Alarm schlägt, ist keines.

Der Dump vergleicht jetzt gegen das, was das Widget **selbst** anfordert:

- `sizeHint()` (enthält bereits das Padding des Stylesheets) gegen die tatsächliche
  Box → `CUT-HORIZONTAL` / `SQUASHED`.
- `heightForWidth()` für umbrochene Labels → `CUT-VERTICAL`; deren `sizeHint()`
  beschreibt den *ungebrochenen* Text und hätte jeden Absatz als zu hoch gemeldet.
- Nur sichtbare Widgets, nur `QLabel`/`QPushButton`: der Hint einer Combo oder eines
  Eingabefelds sagt nichts über seinen Inhalt.
- Jeder Knoten trägt sein `hint WxH`, und am Ende steht eine Liste **Befunde (n)**
  mit dem vollen Pfad (zusätzlich auf stdout). Das ist der Teil, den man liest.

Übrig blieben zwei echte Fehler:

1. **`podcastPageRefresh` war auf 220 px gedeckelt**, der Knopf braucht mit dem
   Padding des Sheets 254 px — „Feeds aktualisieren" verlor sein Ende. Die Deckelung
   war ein Notbehelf dagegen, dass ein `QPushButton` in einem `QVBoxLayout` sich über
   die ganze Seite zieht. Jetzt eine Werkzeugleisten-Zeile (Knopf + Stretch):
   natürliche Breite, linksbündig wie in der Referenz, ohne Deckel.
2. **Die Tag-Fix-Zeile schnitt ihre Zahl ab.** Der Port hängte den Zähler an den Text
   („Tags vereinheitlichen (12)"), 300 px in einer 264 px breiten Zeile. Die Referenz
   zeigt ihn als **Badge** (`SidebarNavButton.setBadgeCount`), der Port jetzt auch:
   `sidebarTagFixes` (Wortlaut) und `sidebarTagFixesBadge` (Zahl) in einer Zeile.
   Die Zahl wird **nie** elidiert — sie ist die einzige sichtbare Kopie —, der
   Wortlaut elidiert gegen den Rest und behält seinen vollen Text im Tooltip (wie die
   Gerätezeile, sidebar.py:539-553). Beide Teile sind Klickziel, weil ein Klick auf
   dem Label unter dem Cursor landet; der Badge folgt dem Verfügbarkeitszustand.

**Der eigentliche Gewinn ist die Prüfung.** Dieselbe Rechnung läuft jetzt im
Fenstertest (`qt_window_test.cpp`, vor `window.close()`): bei 1200×800 geht der Baum
durch, und jedes sichtbare Label oder jeder Knopf, das/der kleiner als sein Hint ist
(bei Umbruch: kleiner als `heightForWidth`), lässt den Test mit **Namen** scheitern.
Genau dieser Lauf hat Fehler 2 gefunden, nachdem Fehler 1 behoben war — „still
abgeschnittener Text" ist damit keine unsichtbare Fehlerklasse mehr.

Der Test schaltet dafür durch **alle sechs Seiten** (Gerät, Bibliothek, Sync, Fotos,
Einstellungen, Podcasts) und misst jede einzelne; der `ui-shots`-Dump zeigt weiterhin
nur die jeweils sichtbare Seite.

Abnahme: `ctest` → 65/65. `ui-shots` meldet in de und en **0 Befunde**.
`sidebar-structure-and-state` prüft den Badge (Text, Sichtbarkeit, `(999+)`-Deckel,
Verschwinden bei 0, Tooltip auf beiden Teilen, kein Teil breiter als seine Box) und
den Klick auf den Badge; `qt-viewer-state-and-models` prüft den ganzen Fensterbaum.

Nebenbei: Die Meldung des Foto-Tests behauptete noch „album creation is not ported",
obwohl §47 das Gegenteil belegt; sie nennt jetzt den echten Grund (keine schreibbare
Fotodatenbank). `ui-shots` schreibt nach `ui-shots/` im Arbeitsverzeichnis; das ist
jetzt wie die übrigen erzeugten Artefakte ignoriert.

**Grenze:** gemessen wird Text, nicht Überlappungen, Abstände oder Kontraste, und
Dialoge werden nicht geöffnet. Einen Screenshot ersetzt das nicht; für die Optik mit
echter Schrift bleibt dein Blick nötig.



## 50. Näher an der Vorlage: Musikseite ohne Detailspalte, Podcasts ohne Gerät

Zwei Rückmeldungen aus dem Test, beide berechtigt.

### Die Detailspalte war eine Erfindung des Ports

Unter „Auf diesem PC → Musik" stand neben der Titelliste eine dritte Spalte mit
Titel, Interpret, Album, Genre, Jahr, Dauer und Datei des ausgewählten Titels. Die
Referenz hat das nicht: `localMusicBrowser.py` zeigt eine Werkzeugleiste (Ansicht +
Suche), die Album-/Künstlerkarten, die Titelliste und **darunter eine Statuszeile**
(`:164`, `:341`, `:361`). Die Spalte wiederholte nur, was in der Tabelle schon steht —
sie ist entfernt, samt `updateLibraryDetail`, ihrem Cover und den beiden Helfern, die
nur sie benutzt hat (`year_text`, `duration_text`).

An ihrer Stelle steht die Statuszeile der Vorlage: „12 Titel", mit gewähltem Album oder
Künstler „PC Album · 12 Titel" und dem Tooltip „Dateien auf den iPod rechts ziehen".
Sie zählt die sichtbare Liste und folgt damit dem Filter.

### Podcasts brauchten ein Gerät — die Vorlage nicht

„Podcast abonnieren" war grau, solange kein iPod offen war: `PodcastCatalog::open()`
kannte nur `<Gerät>/iPod_Control/iOpenPodPodcasts/subscriptions.json`, und der Port
öffnete den Katalog ausschließlich für ein Gerät. Die Referenz trennt das seit jeher
(`podcasts/local_store.py`, `gui/widgets/localPodcastBrowser.py`): Abos des PCs liegen
unter `<data>/library/podcasts/subscriptions.json` und brauchen kein Gerät.

Der Port hat jetzt beide Wege:

- `local_podcast_directory()` / `local_podcast_subscriptions_path()` /
  `load_local_subscriptions()` / `save_local_subscriptions()` bilden `local_store.py`
  nach: `<library>/podcasts`, vollständige Episodenliste (nicht nur die mit lokalem
  Zustand), `ipod_db_track_id` genullt, ein flüchtiger Status (`on_ipod`,
  `downloading`) gegen die Platte aufgelöst (`:232-238`), Feed-Beschreibung auf
  Feed-Ebene (`:226-227`) und die Schlüssel `download_directory`, `download_roots`,
  `imported_devices` neben der Liste (`:240`) **unverändert** übernommen. Ein kaputter
  Host-Dokumentstand wird abgelehnt statt überschrieben.
- `PodcastCatalog::open_local(<library>)` öffnet denselben Katalog gegen diesen Pfad;
  `store()` schreibt je nach Herkunft das Geräte- oder das Host-Dokument.
- `Window::syncPodcasts()` folgt der offenen Quelle: Gerät → Gerätedatei (Dock sichtbar),
  sonst → PC-Katalog (Dock bleibt als Gerätefläche versteckt). Damit ist
  „Abo hinzufügen…" im Menü **und** als Knopf auf der Podcast-Seite sofort nutzbar;
  dessen Text nennt die Quelle („Abos dieses PCs…" / „Abos des geöffneten Geräts…").
- „Auf diesem PC → Podcasts" ist die einzige Zeile dieses Abschnitts, die **ohne**
  Mediathekindex navigiert (`localCategoryReady`): sie öffnet die Podcast-Seite. Die
  View-Menü-Einträge und die Zeilen der Bibliotheksleiste folgen derselben Regel; alle
  anderen Kategorien brauchen weiterhin einen offenen Index, weil sie dessen Scans
  auswählen.
- Neue Downloads landen wie in der Vorlage unter `<library>/podcasts/downloads`
  (`local_store.py:39`) statt unter `<data>/podcasts`.

Abnahme: `ctest` → 65/65. `podcast-store-tests` prüft den Host-Speicher (Pfad,
vollständige Episoden, genullte Geräte-IDs, Statusauflösung, erhaltene Fremdschlüssel,
Ablehnung eines kaputten Dokuments); die Python-Parität
(`podcast_store_parity.py`) bleibt für den Gerätespeicher grün.
`qt-viewer-state-and-models` prüft, dass Abonnieren **ohne** Gerät möglich ist
(Menü, Dock-Knopf, Seitenknopf), dass die Seite den PC-Katalog nennt, der Geräte-Dock
verborgen bleibt und die Musikseite die Statuszeile statt der Detailspalte zeigt.

**Grenze:** Das Abo selbst lädt den Feed über das Netz; der Test prüft die Freigabe
und den Speicher, nicht einen echten Feed-Download. Die Such-/Importwege der Vorlage
(`podcastSearchDialog.py`, `subscriptionImport.py`) sind weiterhin nicht portiert —
der Port fragt die Feed-Adresse ab.


## 51. Die rechte Seitenleiste gehört dem iPod

Rückmeldung: Unter „Musik" in der rechten Seitenleiste erschien die Musik **des PCs**.
Die Ursache war strukturell, nicht kosmetisch:

- `Window::showCategory()` schickte „Musik" und „Videos" durch `applyCategoryFilter()`,
  und das filterte `snapshot_` — also **die gerade offene** Sammlung. War ein
  PC-Mediathekindex offen, war das die PC-Sammlung.
- `Window::openDeviceCategory()` stieg bei `snapshot_->host_index` sofort aus. Mit
  offenem PC-Index funktionierten deshalb auch die Zeilen „Auf diesem iPod" nicht.

Die Referenz trennt beides sauber: die Kategorien der Seitenleiste sind die des
Gerätebrowsers (`sidebar.py:1062`), und die DeinTunes-Shell hängt die
Geräte-Kurzwege mit `podsyncShell.add_device_shortcuts()` an die Seitenleiste;
deren Klick ruft `library_navigation.open_device_category()` →
`_library_source = "ipod"`. Die PC-Kategorien liegen dagegen im linken Bereich
(„AUF DIESEM PC", `podsyncShell.PodSyncLibraryPane`).

Der Port folgt jetzt dem:

- `showCategory("Musik"/"Videos")` ruft `openDeviceCategory(<Medienzeile>)`; die
  Seitenleiste öffnet damit **immer** die iPod-Sammlung mit diesem Filter.
- Neu: `deviceRootOf(snapshot)` — dieselbe Pfadprüfung wie `deviceRoot()`, aber für
  einen bestimmten Datenstand. Beide nutzen `deviceRootOf()`; `openDeviceCategory()`
  und die Zeilen-Freigabe fragen nach `device_snapshot_`, damit ein offener PC-Index
  das Gerät nicht mehr verdeckt. `deviceRoot()` bleibt „Wurzel der aktiven Ansicht"
  für die Geräteaktionen.
- „Musik"/„Videos" sind **gesperrt**, solange kein iPod geladen ist
  (`library_navigation.py:17-20` sperrt die Geräte-Kurzwege ohne Gerät), also auch
  nicht mehr als toter Klick auf eine PC-Seite.
- `applyCategoryFilter()` ist entfallen — es hatte keinen Aufrufer mehr.

Abnahme: `ctest` → 65/65. `qt-viewer-state-and-models` prüft neu: ohne Gerät sind
„Musik"/„Videos" gesperrt und ein Klick öffnet keine PC-Seite; mit **gleichzeitig**
offenem PC-Index und Gerät zeigt die Seitenleiste nach „Musik" die iPod-Titel
(erkannt daran, dass sie keinen lokalen Dateipfad tragen, während der PC-Titel einen
hat). `ui-shots` → 0 Befunde, im Dump sind `sidebarCategory1/2` ohne Gerät `DISABLED`.

**Offen (bewusst nicht in diesem Schritt):** Die Zeile „Fotos" der Seitenleiste ist
weiterhin immer sichtbar; die Referenz blendet sie grundsätzlich aus
(`library_navigation.py:11 setPhotoVisible(False)`). *(Die Doppelung der
Geräte-Kategorien in linker Leiste und Seitenleiste ist mit §53 entfallen.)*

## 52. Kein Podcast-Dock mehr über der Geräteansicht

Rückmeldung: Beim Verbinden eines iPods erschien ein „Spaltenwust" mit einer
Podcast-Abonnieren-Fläche **unter** den eigentlichen Spalten, Titelzählern und
weiterem.

Die Ursache: `Window::syncPodcasts()` rief beim Öffnen eines Geräts
`podcast_dock_->show()`. Der Dock ist ein `QDockWidget` im unteren Bereich — eine
zweite Knopfreihe (Abo hinzufügen, Aktualisieren, Herunterladen, Auf den iPod,
Entfernen, Einstellungen, Ablage anwenden) plus zwei Tabellen mit eigenen Spalten,
direkt unter der Titelliste.

Die Referenz hat so einen Dock **nicht**: Podcasts sind dort eine Seite im
Musikbrowser (`musicBrowser.stack` Index 2) — und deren Werkzeugleiste ist bewusst
minimal: `localPodcastBrowser.py:59-62` blendet die Aktionsknöpfe aus („Actions live
in the app menu"), nur der Status steht im Kopf; rechts bleibt **ein** Knopf
„Podcast abonnieren…" (`:85-89`). Alle übrigen Aktionen liegen im Anwendungsmenü.

Der Port folgt dem jetzt:

1. **Der Dock öffnet sich nie von selbst.** Er bleibt die Zusatzansicht
   (`Ansicht → „Podcast-Abos anzeigen"`) und erscheint nur, wenn der Nutzer ihn
   verlangt.
2. **Die Podcast-Seite trägt die Werkzeugleiste der Referenz:** „Feeds aktualisieren"
   links, „Podcast abonnieren…" rechts, sonst nichts. Herunterladen, Senden,
   Entfernen, Einstellungen und Ablage anwenden bleiben im Podcast-Menü; sie wirken
   auf die Auswahl im Baum der Seite, weil ein Baumklick die Zeilen der Dock-Tabellen
   mitführt (`selectPodcastTreeRow`). *(Ein Zwischenstand mit sieben Textknöpfen auf
   der Seite hat genau den Fehler reproduziert, den dieser Abschnitt behebt: der
   Layout-Test meldete sieben auf 82 px gequetschte Knöpfe bei 1200 px Fensterbreite —
   die Referenz hat sie deshalb im Menü.)*
3. **Die Seite bekommt eine eigene Statuszeile** (`podcastPageStatus`). Ohne sie wäre
   ein Refresh aus dem Menü stumm geblieben, weil der Statustext im verborgenen Dock
   saß. `Window::setPodcastStatus()` schreibt beide Stellen aus einer Quelle
   (`podcastBrowser._set_status`).

Abnahme: `ctest` → 65/65. `qt-viewer-state-and-models` prüft: nach dem Öffnen eines
Geräts **mit** Abo bleibt der Dock unsichtbar, die Seite bietet „Podcast abonnieren…"
aktiv an, sie trägt **keinen** Herunterladen-/Entfernen-/Einstellungen-Knopf (die
liegen im Menü), und ihre Statuszeile meldet den Katalogzustand. `ui-shots` → 0
Befunde; im Dump steht `podcastDock … HIDDEN`, die Seite zeigt Werkzeugleiste, Baum
und Statuszeile.

**Offen:** Der Dock existiert weiter für seine eigenen Ansichten („Nur ungespielte
Folgen", Zählermodi, „Neueste Podcasts"/„Podcastreihen"). Ziel bleibt, diese in die
Seite zu holen und den Dock ganz zu entfernen — dann gibt es nur noch eine
Podcast-Oberfläche, wie in der Referenz.

## 53. „Auf diesem iPod" gehört nicht in die linke Leiste

Rückmeldung: Links stand neben „AUF DIESEM PC" auch „AUF DIESEM IPOD" — doppelt, denn
die Geräte-Kategorien sind rechts. Berechtigt; die Doppelung war meine Zutat aus §48,
keine der Vorlage.

Die Referenz teilt es eindeutig:

- **Links** (`podsyncShell.PodSyncLibraryPane`): Kopf „AUF DIESEM PC" plus die sieben
  Kategorien der lokalen Bibliothek — sonst nichts.
- **Rechts** (`podsyncShell.add_device_shortcuts`, :63-82): Kopf „AUF DIESEM IPOD" und
  die Geräte-Kategorien in der Seitenleiste.

Der Port hat den Geräte-Abschnitt der linken Leiste deshalb entfernt: `libraryDevice*`,
`librarySectionDevice`, deren Freigabe in `updateDeviceActions()` und die
Beschriftung in `retranslate()` sind weg, samt CSS-Selektor in `design.hpp`. Links
stehen jetzt genau sieben Zeilen „AUF DIESEM PC"; `ui-shots` zeigt sie einzeln mit
`libraryLocal0…6`.

Die Geräte-Kategorien bleiben vollständig erreichbar — über die rechte Seitenleiste
(Gerät, Musik, Videos, Podcasts, Fotos) und über **Ansicht → „Auf diesem iPod"**
(sieben Einträge, `view_device_actions_`, freigeschaltet mit einem Gerät).

Abnahme: `ctest` → 65/65. `qt-viewer-state-and-models` prüft: kein
`librarySectionDevice`, keine `libraryDevice*`-Zeile, sieben `libraryLocal*`-Zeilen;
mit Gerät öffnet die **Seitenleiste** „Musik" die iPod-Titel und die Ortsleiste nennt
„Music". `ui-shots` → 0 Befunde.

**Offen:** `Ansicht → „Auf diesem iPod" → Playlists` bleibt wirkungslos, weil die
Playlist-Gruppenzeile des Quellbaums nicht auswählbar ist (`SourceModel::flags`) und
`activateSource()` sie deshalb verwirft — das war schon vorher so und braucht einen
eigenen Schritt (Geräte-Playlists als eigene Seite wie `playlistBrowser` der Vorlage).
Zusätzlich: Der Testpfad `build-Qt-Release\app\DeinTunes.exe` war zuletzt veraltet
(§52-Nachtrag: Deploy erfolgt jetzt nach jedem Build, `check_cpp_desktop_runtime.py`
grün, Startskript nimmt die neuere Datei).


## 54. Keine „iTunesDB"-Spalte: der Quellbaum ist Navigation, nicht Ansicht

Rückmeldung: Neben der linken Leiste stand eine Spalte „iTunesDB".

Sie war der Quellbaum (`sourceTree`) des Ports. Er trägt als Wurzelzeile den
Dateinamen der Datenbank (`SourceModel::data`, `QFileInfo(source_path).fileName()`),
darunter die Kategorien mit ihren Zählern. Zwei Stellen machten ihn sichtbar, obwohl
der Aufbau ihn versteckt:

1. `publish()` rief nach jedem neuen Datenstand `source_tree->show()`.
2. `QSplitter::setSizes({210, 660, 250, 160})` mit vier Kindern: `setSizes()` macht
   jedes Kind sichtbar, das eine Größe ungleich null bekommt — also auch die zuvor
   versteckten Bäume.

Die Vorlage hat dort keinen Baum: ihr Gerätebrowser zeigt die Titelliste (mit Artwork)
und die Kategorien kommen aus der Seitenleiste/ dem Ansicht-Menü
(`musicBrowser.py:110-209`). Der Port folgt dem jetzt:

- `tree_`/`pc_tree_` sind reine Navigationszustände: als Kind der Geräteseite erzeugt,
  versteckt, **nicht** im Splitter. `openDeviceCategory()`/`activateSource()` setzen
  weiterhin ihre Auswahl — das ist der Filterweg.
- Der Splitter hält nur noch die Titelliste und eine schmale Artwork-Spalte
  (`coverPane`, 166 px, Bild 150 × 150 oben). Die Spalte bleibt immer stehen; vorher
  wurde das Bild ein- und ausgeblendet und die Liste sprang dabei.
- Ablegen per Drag & Drop zielt jetzt auf die **Liste** (`table_->viewport()`), nicht
  mehr auf den unsichtbaren Baum. Erlaubt ist es, wenn die gezeigte Kategorie Musik,
  Podcasts oder Hörbücher ist (`committed_.category`).

**Neues Prüfwerkzeug:** `ui-shots --fixture <ordner>` schreibt ein echtes
iPod-Verzeichnis (`iPod_Control/Device/SysInfo`, `iTunesDB`, Nutzdateien) mit der
Datenbankform der Qt-Tests und öffnet es. Damit lässt sich die Geräteansicht ohne
Hardware ansehen — genau dafür war dieser Fehler vorher unsichtbar.

Abnahme: `ctest` → 65/65; neu: mit einem Gerät ist weder `sourceTree` noch
`pcSourceTree` sichtbar. `ui-shots --fixture` → 0 Befunde, Dump: `trackTable 676x760`,
`coverPane 166x760`, beide Bäume `HIDDEN`.


## 55. Der Port arbeitet auf den Daten der Vorlage

Die Vorlage hält Einstellungen, PC-Index und Podcast-Katalog unter **einem** tragbaren
Datenverzeichnis (`<dir>/settings` und `<dir>/data/library`; `settings_paths.py:10-70`).
Der Port rechnete zwar mit demselben Vertrag, wurde aber ohne diese Umgebung gestartet
und zeigte deshalb auf `~/iOpenPod/library` — die echten Abos lagen woanders.

- **`--data-dir <pfad>`** setzt `PODSYNC_NATIVE_DATA_DIR` vor dem ersten Lesezugriff;
  `Start-DeinTunes-CPP.vbs` reicht Argumente bereits weiter.
- **Größengrenze korrigiert:** `read_document()` lehnte Dateien über 16 MiB ab. Der
  echte Katalog der Vorlage ist **28,9 MB** (`runtime/native-state/data/library/podcasts/
  subscriptions.json`), wurde also verworfen. Grenze jetzt 256 MiB.
- **`ui-shots` zeigt Modellinhalte:** der Podcast-Baum wird mit Namen und Anzahl
  ausgegeben — der Widget-Dump allein konnte nicht zeigen, *welche* Daten geladen sind.
- **Automatische Erkennung (Nachtrag):** Ohne `--data-dir`/`PODSYNC_NATIVE_DATA_DIR`
  sucht `desktop/data_directory.*` das portable Verzeichnis
  `<Installation>/runtime/native-state` neben bzw. oberhalb der EXE und in den alten
  PodSync-/DeinTunes-Ordnern auf dem Desktop; erst danach greift `~/iOpenPod`. Ein
  normaler Start findet damit die vorhandenen 61 Abos samt Covern, statt eine leere
  Zweitablage zu öffnen („Abos vergessen“, „Bilder fehlen“). `--data-dir` gewinnt
  weiterhin.
- **Cover-Cache:** `podcastIcon()` merkt sich keine leeren Bilder mehr, und ein
  Quellenwechsel (PC ↔ iPod) leert den Cache. Vorher blieb ein einmal nicht
  gefundenes Cover dauerhaft leer, weil der relative Pfad der Schlüssel war.
- **Vorherige Abo-Datei:** `save_local_subscriptions()` prüft die vorhandene Datei,
  bevor sie ersetzt wird, und legt sie als `subscriptions.previous.json` ab
  (`local_store.py:194-204`). Eine kaputte Datei wird weiterhin abgelehnt, ohne dass
  eines der beiden Dokumente angefasst wird.

Nachweis mit einer Kopie der echten Daten (`build-Qt-Release/realdata`):
`ui-shots` meldet **„Podcast-Baum: 61 Sendungen"** (u. a. Machine Gods, Hard Fork,
Radiowissen, 99% Invisible, Stay Forever), die Statuszeile der Seite bleibt leer —
also kein Ladefehler und kein leerer Katalog. `ctest` → 65/65.

Start gegen die echten Daten:
`DeinTunes.exe --data-dir "<Datenordner>"` (Beispiel:
`cpp/build-Qt-Release/realdata`).

**Nächste Vorlagen-Lücken** (in `settings.json` der Vorlage belegt):
`show_art_in_tracklist: true` (Cover in den Listenzeilen statt der 166-px-Spalte) und
`track_list_columns_by_content` (eigene Spaltensätze für Musik, Podcast, Video,
Playlist, Hörbuch — der Port hat vier feste Spalten). Dazu der noch fehlende
OPML-/`.itl`-Import.


## 56. Spalten der Titelliste nach der Vorlage

Bis hierher hatte der Port vier feste Spalten (Titel, Interpret, Album, Dauer) — in der
Vorlage hat **jeder Inhaltstyp seinen eigenen Spaltensatz**
(`gui/widgets/MBListView.py:563-587`), dessen Breiten das Einstellungsfile je Inhalt
speichert (`track_list_columns_by_content`, `:663-676`).

Der Port liest die Vorlage jetzt ab, statt zu raten:

| Inhalt | Spalten (Reihenfolge wie in der Vorlage) |
|---|---|
| Musik | Titel, Interpret, Album, Genre, Jahr, Dauer, Hinzugefügt |
| Podcast | Titel, Interpret, Album, Dauer, Veröffentlicht, Hinzugefügt |
| Hörbuch | Titel, Interpret, Album, Dauer, Hinzugefügt |
| Video | Titel, Interpret, Album, Dauer, Medienart, Hinzugefügt |
| Playlist | #, Titel, Interpret, Album, Genre, Jahr, Dauer, Hinzugefügt |

Die Vorlage nennt zusätzlich `track_number`, `rating`, `play_count_1`,
`chapter_count`, `Description Text`, `size`, `bitrate`, `bookmark_time`. Diese Spalten
**fehlen bewusst**: `LibraryTrack` trägt ihre Werte nicht, und eine leere Spalte würde
eine Angabe vortäuschen, die die Bibliothek nicht hat.

Weiter umgesetzt:

- `TrackModel::content()` schaltet den Satz nach der gezeigten Kategorie
  (`trackContent()`: Playlist → Playlist-Satz, Podcasts/Hörbücher/Video/… → ihr Satz),
  `publish()` ruft es nach jeder neuen Sammlung auf.
- **Breiten** aus `track_list_columns_by_content` (`SettingsStore::columnWidths`), je
  Spalte über ihren Vorlagenschlüssel; ohne gespeicherten Wert gilt ein Standard. Die
  Vorlage zieht das im Konstruktor einmal, damit die leere Liste nicht springt.
- **Sortierung** folgt der Spalte: Titel/Interpret/Album/Dauer, `Jahr` und
  `Veröffentlicht` → `date_released`, `Hinzugefügt` → `date_added`, alles andere bleibt
  Quellreihenfolge (`TrackModel::requestSort` nimmt jetzt `TrackSort` statt Spaltenindex).
- Numerische Spalten (Jahr, #) sind rechtsbündig wie `NUMERIC_COLUMNS` der Vorlage.
- `ui-shots` gibt Spaltensatz und Breiten aus — der Nachweis ist damit reproduzierbar.

Abnahme: `ctest` → 65/65 (neu: Musik-, Podcast- und Playlist-Sätze samt Reihenfolge
und die Stundenformatierung in der richtigen Spalte). `ui-shots` mit den echten Daten
der Vorlage: `Titel 524px, Interpret 264, Album 185, Genre 119, Jahr 56, Dauer 70,
Hinzugefügt 100` — genau die Werte aus `track_list_columns_by_content.music`.

**Offen:** `show_art_in_tracklist` (32-px-Artwork-Spalte) ist noch nicht umgesetzt; sie
ersetzt dann die 166-px-Cover-Spalte der Geräteseite.

## 57. "Podcast-Reiheneinstellungen" ist ein Strip, kein Fenster

Der Menüeintrag **Bearbeiten → Podcast-Reiheneinstellungen** schaltete im Port das
gesamte Podcast-Dock (zwei Tabellen) ein und aus — und die Werte selbst lagen in einem
selbst erfundenen Dialog. Beides ist falsch:

- `podsyncHeader.py:54-55`: der Eintrag ist ein *checkable* Menüpunkt.
- `podsyncHeader.py:198-199`: er hängt an `browser._feed_settings_button`, also an der
  Einstellungsleiste des Podcast-Browsers — nicht an einer Ansicht.
- `podsyncHeader.py:249`: der Eintrag ist nur mit gewähltem Abo aktiv.
- `podcastBrowser.py:1984-2021`: die Leiste ist ein `QFrame` mit einem **FlowLayout**
  (Abstand 12), fünf Paaren „Label + Steuerelement“, standardmäßig versteckt, und
  speichert bei jeder Änderung (`:2012-2017`).

Der Port hat jetzt genau das: `PodcastFeedSettings` (`cpp/desktop/podcast_feed_settings.hpp`)
mit Folgenzahl, Füllmodus, Entfernmodus, „Gehört → entfernen“ und „Entfernen ab Alter“ im
FlowLayout (`cpp/desktop/flow_layout.hpp`), versteckt ab Start, speichernd bei jeder
Änderung. Die Vorlage hat *einen* Browser, der Port zwei Oberflächen, also besitzt jede
ihre eigene Leiste:

| Oberfläche | Katalog | Aufruf |
|---|---|---|
| Podcast-Seite | PC-Abos | Menüeintrag (bringt die Seite nach vorn) |
| Podcast-Dock (Gerät) | Geräte-Abos | Knopf „Ablage-Einstellungen“ im Dock |

Dabei gefundener Fehler: ein Seitenwechsel verlor die gewählte Podcastreihe (die
aktuelle Zeile der Abo-Tabelle wurde ungültig), wodurch die Leiste dauerhaft deaktiviert
blieb. Der Port merkt sich die Reihe jetzt in `podcast_selected_row_` und
`podcastSelectedFeedRow()` fällt darauf zurück — wie `_selected_feed` der Vorlage.

Abnahme: `ctest` 65/65; neue Prüfungen: beide Leisten starten versteckt, der Menüeintrag
zeigt die Seiten-Leiste und wechselt auf die Podcast-Seite, der Dock-Knopf zeigt die
Geräte-Leiste mit den gespeicherten Werten (3 / „newest“ / „never“), eine Änderung auf 7
landet in der Abo-Datei des Geräts, erneutes Drücken versteckt sie wieder. `ui-shots`
meldet keine Befunde; die Layout-Invariante hätte die gequetschten Labels der ersten
Fassung gefunden (55 px statt 228 px Hinweisbreite) — deshalb das FlowLayout.


## 58. Artwork-Spalte statt Cover-Kasten, Foto-Viewer nennt seinen Platzhalter

Zwei Kästen, die die Vorlage nicht hat bzw. anders füllt:

**Geräteseite.** Der Port stellte neben die Titelliste eine eigene Spalte
(`#coverPane`, 166 px) mit einem 150×150-Kästchen darin — ein Kasten im Kasten, den
niemand bestellt hat. Die Vorlage zeigt das Cover **in der Zeile**
(`settings.json: show_art_in_tracklist`, `MBListView.py:634-649`: 32-px-Thumbnail in
einer 44 px breiten Spalte, `_art_column_width() = ART_THUMB_SIZE + ART_THUMB_COLUMN_PADDING`).
Der Port hat jetzt genau das: `TrackModel::Column::artwork` als erste Spalte (leere
Überschrift wie in der Vorlage, feste 44 px, `DecorationRole` mit gecachtem
ArtworkDB-Vorschaubild), `QTableView::setIconSize(32, 32)`, kein Splitter und kein
Cover-Fenster mehr. Geschaltet wird sie über `SettingsStore::showArtworkInTracklist()`.

Nebenbefund: die Album-/Interpret-Gruppierung und der Proxy-Filter benutzten feste
Spaltennummern (Album = 2, Interpret = 1). Mit der Artwork-Spalte verschiebt sich alles
um eins — jetzt liefert `TrackModel::columnOf()` die Nummer, und der Test, der die
Statuszeile prüft, hat den Fehler sofort gefunden.

**Fotoseite.** Der Viewer rechts (in der Vorlage vorhanden: `photoBrowser.py:588-642`,
`photoViewer.py:41`) zeigte bei fehlender Auswahl ein leeres 120-px-Feld. Die Vorlage
beschriftet es: `photoViewer.py:318` setzt „Select a photo“, `:335` „Preview unavailable“.
Der Port macht dasselbe („Foto auswählen“ / „Vorschau nicht verfügbar“) und nutzt die
Höhe der Vorlage (280 px).

Abnahme: `ctest` 65/65; neue Prüfungen: `coverPane`/`coverPreview` existieren nicht mehr,
`iconSize` ist 32×32, die Musik-Spalten lauten `"", Titel, Interpret, Album, Genre, Jahr,
Dauer, Hinzugefügt`, die Artwork-Spalte bleibt bei 44 px, Podcast- und Playlist-Sätze
ebenso mit führender Leerspalte. `ui-shots`-Dump: `Spalten der Titelliste (8)` mit
`0 «» 44px`, danach die gespeicherten Breiten der Vorlage; `photoViewerPreview` zeigt
«Foto auswählen». Keine Befunde.



## 59. Folgenzeile trägt ihre Inhaltsangabe (statt einer zweiten Zeile mit dem Titel)

Beim Aufklappen einer Podcastreihe stand unter einer Folge noch einmal die Folge — mit
Namen. Ursache: der Port hängte die Inhaltsangabe als **eigene Kindzeile** unter jede
Folge. In der Vorlage gehört sie **in die Folgenzeile**:

- `podcastShowDelegate.py:52-59`: Zeile 1 = Titel, Zeile 2 = die Inhaltsangabe in kleiner,
  gedämpfter Schrift, einzeilig gekürzt.
- `podcastTree.py:179`: Zeilenhöhe 60 px mit Inhaltsangabe, 40 px ohne.
- `podcastTree.py:159-166`: eine Zeile *unter* der Folge gibt es nur beim Aufklappen, und
  sie zeigt dann den **vollen** Text.
- `podcastTree.py:182`: der Tooltip verspricht „Aufklappen, um die vollständige
  Inhaltsangabe zu lesen“ — also mehr, als die Zeile schon zeigt.

Genau dort lag der Fehler: **287 der 23 259 Folgen** in der Bibliothek des Nutzers
wiederholen im Feld `description` ihren eigenen Titel (z. B. „Otherworld – Episode 43:
The Animal Spirit“). Die Kindzeile zeigte damit denselben Text noch einmal.

Der Port macht es jetzt wie die Vorlage:

- `PodcastRowDelegate` (`cpp/desktop/podcast_row_delegate.hpp`) zeichnet die Folgenzeile
  zweizeilig (Titel, darunter die Inhaltsangabe gedämpft und gekürzt); `sizeHint` liefert
  60 px bzw. 40 px.
- `PodcastTreeModel::DescriptionRole` (`Qt::UserRole + 32`, wie `DESCRIPTION_ROLE` der
  Vorlage) liefert diese Angabe; `podcast_tree_view_` bekommt den Delegate und
  `setUniformRowHeights(false)`.
- `PodcastTreeModel::has_details()` öffnet eine Zeile unter der Folge **nur**, wenn die
  Inhaltsangabe mehr sagt als der Titel. Wiederholt sie ihn, bleibt sie in der Zeile —
  kein Aufklapp-Pfeil, keine doppelte Zeile.

Abnahme: `ctest` 65/65 mit einem neuen, modellnahen Block: die Rolle der Folgenzeile trägt
die Inhaltsangabe, bei „Inhaltsangabe == Titel“ gibt es keine Kindzeile, die Zeilenhöhe ist
60 px, bei ausführlicher Inhaltsangabe liefert das Aufklappen den vollen Text. `ui-shots`
mit den 61 echten Abos: „Machine Gods“ (echte Inhaltsangabe) zeigt weiterhin die
Aufklapp-Zeile, Folgen mit Titel-Wiederholung nicht; keine Layout-Befunde.


## 60. Werkzeugleiste der PC-Seite nach der Vorlagen-Oberfläche

Die Referenz-Oberfläche (Screenshot des Nutzers) zeigt über der Titelliste **eine** Zeile:
Ansichtsauswahl `Titel ▾`, `Neu einlesen`, `Tags bearbeiten…`, dann das Suchfeld
„Mediathek durchsuchen…". Der Port hatte dort Suchfeld, ein **Sortierfeld** und ein
Gruppenfeld — die Sortierbox gibt es in der Vorlage nicht (ihre Tabelle sortiert über den
Kopf, `localMusicBrowser.py:68-78`).

Jetzt wie die Vorlage (`localMusicBrowser.py:141-161`):

| Element | Objektname | Vorlage |
|---|---|---|
| Ansicht: Titel / Alben / Künstler / **Genres** | `libraryView` | `:141-144` (`music_view`) |
| „Neu einlesen" | `libraryRescan` | `:153` (`rescan`) |
| „Tags bearbeiten…" | `libraryEditTags` | `:153` (`edit_tags`) |
| Suchfeld „Mediathek durchsuchen…" | `libraryFilter` | `:160` |

- `rescanLibrary()` liest den offenen PC-Index neu ein (`:267`).
- `editLocalFileTags()` ist der Datei-Tag-Dialog der Vorlage (`:418-431`): Titel,
  Interpret, Album, Genre des gewählten lokalen Titels, geschrieben über
  `write_id3v2_tag`/`write_mp4_tags` und `QSaveFile` (die Originaldatei bleibt bei einem
  Fehlschlag unversehrt).
- Die Gruppierung kennt jetzt auch **Genres** (`libraryGroupColumn`, `:143`).

Abnahme: `ctest` 65/65 (Toolbar-Prüfung: `libraryView` mit vier Einträgen,
`libraryRescan`, `libraryEditTags`, kein `librarySort`); `ui-shots`-Dump zeigt die Zeile
in dieser Reihenfolge (`Titel` 132 px, „Neu einlesen" 170 px, „Tags bearbeiten…" 218 px,
Suchfeld „Mediathek durchsuchen…"), keine Befunde.

### Offene Abweichungen zur Vorlagen-Oberfläche (nächste Schritte)

Der Screenshot zeigt rechts eine deutlich reichere Geräteleiste als der Port. Was fehlt:

1. Cover-Thumbnail über dem Gerätenamen.
2. „Speicher"-Block mit Balken und „27 GB frei", „Datenbank" mit „2 % belegt".
3. Aufklappbares „Technische Details".
4. Knopfreihe „Auswählen…" / „Auswerfen" (der Port hat „Auswerfen" nur als Textzeile).
5. „⚙ Sync-Einstellungen…".
6. Abschnitt **VERWALTUNG** mit „Backups" und „Tags vereinheitlichen" (Port: nur die
   Tag-Zeile ohne Überschrift).
7. Abschnitt **AUF DIESEM IPOD** mit sieben Zeilen (Musik, Podcasts, Hörbücher, Serien,
   Filme, Videos, Playlists — `sidebar.py:1062`). Der Port hat fünf Zeilen in falscher
   Reihenfolge (Gerät, Musik, Videos, Podcasts, Fotos).


## 61. Rechte Seitenleiste: sieben Kategorien, zwei Abschnitte, Backups

Der Screenshot der Vorlage zeigt die Geräteleiste mit **"AUF DIESEM IPOD"** über sieben
Zeilen und **"VERWALTUNG"** über Backups und der Tag-Zeile. Der Port hatte fünf Zeilen in
eigener Reihenfolge (Gerät, Musik, Videos, Podcasts, Fotos) und keine Überschriften.

Jetzt nach `sidebar.py:1062` und `:1027-1039`:

| Zeile | Objektname | Vorlage / Wirkung |
|---|---|---|
| — (Gerätewurzel) | — | Karte/Brotkrume, kein Eintrag; `clearCategory()` |
| Musik | `sidebarCategory0` | iPod-Musik (`openDeviceCategory(0)`) |
| Podcasts | `sidebarCategory1` | Podcast-Seite (PC-Abos, ohne Gerät nutzbar) |
| Hörbücher | `sidebarCategory2` | `openDeviceCategory(2)` |
| Serien | `sidebarCategory3` | `openDeviceCategory(3)` |
| Filme | `sidebarCategory4` | `openDeviceCategory(4)` |
| Videos | `sidebarCategory5` | `openDeviceCategory(5)` |
| Playlists | `sidebarCategory6` | `openDeviceCategory(6)` |
| **AUF DIESEM IPOD** | `sidebarSectionDevice` | Abschnittsüberschrift |
| **VERWALTUNG** | `sidebarSectionMaintenance` | Abschnittsüberschrift |
| Backups | `sidebarBackups` | öffnet `showDeviceBackups()` (`:1029`) |

„Fotos" ist weg: die Vorlage hat dafür keinen Eintrag, die Seite hängt am Ansicht-Menü
und dessen Eintrag folgt der Fotodatenbank des Geräts.

Nebenbefunde, die dabei auffielen und behoben wurden:

- `ensureSelectedVisible()` behandelte „keine Kategorie" als unsichtbare Auswahl und
  wählte beim ersten Refresh „Musik" — die Gerätewurzel war damit nicht haltbar. Der
  Zustand `kSidebarDeviceCategory = -1` wird jetzt respektiert.
- Die Freigabe der Zeilen hing an `device_snapshot_`, das `publish()` nur bei einem neuen
  Quellwechsel setzt; die Seitenleiste zeigte dadurch einen geladenen iPod als „gesperrt".
  Gating und `openDeviceCategory()` lesen jetzt den **angezeigten** Snapshot — dieselbe
  Quelle, die auch die Gerätekarte füllt.

Abnahme: `ctest` 65/65 (Sidebar-Test: sieben deutsche und englische Labels in
Vorlagenreihenfolge, beide Abschnittsüberschriften, Backups-Zeile, `clearCategory()`;
Fenster-Test: gesperrte Zeilen ohne Gerät, Podcasts-Zeile öffnet die Podcast-Seite,
Gerätewurzel + Klick auf „Musik" öffnet die iPod-Musik). `ui-shots`-Dump:

```
QLabel "sidebarSectionDevice"      [12,32  264x12] «AUF DIESEM IPOD»
QPushButton "sidebarCategory0..6"  «Musik» «Podcasts» «Hörbücher» «Serien» «Filme» «Videos» «Playlists»
QLabel "sidebarSectionMaintenance" [12,332 264x12] «VERWALTUNG»
QPushButton "sidebarBackups"       [12,352 264x32] «Backups»
```

Keine Layout-Befunde.

### Offen (nächste Schritte)

1. Speicher-/Datenbank-Block mit Balken (`sidebar.py:211-290`: `Speicher`, `27 GB frei`,
   `Datenbank`, `2 % belegt`).
2. Aufklappbares „Technische Details" (`:324`).
3. Knopfreihe „Auswählen… / Auswerfen" (`:988`, `:190`) und „⚙ Sync-Einstellungen…"
   (`:1013`) — „Auswerfen" ist derzeit eine Textzeile.
4. Cover-Thumbnail über dem Gerätenamen.


## 62. Podcast-Katalog folgt der Oberfläche, Folgen tragen ihre Bilder

**Falsche Quelle.** Der Knopf „Podcasts" in der rechten Leiste gehört zum iPod
(`sidebar.py:1062`), zeigte aber die Abos des PCs. Ursache: der Podcast-Browser hatte
keinen Begriff von „welche Quelle", `syncPodcasts()` lief nur beim Öffnen/Schließen eines
Geräts, und die Seite selbst machte nur `setPage()`. War der Katalog vorher lokal geöffnet
worden (Start ohne Gerät), blieb er lokal.

Jetzt gibt es `Window::openPodcasts(bool device_source)`:

| Aufruf | Quelle | Vorlage |
|---|---|---|
| rechte Leiste „Podcasts" | Geräte-Abos | `sidebar.py:1062` |
| linke Leiste „Podcasts" | PC-Abos | `podsyncHeader.py:70` |
| `publish()` einer Gerätebibliothek | Geräte-Abos | Vorlage folgt der aktiven Quelle |

Ohne Gerät fällt die Gerätezeile auf den PC-Katalog zurück (den einzigen, den es dann
gibt). Die Seite nennt die Quelle in `podcastPageHint` („Abos des geöffneten Geräts" /
„Abos dieses PCs"), was der Test prüft.

**Fehlende Bilder.** Weder `PodcastFeedModel` noch `PodcastTreeModel` lieferten Artwork,
und der neue zweizeilige Delegate zeichnete nur Text. Jetzt:

- `Qt::DecorationRole` in beiden Modellen; **Folgenzeilen tragen das Bild ihrer Sendung**
  (`podcastTree.py:176`: `child.setIcon(0, group.icon(0))`).
- `PodcastRowDelegate` malt ein 32-px-Bild links und rückt beide Textzeilen dahinter
  (`podcastShowDelegate.py:49`).
- `Window::podcastIcon()` dekodiert `PodcastFeed::artwork_path` einmal je Datei und cacht
  das Ergebnis (auch das leere).

Grenze, die der Port nicht überschreitet: er lädt keine Feed-Bilder herunter. Ein Symbol
erscheint also genau dann, wenn `artwork_path` in den Abo-Daten steht; ein Abo ohne Datei
bekommt **kein** erfundenes Bild — der Test prüft beides (leere Rolle ohne Datei, Symbol
mit einer echten Bilddatei, auch auf der Folgenzeile).

Abnahme: `ctest` 65/65, `ui-shots` ohne Befunde.

## 63. Abo-Katalog behält seine Quelle, Spalten enden an der Listenkante

Zwei Fehler aus dem Betrieb, beide in `window.cpp`:

- **Der Abo-Katalog sprang um.** `Window::syncPodcasts()` leitete „verbunden" aus dem
  *angezeigten* Snapshot ab. Wurde ein PC-Musikordner gelesen (`openHostIndex`), war
  `deviceRoot()` leer, obwohl das Gerät weiterhing — der Katalog sah ein getrenntes Gerät
  und wechselte die Datei. Jetzt kommt „verbunden" aus `deviceRootOf(device_snapshot_)`,
  und `openPodcasts()` bestimmt `from_device` genauso: die Zeile entscheidet die Quelle,
  nicht die Seite im Vordergrund (`sidebar.py:1062`, `podsyncHeader.py:70`).
- **Ein fehlgeschlagener Wechsel leerte die Seite.** `openPodcasts(false)` setzte
  `podcast_local_ = true` *vor* `open_local()`. Lief gerade ein Task (`open_local` bricht
  dann mit „Ein Vorgang läuft noch" ab) oder war die Datei unlesbar, stand die Seite leer
  da, obwohl der alte Katalog gültig war. Jetzt wird das Merkmal erst nach erfolgreichem
  Laden gesetzt; ein Fehler oder ein laufender Task lässt den bisherigen Katalog stehen,
  meldet den Grund und füllt die Ansichten über `refreshPodcastViews()`. Der frühe
  Rückweg („PC-Katalog ist schon offen") füllt sie ebenfalls neu, damit eine neu gebaute
  Seite ihre Zeilen zeigt.

Die Spalten liefen über die Kante: `applyColumnLayout()` skalierte die gespeicherten
Breiten zwar herunter, die 44-px-Untergrenze konnte die Summe aber **größer** als den
Viewport lassen, und `setStretchLastSection(true)` rechnete die senkrechte Bildlaufleiste
als nutzbaren Platz — die letzte Spalte wurde abgeschnitten statt zu füllen. Der Port
verteilt den Rest jetzt selbst auf die letzte Spalte (`MBListView.py:1402`, `:2207`
machen dasselbe über `stretchLastSection`) und trimmt Überlauf aus den breitesten
Spalten. Beide Tabellen haben 44 px Mindestbreite (`:647-649`), und die Bibliotheksseite
bekommt denselben Resize-Haken wie die Geräteseite.

Abnahme: `ctest` 65/65. `ui-shots` zeigt 44+235+144+151+91+53+53+75 = 846 px, genau die
Breite der Liste (vorher 854 px, 8 px abgeschnitten), ohne Befunde in de und en. Neuer
Test: mit gemountetem Gerät bleibt der Gerätekatalog beim Lesen eines Musikordners
bestehen, und die PC-Zeile öffnet danach weiterhin die PC-Datei.

## 64. Gerätekarte: Cover, Speicher-/Datenbank-Balken, technische Details, Knopfreihe

Die vier Punkte aus §60/§61 sind gebaut, alle nach `sidebar.py`:

| Element | Vorlage | Port |
|---|---|---|
| Cover | `:159-164` 64×88 `icon_label`, Fallback `ipodIllustration.ipod_placeholder()` (`:459-463`) | `sidebarCover`, dieselbe Zeichnung in `ipodPlaceholder()` (96×136-Grundfläche, gleiche Farben/Geometrie) |
| Speicher | `:211-277` „Speicher", Balken 6 px, Wert `{v0:.0f} GB frei` (`:731`) | `sidebarCapacity`, `storageManageButton`, `sidebarStorageBar`, `sidebarStorageValue` |
| Datenbank | `:279-316` „Datenbank", Balken 5 px, Wert `{v0}% belegt` (`:815`) | `sidebarDatabaseStorage`, `sidebarDatabaseBar`, `sidebarDatabaseValue` |
| Technische Details | `:322-443` `QToolButton`, Scrollbereich max. 260 px, Abschnitte Identity / USB / SCSI / Database / Capabilities / Storage | `sidebarTechToggle` (Pfeil dreht), `sidebarTechDetails` (`deviceTechnicalContent`), Zeilenlabels wörtlich wie die Vorlage |
| Knopfreihe | `:988-1020` „Auswählen…" + „Auswerfen" (:190, in der Zeile umgehängt :1008), „Sync-Einstellungen…", „Neu einlesen" im Tech-Inhalt (:1009) | `sidebarSelectDevice`, `sidebarEject` (jetzt ein Knopf), `sidebarSyncSettings`, `sidebarRescan` |

Werte kommen aus der Geräteprüfung, nicht aus der Bibliothek: `ipod::inspect_device`
(Modellnummer kanonisch, Seriennummer, FireWire-GUID, Datenbankversion, Hash-Verfahren),
`std::filesystem::space` (Kapazität/frei, Balken = belegter Anteil) und die
Dateigröße der Datenbank. Die **Datenbankgrenze** folgt `device/capabilities.py:26-27`
und `:576-595`: 32 MiB, für einen iPod der 5./5.5. Generation ab 60 GB 64 MiB. Die
Knöpfe lösen dieselben Slots wie das Gerätemenü aus (`chooseDevice`, `rescanDevice`,
`ejectDevice`, `showStorageManagement`, Sync-Seite), die Knöpfe tragen
`button_css("secondary", "sm")` als 9-pt-Schrift mit kleiner, zentrierter Polsterung —
mit der 10-pt-Regel der Leiste (`design.hpp:163`) wurden „Auswählen…" und „Auswerfen"
sonst abgeschnitten. Der Gerätename kürzt wie die Vorlage (`:539-553`) und führt den
vollen Text im Tooltip; die Kürzung folgt jetzt der eigenen Breite (Resize-Haken),
weil der Name neben dem Cover weniger Platz hat.

**Grenzen, die der Port nicht überschreitet:** Es gibt keinen Produktfoto-Speicher, also
zeigt das Cover die neutrale Zeichnung der Vorlage. Zeilen ohne Quelle in der
Geräteprüfung (Firmware, Board, USB, SCSI, Konferenzen, Codecs, Formate außer den
Artwork-IDs) bleiben „—"; die Vorlage füllt sie aus `SysInfoExtended`, das der Port nicht
liest. „Art Formats" listet die Format-IDs der Port-Tabelle, nicht die Pixelmaße der
Vorlage.

Abnahme: `ctest` 65/65 (Sidebar-Test: Cover, beide Balken mit `27 GB frei` / `3% belegt`,
Auf-/Zuklappen, Sprachwechsel, Zurücksetzen; Fenster-Test: nach dem Öffnen des
Fixtures-Geräts sind Balken sichtbar, `MA623`, `32.0 MB`, FireWire-GUID, Auswerfen aktiv).
`ui-shots` ohne Befunde in de und en — die vorher gemeldeten Abschneidungen an Name und
Knopfreihe sind weg.

## 65. Verdrahtung: Auswahl-Befehle, Suchfeld und die iPod-Menüs

Sechs Stellen waren an den falschen Empfänger gehängt; alle nach der Vorlage:

| Symptom | Ursache | Vorlage / Korrektur |
|---|---|---|
| Suchfeld der PC-Seite startete eine Geräteabfrage und füllte das Geräte-Suchfeld | beide `QLineEdit` spiegelten sich gegenseitig in `search_` | `localMusicBrowser.py:212-220` verbindet den Text mit `grid.setSearchFilter`, und `MBGridView.py:148-151` filtert **nach Titel**. Der Port hat jetzt `LibraryProxy::setSearchText` (Titel, ohne Groß/Klein); die beiden Spiegel-Verbindungen sind weg |
| Kopieren, „Auswahl löschen…", „Markiert", Playlist hinzufügen/entfernen, „Index entfernen" taten auf der PC-Seite nichts | alle lasen `table_->selectionModel()` — die **versteckte Gerätetabelle**; die PC-Seite zeigt den Proxy | `podsyncHeader.py:169-311` wirkt auf die Auswahl der sichtbaren Ansicht: neue `selectedModelRows()` bildet Proxy-Zeilen auf das Modell ab, alle sechs Befehle nutzen sie; beide Tabellen melden Auswahländerungen an `updateDeviceActions/updatePlaylistActions/updatePlaybackActions` |
| „Tags bearbeiten…" konnte die **falsche Datei** bearbeiten | Zeilennummer der Proxy-Ansicht wurde als Modellzeile benutzt | `localMusicBrowser.py:418-431` bearbeitet den gewählten Titel: die Zeile wird jetzt über den Proxy aufgelöst |
| Ansicht → „Auf diesem iPod" → **Podcasts** zeigte nur die Geräteseite | `openDeviceCategory()` fiel für Kategorie 1 in `default:` | `library_navigation.py:54-57` öffnet den Podcast-Browser; der Zweig ruft `openPodcasts(true)` + Podcast-Seite. Jeder Eintrag markiert außerdem die passende Seitenleisten-Zeile (`:75-76`, neues `Sidebar::markCategory` ohne Rückmeldung) |
| iPod-Menü und Seitenleiste waren gesperrt, solange ein PC-Ordner vorn stand | Freigabe hing an `deviceRootOf(snapshot_)` (der **angezeigten** Quelle) | `library_navigation.py:17-20/33-39` prüft `device_manager.device_path`, also das **gemountete** Gerät (`deviceRootOf(device_snapshot_)`). Die Zeilen sind jetzt klickbar und der Klick schaltet auf die Gerätebibliothek um |
| „Sync-Einstellungen…" war ohne Gerät bedienbar | Knopf blieb immer aktiv | `library_navigation.py:13` (`syncButton.setEnabled(has_device)`); neues `Sidebar::setSyncSettingsAvailable` folgt `updateDeviceActions` |
| „Bibliotheksübersicht" tat ohne Gerät nichts | `showCategory("Musik")` → `openDeviceCategory(0)` kehrt ohne Gerät zurück | `podsyncHeader.py:63` `navigate("Tracks")` zeigt die Titel der Quelle vorn: mit Gerät die iPod-Titel, sonst die PC-Bibliotheksseite |

Nebenbei: die Aktion „Kopieren" hat jetzt den Objektnamen `copySelection` (Tests greifen
sie ohne Menüpfad).

Abnahme: `ctest` 65/65 mit neuen Prüfungen — Suchfeld filtert nach Titel und lässt das
Geräte-Suchfeld unberührt; Kopieren und „Auswahl löschen…" arbeiten auf der
PC-Auswahl; „Auf diesem iPod" → Musik markiert die Zeile, → Podcasts öffnet die
Geräte-Abos; `ui-shots` ohne Befunde in de und en.

## 66. Podcast-Abos importieren (OPML und iTunes-XML)

Der Menüpunkt fehlte vollständig. Die Vorlage fügt ihn **oben** ins Datei-Menü ein
(`podsyncHeader.py:188-189`), liest die Datei ohne Schreibzugriff
(`podcasts/subscription_import.py`) und zeigt vor dem Abonnieren eine Vorschau
(`subscriptionImport.py:14-53`).

| Teil | Vorlage | Port |
|---|---|---|
| `feed_key` | `:28-36`: nur HTTP(S), Schema und Host klein, Pfad/Query in Originalschreibweise (private Tokens), Fragment weg, Steuerzeichen abgelehnt | `subscription_import.cpp::feed_key` |
| OPML | `:84-85`: `outline` mit `xmlUrl`, Titel aus `title`, sonst `text` | QXmlStreamReader, Attribut in beiden Schreibweisen |
| iTunes-XML | `:86-100`: `Tracks` → `dict` → `Podcast URL` / `Podcast Feed URL` / `Feed URL`, Titel aus `Album`, sonst `Name` | derselbe Durchlauf; die Track-ID-`key`-Elemente landen nicht im Elementstapel |
| Grenzen | `:18-19` 256 MiB, `:59-60` Entity/NUL, `:51-55` eindeutig je `feed_key`, erster Titel gewinnt | identisch |
| Vorschau | `subscriptionImport.py:36-52`: Tabelle Podcast / Feed-Adresse / Status, „Bereits abonniert" (`:73-80`), Schaltfläche „Ausgewählte Abos importieren" | `podcastImportDialog` mit `podcastImportTable` und `podcastImportStart` |
| Ablauf | bis zu vier parallele Fetches mit Status je Zeile (`:15`) | nacheinander, weil der Katalog **einen** Task fährt; `pollPodcasts()` hängt den nächsten an, zählt Erfolg/Fehler und bricht bei einem Fehler nicht ab |

**Grenze:** Der binäre ITL-Leser der Vorlage (`:111-173`) entschlüsselt den Rumpf mit
AES-ECB; der Krypto-Zugriff des Ports signiert nur Geräteblöcke
(`crypto_provider.hpp:60`, höchstens zwei 16-Byte-Blöcke). Eine `.itl`-Datei wird
deshalb mit dem Hinweis der Vorlage abgelehnt, die Mediathek in iTunes als XML zu
exportieren — nichts wird geraten.

Abnahme: `ctest` **66/66** (neuer Test `subscription-import`: `feed_key`-Normalisierung,
OPML mit Dublette und ungültiger Adresse, iTunes-XML mit `Podcast URL`/`Feed URL`/Nicht-
Podcast-Track, Entity-, Fremd-Wurzel-, kaputte XML- und ITL-Ablehnung). Fenster-Test:
der Eintrag steht an erster Stelle des Datei-Menüs. `ui-shots` ohne Befunde.

## 67. Übertragen auf den iPod: Rechtsklick und Ablegen

**Die Ursache.** `Window::startTransfer()` nahm das Ziel aus dem **angezeigten** Snapshot
(`deviceRoot()`). Auf der PC-Seite ist das kein Gerät, also brach jeder Transfer mit
„Kein Gerät geöffnet." ab — auch der Drop auf die Geräteseite und der Menüpunkt. Jetzt
kommt das Ziel aus `deviceRootOf(device_snapshot_)`, und `transfer_database_path_` zeigt
auf die **Gerätedatenbank** statt auf den PC-Index (der nach dem Transfer neu gelesen
wird).

**Rechtsklick (Vorlage).** Die Vorlage hat dafür eigene Wege, die der Port nicht hatte:

| Stelle | Vorlage | Port |
|---|---|---|
| Podcast-Baum (Seite) | `podcastTree.py:206-219`: Zeile unter dem Cursor wird gewählt, dann „Folgen laden", **„Auf den iPod"**, „Download entfernen…", „Abonnement entfernen…"; auf dem Gerät „Vom iPod entfernen…" | Kontextmenü auf `podcastPageTree`, setzt erst die Dock-Auswahl (`selectPodcastTreeRow`) und hängt die vorhandenen Aktionen ein |
| Podcast-Dock (Folgenliste) | `localPodcastBrowser.py:302-320`: dieselben Befehle | Kontextmenü auf `podcastEpisodes` |
| PC-Bibliothek | `localMusicBrowser.py:369-390`: Zeile unter dem Cursor, Playlist-Untermenü, „Tags bearbeiten…", „Vom PC entfernen…" | Menü mit `libraryEditTagsAction`, `libraryRemoveAction` (Index entfernen) und dem Zugang **„Auf den iPod übertragen…"** — derselbe `startTransfer()` wie Drop und Gerätemenü |

**Ablegen auf den iPod.** Die Vorlage nimmt den Drop am Fenster an und bestimmt die
Kategorie über die **Seitenleisten-Zeile unter dem Cursor** (`podcastDrag.py:11-18`), die
Zeile wird mit `podsyncDropActive` markiert (`:31-36`, Stil `window_layout.py:76-78`).
Der Port hängte den Drop bisher nur an den Sichtbereich der Gerätetabelle — die ist auf
der PC-Seite unsichtbar, also war der dokumentierte Weg unerreichbar. Jetzt ist die
**Seitenleiste** das Ziel: `Sidebar::setAcceptDrops(true)`, `Sidebar::setDropTarget()` markiert
genau eine Zeile, `Window::eventFilter` löst die Zeile unter dem Cursor auf und überträgt
als Musik/Podcast/Hörbuch. Der Filter wird erst am Ende des Konstruktors installiert —
vorher darf kein halb gebautes Fenster ein Ereignis sehen (ein Absturz aus diesem Grund
wurde dabei gefunden und behoben).

**Grenze:** Die Zeilen „Serien", „Filme", „Videos" nehmen keinen Drop an, weil
`ipod::MediaKind` (media_addition.hpp:8) nur Musik, Podcast und Hörbuch kennt; die
Vorlage hat einen Video-Typ. Das ist im Code als solches benannt.

Abnahme: `ctest` **66/66** — neu: Seitenleiste nimmt Drops an, `setDropTarget` markiert
genau eine Zeile und räumt wieder auf; Fenster-Test prüft die drei Kontextmenü-Aktionen
und `sidebar.acceptDrops()`. `ui-shots` ohne Befunde.

## 68. Aktualisieren aller Feeds: ein Lauf, ein Speichern, ein Listenaufbau

Gemeldet: Beim Aktualisieren der Abos ist die App „kurz vor dem Absturz“, sie wird immer
langsamer. Ursache war eine Abweichung von der Vorlage, die mit dem Port-Dokument (61 Abos,
23 259 Folgen mit Beschreibungen, ~29 MB) zur Last wurde:

| Schritt | Vorlage | Port (vorher) |
|---|---|---|
| Feeds holen | **ein** Worker läuft über alle Abos (`podcastBrowser.py:2612-2623`, `_refresh_all`) | eine Kette: ein Worker je Abo, vom Fenster nacheinander gestartet |
| Speichern | **ein** `store.update_feeds(...)` nach der Schleife (`:2623`) | `PodcastCatalog::refresh()` schrieb nach **jedem** Abo die komplette `subscriptions.json` (61 × 29 MB) |
| Listen | **ein** `_refresh_feed_list()` nach dem Lauf (`:2651`) | `refreshPodcastViews()` nach jedem Abo: Feed-Tabelle plus Baum mit 23 259 Zeilen, je zwei bis drei Kopien des 29-MB-Vektors |
| Status | **einer** für den Lauf (`:2600` „Refreshing {v0} feeds…“), Ergebnis aus `:2644-2666` | erfundene Fortschrittszeile „Feeds werden aktualisiert: n/61“ |

Jetzt wie die Vorlage:

- `PodcastCatalog::refresh_all()` (`podcast_catalog.cpp`): **ein** Worker, Schleife über alle
  Abos; ein fehlschlagender Feed bricht die anderen nicht ab (`:2620-2622`), am Ende **ein**
  `store(snapshot_feeds())` und ein Ergebnis `"<ok>/<gesamt>"` (`:2644-2666`). Ein während
  des Laufs entferntes Abo bleibt entfernt — die Zuordnung läuft über die `feed_url`, nicht
  über den Index.
- `Window::refreshAllPodcasts()` startet genau diesen Lauf und setzt **eine** Statuszeile
  (`podcastBrowser.py:2600`; leerer Katalog: „No subscriptions to refresh“, `:2596`).
  `pollPodcasts()` überschreibt sie während des Laufs nicht mehr mit „Feed wird geladen…“
  und baut Feed-Tabelle und Baum **einmal** am Ende (`:2651`).
- Der Status nach dem Lauf nennt die Zahl und die Ausfälle („Aktualisiert: 58; 3 Feeds
  konnten nicht aktualisiert werden“, Vorlage `:2644-2666`; kein Erfolg ⇒ „Podcasts konnten
  nicht aktualisiert werden“, `:2674`).
- `refreshPodcastViews()` kommt mit **einer** Kopie des Katalogs aus: der Snapshot geht in
  die Feed-Tabelle, wird per `std::move` an den Baum gegeben, und
  `applyPodcastFeedSelection(row, feeds)` nimmt denselben Snapshot statt den Katalog erneut
  zu fragen (vorher drei Kopien je Aufbau).
- Der Import-Lauf (`podcastImportStart` → `startNextPodcastImport`) speichert ebenfalls
  **einmal** am Ende (`suspend_store`/`flush_store`) und baut die Listen einmal; die
  Statuszeile je Adresse bleibt, weil `subscriptionImport.py:66-140` je Zeile meldet.
- Ein Klick auf eine Sendung baute vorher ebenfalls alles neu (`currentRowChanged` →
  `refreshPodcastViews()`), also bei jedem Klick eine Katalogkopie und ein Baum-Reset. Jetzt
  liest er nur die Folgen dieser Sendung — `applyPodcastFeedSelection()` fragt den Katalog
  über `feed(row)` statt `feeds()`, wie die Vorlage `_show_episodes(updated)` für die
  gewählte Sendung aufruft (`podcastBrowser.py:2654-2660`).

Grenze: `Escape` bricht einen Feed-Abruf nicht mitten im Netzwerk ab (`fetch_feed` bekommt
kein Stop-Token); der Lauf endet nach dem laufenden Abo. Das war vorher genauso — jetzt
kostet es einen statt 61 Speichervorgänge.

Abnahme: `ctest` **66/66** — neu im Katalog-Test: ein gesperrtes Speichern lässt die Datei
unverändert (Schreibzeit), das eine Speichern am Ende behält das Abo, `refresh_all()` meldet
`"1/1"` und behält das Abo. `ui-shots` ohne Befunde.

## 69. Podcast-Menüs: Einträge sind erreichbar und treffen die Zeile unter dem Cursor

Gemeldet: Rechtsklick auf einen Podcast öffnet „Auf den iPod“ und „Folgen laden“, aber
nichts lässt sich anklicken. Ursache war eine falsche Freigabe-Logik im Port:

| Stelle | Vorlage | Port (vorher) |
|---|---|---|
| Menü-Einträge | eigene Einträge je Menü mit eigenen Bedingungen (`podcastTree.py:206-219`, `localPodcastBrowser.py:304-320`) | die globalen `QAction`s des Podcast-Menüs, deren `enabled` aus der **Dock-Auswahl** kam (`updatePodcastActions`) |
| „Auf den iPod“ | hängt nur am offenen iPod: `setEnabled(bool(..._ipod_path))` (`podcastTree.py:211`, `localPodcastBrowser.py:315`) | zusätzlich `has_episode` — ein Rechtsklick auf eine **Sendung** war damit immer grau |
| „Folgen laden“ | `any(row._can_download)` der Zeilen unter dem Cursor (`:210`, `:314`) | `has_episode` der Dock-Auswahl |
| Auswahl | Sendezeile klappt zu **ihren** Folgen auf (`podcastTree.py:240-250 selected_rows`) | nur die Dock-Auswahl; bei gesetzter Folgenauswahl eines **anderen** Abos hätte der Befehl die falsche Folge getroffen |
| Gerät | `bool(_ipod_path)` | `deviceRoot()` — der **gezeigte** Snapshot; auf der PC-Podcastseite also `nullopt` ⇒ „Kein Gerät geöffnet“, obwohl ein iPod hängt |

Jetzt:

- Beide Menüs bauen **eigene** Einträge und schalten sie wie die Vorlage:
  „Folgen laden“ nur, wenn eine Zeile unter dem Cursor noch ladbar ist
  (`audio_url` gesetzt, Status `not_downloaded`, `podcastTree.py:210`); „Auf den iPod“ nur
  mit **montiertem** iPod (`deviceRootOf(device_snapshot_)`, `:211` / `localPodcastBrowser.py:315`).
  Das Abo-Ende bleibt die Dock-Aktion `podcast_remove_` (`:216-217`).
- Die Befehle arbeiten auf der Zeile unter dem Cursor: eine Folgenzeile für sich, eine
  Sendezeile für **alle** ihre Folgen (`podcastTree.py:240-250`). `sendPodcastToDevice()`
  ist nur noch der Dock-Weg (Knöpfe, Podcast-Menü) und sammelt seine Zeile genauso.
- „Folgen laden“ lädt eine Folge nach der anderen: `downloadPodcastRows()` füllt eine
  Warteschlange, `startNextPodcastDownload()` startet die nächste, sobald `pollPodcasts()`
  den Lauf sieht (Vorlage: `localPodcastBrowser.py:287-292` startet je ausgewählter Zeile
  einen Download). Wie beim Aktualisieren wird die Liste **einmal** am Ende neu gebaut.
- „Auf den iPod“ schickt alle heruntergeladenen Zeilen als **einen** Batch an
  `TransferController::start(root, sources)`; die Bestätigung nennt die Anzahl und die
  Titel. Der Wurzelpfad kommt vom montierten Gerät, `transfer_database_path_` aus dessen
  `source_path` — dieselbe Korrektur wie in `startTransfer()`.
- Ohne heruntergeladene Datei meldet der Befehl „Die Folgen sind noch nicht
  heruntergeladen.“ (Vorlage: „Selected episodes cannot be added yet“,
  `podcastBrowser.py:3028`) und ohne iPod „Kein iPod verbunden.“ (`:3014`).

**Grenze:** Die Vorlage legt nicht heruntergeladene Folgen in einen Sync-Plan und lädt sie
während der Synchronisierung (`podcastBrowser.py:3030-3033`: „pending episodes will
download during sync“); der Port überträgt, was bereits auf dem PC liegt. Diese Grenze ist
im Code benannt.

Abnahme: `ctest` **66/66**, `ui-shots` ohne Befunde. Die Menüzustände selbst sind nur von
Hand prüfbar (ein `QMenu::exec` blockiert den Testlauf); geprüft sind Bau, Fenster-Tests
und die Layout-Aufnahmen.

## 70. Podcast-Cover und ausgegraute Kategorien ohne Inhalt

**Cover.** Gemeldet: „Wo sind die Podcast-Bilder?“ Die Vorlage lädt das Sendungsbild beim
Abruf und legt es neben die Abo-Datei (`podcastBrowser.py:2618`
`store.cache_feed_artwork(refreshed)`, `podcasts/artwork.py:202-297`); der Port schrieb nur
die URL in die Abo-Daten, hatte keinen Cache — `artwork_path` blieb leer und die Zeile ohne
Bild (`podcastTree.py:188-194`).

Neu: `podcast_artwork.{hpp,cpp}` als Port von `artwork.py`:

- `cache_feed_artwork()`: ein vorhandenes lokales Bild bleibt (`:220-222`); sonst Kandidaten
  aus `artwork_url` (plus Fallbacks), Dateiname `artwork-cache/<sha256(feed_url|url)[:24]>.jpg`
  (`:248-251`), Download mit den Browser-Kopfzeilen der Vorlage (`:30-40`), Wandlung in ein
  iPod-freundliches JPEG (Alpha auf Weiß, höchstens 1400 px, Qualität 90, `:178-199`) und
  atomares Schreiben. Netz- oder Bildfehler lassen das Abo ohne Bild statt scheitern
  (`:272-294`).
- `resolve_podcast_artwork()` bildet relative Cache-Pfade auf das Podcast-Verzeichnis ab;
  absolute Altpfade bleiben unverändert (`:57-102`).
- Der Katalog ruft den Cache nach jedem Abruf auf (Abo, einzelner Refresh, „Alle Feeds
  aktualisieren“), wie die Vorlage nach ihrem Fetch. `PodcastCatalog::podcast_directory()`
  nennt das Verzeichnis: `<Bibliothek>/podcasts` (`local_store.py:35`) bzw.
  `iPod_Control/iOpenPodPodcasts` (`subscription_store.py:57`).
- `Window::podcastIcon()` löst den relativen Pfad gegen dieses Verzeichnis auf, statt ihn
  als absolute Datei zu öffnen.

Nachweis: neuer Test `podcast-artwork-cache` (JPEG-Wandlung samt 1400-px-Grenze, Dateiname
= `sha256[:24]`, relativer Pfad, Cache-Treffer ohne zweiten Netzaufruf, kein Bild ohne URL,
kein Fehler bei 404) und im Katalog-Test: das Abo bekommt `artwork-cache/<hash>.jpg`, die
Datei liegt unter `iPod_Control/iOpenPodPodcasts`, die Abo-Datei trägt den Pfad.

**Ausgegraute Kategorien.** Gewünscht: Serien/Filme/Videos — und jede andere leere Zeile —
sollen ausgegraut statt anklickbar sein, wenn weder iPod noch PC solche Titel haben. Die
Vorlage graut nur ohne offene Quelle (`sidebar.py:1165-1174` `btn.setEnabled(visible)`) und
blendet kategorisch nicht unterstützte Zeilen aus (`:1179-1212`); die Inhaltsregel ist
deshalb im Code als Wunsch benannt, nicht als Vorlagenzeile.

- `Window::sidebarCategoryMask()` zählt in einem Durchlauf je Quelle (montierter iPod,
  PC-Index), welche Art vorhanden ist. Die Playlist-Zeile zählt jede Nicht-Master-Playlist,
  die Podcast-Zeile zusätzlich einen gefüllten Abo-Katalog (die PC-Abos sind eine eigene
  Datei, `localCategoryReady`).
- `updateDeviceActions()` verbindet das mit der bisherigen Regel (Gerät geladen bzw.
  Podcasts) und ruft `Sidebar::setCategoryEnabled()`.
- Ein deaktiviertes Ziel bleibt für `Sidebar::selectCategory()` unbrauchbar und weicht wie
  die Vorlage auf die erste **sichtbare** Zeile aus (`sidebar.py:1145-1152` prüft nur
  `isHidden()`). Eine Prüfung auf „enabled“ schaltete während eines `busy_`-Ticks die Seite
  um — genau das hat der Fenster-Test `qt-viewer-state-and-models` gefunden, deshalb bleibt
  es bei der Vorlagenregel.

Abnahme: `ctest` **67/67** (neu `podcast-artwork-cache`), `ui-shots` ohne Befunde.

## 71. Suche: kein Text-Flackern mehr

Gemeldet: Beim Tippen in der Suche flackern alle Texte. Ursache: `Window::poll()` rief nach
**jeder** veröffentlichten Abfrage `retranslate()` — die Funktion, die alle Menüs, Knöpfe,
Seitenlabels, den Fenstertitel, die Gerätekarte und die Fotoseite setzt und über
`updateHeading()` zusätzlich `syncPodcasts()`/`reconcilePodcasts()` laufen lässt. Jeder
Tastendruck im Suchfeld (`search_` → 180-ms-Debounce → `submit` → neuer Trefferlauf) löste
damit einen kompletten Text- und Seitenaufbau aus: sichtbares Flackern, dazu ein
Katalog-Abgleich und ein Podcast-Baum-Neuaufbau je Zeichen. Die Vorlage filtert beim Tippen
nur ihr Gitter (`localMusicBrowser.py:212-220`, `MBGridView.setSearchFilter` :148-151);
ihre Texte setzt sie einmal beim Sprachwechsel. Das Suchfeld der PC-Seite
(`libraryFilter`) war nie betroffen — es filtert nur den Proxy.

Jetzt:

- `poll()` unterscheidet **Quelle** und **Filter**: ein anderer Snapshot (`new_source`)
  ⇒ `retranslate()` wie bisher; derselbe Snapshot (Suchtext, Sortierung, Kategorie)
  ⇒ nur `updateLibraryStatus()`, `updateHeadingText()` und `updateDeviceActions()`.
- `updateHeading()` ist zerlegt: der Text folgt dem Filter (`updateHeadingText()`), der
  Katalog-Abgleich und die Gerätebefehle gehören zur Quelle (`updateHeading()` =
  `syncPodcasts()` + `reconcilePodcasts()` + `updateDeviceActions()` + `updateHeadingText()`).

Nachweis: Der Fenster-Test zählt die `modelReset`-Signale des Podcast-Baums, während in
`librarySearch` getippt wird — es bleibt bei null. `ctest` **67/67**, `ui-shots` ohne
Befunde.

## 72. Wiedergabelisten: angelegte Playlists hatten keinen Ort

Gemeldet: „Neu > Playlist…“ und „Intelligente Playlist…“ scheinen zu fehlen. Sie fehlen
nicht — `newPlaylist`/`newSmartPlaylist` samt drei Vorlagen hängen unter Datei > Neu
(`podsyncHeader.py:38-40`), und beide schrieben korrekt in `playlists.sqlite3`. Aber danach
passierte sichtbar nichts: die Vorlage hat dafür ihre eigene Wiedergabelisten-Liste
(`localPlaylists.py:138-240`, `navigation.addWidget(self.list, 1)` :165), und genau die
fehlte im Port. Eine angelegte Playlist tauchte nirgends auf — nur der Statusbalken meldete
sie.

Neu auf der PC-Seite: die Navigationsspalte trägt jetzt eine Liste „Wiedergabelisten“
(`libraryPlaylistsHeader` + `libraryPlaylists`):

- gespeicherte Playlists, nach Titel sortiert (`:300-303`), mit Tooltip, der die Art nennt
  („Playlist“ / „Intelligente Playlist“, `:311-314`);
- ein Klick filtert die Titelliste auf die Mitglieder der Playlist (`local_paths`) — die
  Statuszeile zeigt dann „<Playlist> · n Titel“ (Vorschau der Vorlage, `:294-330`);
- Album-/Interpret-Auswahl und Playlist-Auswahl schließen sich aus (eine Vorschau zur
  Zeit), die Filterbedingung dafür ist eine Dateipfad-Menge im `LibraryProxy`;
- die Liste wird nach Anlegen (`createPlaylist`), Speichern (intelligente Playlist) und
  Löschen sofort erneuert — die Vorlage endet dort jeweils mit `refresh()`
  (`localPlaylists.py:372-377`, `:638-650`);
- ohne gespeicherte Playlists bleibt die Spalte verborgen, das bisherige Layout also
  unverändert (`updateLibraryNavigation`).

Grenze: Die Vorlage hat in diesem Bereich zusätzlich einen eigenen „Neu“-Knopf im Kopf der
Liste (`:183-191`); der Port legt über Datei > Neu an, deshalb steht dort nur die
Überschrift. Der Import fremder Playlist-Dateien (`.m3u`, `source_path`) bleibt außen vor.

Nachweis: Fenster-Test legt eine Playlist im Store an, veröffentlicht neu und prüft: die
Liste erscheint samt Tooltip, ein Klick filtert die Titelliste auf 0 Treffer (die Playlist
nennt eine nicht vorhandene Datei), das Abwählen stellt den vollen Bestand wieder her.
`ctest` **67/67**, `ui-shots` ohne Befunde.

## 73. Podcast-Folgen-Menü, Downloads-Liste, Download-Ordner, Podcast-Suche

Die Bestandsaufnahme (Punkte 1-5 der Liste) ist eingebaut:

**Folgen-Menü vollständig** (`podcastTree.py:207-215`, `localPodcastBrowser.py:313-320`).
`addPodcastEpisodeActions()` baut jetzt beide Menüs mit denselben Bedingungen wie die
Vorlage: „Wiedergeben“ (eine Zeile, nur mit Datei, `:208`), „Folgen laden“ (`_can_download`,
`:210`), „Auf den iPod“ (offener iPod, `:211`), „Download entfernen…“ (`_has_download`,
`:212`) und „Als gehört/ungehört markieren“ (`:214-215`).

- **Hörstatus schreibbar:** `PodcastCatalog::set_listened()` setzt `listened_override` und
  speichert (vorher lasen Model und Store den Wert nur).
- **Download entfernen:** `PodcastCatalog::remove_download()` löscht die Datei, leert
  `downloaded_path` und setzt den Status zurück; ein Geräteeintrag bleibt (`:212`).
- **Wiedergabe:** `playPodcastEpisode()` startet die Datei über denselben `LocalPlayer` wie
  die Bibliotheksliste (Journal/Position inklusive).
- Mehrere Zeilen (Sendezeile) laufen als **Kette** durch die eine Katalogaufgabe; die
  Statuszeile nennt „Download entfernt.“ / „Als gehört markiert.“ statt „Fertig: …“.

## 74. Dialog der Intelligenten Playlist: klare Form, Einstellungen überleben den Neustart, Abos und Downloads schreiben wieder

**Intelligente Playlist wie in den Vorlagen** (`playlistEditor.py:1267-1284`, `:1362-1413`,
`:440-956`). Der Dialog zeigt jetzt die Zeilenform der Beispiele: „Name:“ beschriftet,
darunter `[Einschränkung ☑] [alle (UND) ▾] für die folgenden Kriterien:`, dann die
Kriterienliste, darunter `[Manuell ☐ 25] [Optionen ▾] sortiert nach [Zufällig ▾]`, darunter
die beiden Schalter **untereinander** („Nur markierte Objekte einschränken“, „Automatisch
aktualisieren“), unten `?` neben OK/Abbrechen. Jede Kriterienzeile trägt `+` (fügt das nächste
Kriterium direkt darunter ein, `add_rule_after`) und `−` (entfernt sie; die letzte Zeile einer
Gruppe bleibt, sonst wählte ein leeres Regelset jeden Titel). Der UND/ODER-Kasten der
Wurzelgruppe sitzt in der „Einschränkung“-Zeile statt in einer eigenen Kopfzeile; verschachtelte
Gruppen behalten „Entspricht … der folgenden Regeln:“. „Einschränkung“ aus sperrt den ganzen
Regelbereich (`sync_rules_state()`), „Manuell“ aus sperrt Zahl und Einheit
(`sync_limit_state()`, `playlistEditor.py:1369 _on_limit_toggled`). `?` erklärt den Dialog
statt tot zu sein.

**Musikordner und Einstellungen überleben den Neustart** (`settings_persistence.py:53-66`,
`infrastructure/local_index.py:69-74`). Drei Ursachen: `SettingsStore::save()` lud beim ersten
Schreiben das Dokument und warf dabei jede Änderung weg, die vor dem ersten `load()` gesetzt
wurde (genau der Fall „Musikordner festlegen“); das Fenster rief `load()` nie auf, also startete
jede Sitzung mit leerem Dokument; und der Medienindex der konfigurierten Ordner wurde beim
Start nicht wieder geöffnet. `save()` löst jetzt nur noch die Pfade auf und legt ungespeicherte
Werte über die geladenen (`resolve_paths()` getrennt von `load()`), `Window::Window()` lädt
`settings.json` vor dem Aufbau und öffnet `media-index.sqlite3` erneut, wenn `media_folders`
Einträge hat. Nachweis: neuer Test in `settings-store-test` (Ordner vor dem ersten `load()`
setzen, speichern, neu laden, Eintrag vorhanden); `settings.json` enthält den gewählten Ordner.

**Gemerkte PC-Sammlung (Nachtrag).** Ein PC-Index hält je Ordnerkonfiguration einen
Snapshot. Der Start übergab bisher keinen Schlüssel; bei zwei Scans fragte die App
deshalb *bei jedem Start* „PC-Sammlung auswählen“, und ein Abbruch ließ den gemerkten
Musikordner leer. Jetzt merkt sich `settings.json` in `podsync_host_collection` die
zuletzt geöffnete Sammlung; ohne Eintrag wird der Schlüssel aus dem ersten
`media_folders`-Eintrag berechnet. Ein veralteter Schlüssel wird verworfen und ohne
Schlüssel erneut gelesen. „Ordner zur Mediathek hinzufügen…“ trägt den Ordner
ebenfalls in `media_folders` ein, und der Ordnerdialog startet im gespeicherten
Verzeichnis. Nachweis: `settings-store-tests` (Schlüssel-Rundlauf), `qt-window-tests`
(der geöffnete Index schreibt den Schlüssel); mit einer Kopie der echten Daten öffnet
`ui-shots` beim ersten und beim zweiten Start „12 Titel“.

**Podcast-Abos werden wieder geschrieben** (`local_store.py:240`).
`save_local_subscriptions()` las das Zieldokument bedingungslos; `read_document()` scheitert an
einer fehlenden Datei, also warf der allererste Speichervorgang und es entstand nie eine
`subscriptions.json` (der Artwork-Cache daneben bewies, dass der Feed geholt wurde). Gelesen
wird jetzt nur, wenn die Datei existiert; die unbekannten Schlüssel des Vorlagendokuments
(`download_directory`, `download_roots`, `imported_devices`) wandern weiterhin unverändert mit.
Nachweis: neuer Test in `podcast-store-tests` (erster Speichervorgang in leerem Verzeichnis
erzeugt die Datei mit dem Feed).

**Downloads brechen nicht mehr an der Gesamtfrist ab** (`resumable_download.py: timeout=(15,
30)`). Die eine 30-s-Marke lief bisher über die gesamte Übertragung, echte Folgen waren damit
nicht ladbar. Jetzt gilt die Verbindungsfrist nur für den Handshake; `metaDataChanged` und jedes
`readyRead` starten die Lese-Frist neu, nur Stille ist ein Abbruch.

Nachweis: `ctest` **67/67**; `ninja` baut sauber.

**„Downloads…“ und „Download-Ordner“** (`podsyncHeader.py:196-197`): zwei neue Menüpunkte im
Podcast-Menü. `showPodcastDownloads()` öffnet die Liste aller geladenen Folgen (Sendung,
Folge, Größe) mit „Download entfernen…“; die Tabelle wird nach jeder Entfernung neu
gefüllt. `openPodcastDownloadFolder()` öffnet das Download-Verzeichnis
(`local_store.py:39`, auf dem iPod `iPod_Control/iOpenPodPodcasts`).

**Podcast-Suche** (`podsyncHeader.py:187` → `podcastBrowser.py:2539-2546` →
`podcastSearchDialog.py`, `podcasts/itunes_search.py`): „Podcast abonnieren…“ öffnet jetzt
den Suchdialog der Vorlage — Eingabefeld, Trefferliste (Podcast, Anbieter, Adresse),
„Abonnieren“, dazu die alte Adresszeile als direkter Weg. Gesucht wird im Worker über die
iTunes-Search-API (`podcast_search.{hpp,cpp}`: `media=podcast`, `entity=podcast`, Limit auf
200 begrenzt, Einträge ohne `feedUrl` verworfen, 600-px-Cover bevorzugt — `models.py:275-278`).
Das Abo übernimmt die Cover-URL des Treffers als Fallback
(`PodcastCatalog::subscribe(url, artwork_url)`, `podcastSearchDialog.py:53`).

**„Neu…“ im Kopf der Wiedergabelisten** (`localPlaylists.py:183-191`) — der Knopf neben der
Überschrift legt eine Playlist an. Die Überschrift heißt im 200-px-Bereich „Listen“, der
volle Text steht im Tooltip (`ui-shots` meldete den abgeschnittenen Kopf).

Nachweis: `ctest` **67/67** — neu im Katalog-Test: `set_listened` speichert den Hörstatus
(auch in der Datei), `remove_download` löscht die Datei und setzt den Status zurück, der
erneute Download stellt beides wieder her; im Fenster-Test: die beiden Menüpunkte und die
Wiedergabelisten-Zeile existieren. `ui-shots` ohne Befunde.







## 75. Leere Kategorien unter „Auf diesem PC“: der Inhaltsbereich nennt die fehlende Quelle und bietet ihre Aktion

Bisher war eine leere Kategorie eine leere Tabelle und ohne PC-Index sogar eine
ausgegraute Zeile ohne Weg hinein. Jetzt zeigt die Bibliotheksseite einen Leerzustand
(`libraryEmpty`, `updateLibraryEmptyState()`), der die Kategorie nennt und genau die
Aktionen anbietet, die sie füllen:

- **Musik**: „Musikordner hinzufügen…“ (`chooseMusicFolders`), „Dateien hinzufügen…“,
  „Ordner hinzufügen…“.
- **Podcasts**: „Podcast abonnieren…“ und „Podcast-Abos aus Datei wiederherstellen…“
  (`importPodcastSubscriptions`, liest OPML und die XML-Version einer iTunes-Mediathek).
- **Hörbücher, Serien, Filme, Videos**: „Dateien hinzufügen…“ und „Ordner hinzufügen…“
  (der Index ordnet .m4b bzw. die Videodateien der Kategorie zu).
- **Playlists**: „Playlist erstellen…“ und „Intelligente Playlist erstellen…“. „Playlists“
  hat keinen Mediascan: der Klick öffnet die erste gespeicherte Playlist, ohne
  gespeicherte Playlist erscheint der Leerzustand auch dann, wenn noch die Liste der
  vorigen Kategorie im Modell steht.
- Eine Kategorie **mit** Titeln, die nur der Filter (Suche, Album/Künstler, Playlist)
  ausblendet, bietet „Alle Titel anzeigen“ (`resetLibraryFilter`) statt Dateien.

`localCategoryReady()` verlangt für die PC-Zeilen keinen offenen Index mehr (nur der
Podcast-Katalog hängt an `podcasts_->opened()`); die Seite erklärt dann „Es ist noch
kein PC-Index geöffnet.“ und bietet die Aktionen an. `Window::library_category_` merkt
sich die Kategorie auch ohne Index, `activateSource()` und `poll()` halten sie mit dem
veröffentlichten Filter synchron. Die Podcast-Seite zeigt ohne Abos denselben
Leerzustand (`podcastEmpty`) mit „Podcast abonnieren…“ und dem Datei-Import.

**Wo ist der Feed-Import?** Er liegt in `Datei → Podcast-Abos importieren…`
(`podsyncHeader.py:188`, `subscription_import.py:39-107`) und liest OPML (`xmlUrl`)
sowie den `Tracks`-Block einer iTunes-XML (`Podcast URL`, `Podcast Feed URL`,
`Feed URL`). Die **binäre** `iTunes Library.itl` ist kein XML und wird nicht gelesen;
der Dialog nennt jetzt bei einer `.itl`-Datei den Weg über „Datei > Mediathek >
Bibliothek exportieren…“ statt nur den XML-Parserfehler.

Nachweis: `qt-window-tests` prüft den Leerzustand ohne Index (Musik- und
Playlist-Aktionen), die leere Video-Kategorie nach dem Öffnen des Index
(„Dateien“/„Ordner“, kein Musikordner-Knopf) und den leeren Podcast-Leerzustand;
`ctest` **67/67**, `ui-shots` ohne Befund (die Aktionsknöpfe stehen untereinander
und mittig, damit keine lange Beschriftung abgeschnitten wird).
## 76. Funktionen und Optionen des Python-Originals: Bestandsaufnahme und was jetzt drin ist

Vergleich der Vorlage (`native/src/iopenpod/...`) mit dem C++-Port (`cpp/...`) für die
sichtbaren Funktionen und Schalter. Die Vorlage hat 218 Module; die Liste unten trennt
„jetzt umgesetzt“ von „weiter offen“ und nennt für jede Lücke die Referenzstelle.

### 76.1 Neu umgesetzt

**„Schnell-Buttons in Zeilen“** (`podsyncHeader.py:78-82`, `podcastBrowser.py:676-678`,
settings key `podsync_quick_actions`). Der checkbare Eintrag im Ansicht-Menü
(`viewQuickActions`) und die Zeile `settingsQuickActions` der Einstellungsseite sind ein
Schalter; `PodcastRowDelegate::quick_actions` blendet den Play/Download-Knopf der Karte
aus, „mehr“/„weniger“ bleibt. Der Port startet mit „an“, weil seine Karte den Knopf von
Anfang an trug; die Vorlage defaultet auf „aus“. Der alte Fenstertest, der den Eintrag
als „tote Attrappe“ ablehnte, prüft jetzt den echten Schalter.

**„Artwork in der Titelliste“** (`settings_schema.py:254`, `MBListView.py:634-649`,
`show_art_in_tracklist`). Der Store kannte den Wert schon, aber es gab keinen Schalter;
jetzt Zeile `settingsShowArt` mit sofortiger Wirkung über `TrackModel::setArtwork()`
und neu angewendeten Spaltenbreiten (`applyColumnLayout()`).

**Backup-Ordner** (`settings_schema.py:216`, `settingsPage.py:1408-1410`, `backup_dir`).
Zeile `settingsBackupDir` mit „Wählen…“ (`settingsBackupBrowse`); `Window::backupDirectory()`
liefert den eingestellten Ordner, sonst `<Daten>/backups`. Der Backup-Dialog nennt den
Pfad (`backupFolder`) und legt neue Sicherungen dort an.

**Snapshots je Gerät** (`settings_schema.py:282`, `settingsPage.py:1419-1421`,
`max_backups`, 1–10, Standard 5). Nach jeder neuen Sicherung räumt
`Window::pruneDeviceBackups()` die ältesten Snapshots desselben Geräts über dem Limit auf.

**Fenstergröße** (`settings_schema.py:271-272`, `window_width`/`window_height`). Das
Fenster öffnet mit der gespeicherten Größe (Standard 1280×720) und `closeEvent()` schreibt
sie zurück; ein maximiertes Fenster speichert seine Normalgröße.

Nachweis: `settings-store-tests` (Defaultwerte, Rundlauf, Klemmung von `max_backups` auf
1–10, Fenstergröße), `qt-window-tests` (Schalter, gespeicherte Schlüssel, Delegat folgt
dem Schalter, Fenstergröße beim Schließen), `ctest` **67/67**, `ui-shots` ohne Befund
(die Prüfung deckt jetzt auch `QCheckBox`-Beschriftungen ab).

### 76.2 Weiter offen

**Menü und Einstellungen**
- `backup_before_sync` / `backup_before_sync_mode` (`settings_schema.py:277-278`): kein
  „vor dem Sync sichern“-Schritt im Port.
- `backup_reminder_enabled`, `infrastructure/backup_reminders.py`,
  `gui/widgets/backupReminder.py`: keine Erinnerungsleiste (50-Tage-Uhr je Gerät).
- Pro-Gerät-Einstellungen (`settingsPage.py:994-1001`: „Allgemeine Einstellungen
  verwenden“, „iPod-Einstellungen zurücksetzen“): der Port schreibt nur die Geräte-Prefs
  (`device_prefs.cpp`), nicht eine Einstellungsseite je iPod.
- `splitter_sizes`, `player_position`, `podsync_player_layout_version`
  (`settings_schema.py:268-273`): keine gespeicherten Splitter-/Player-Geometrien.
- `normalize_tags_after_sync`, `rockbox_metadata_support` (`settings_schema.py:280-281`).

**Darstellung**
- `high_contrast`, `light_theme`, `dark_theme`, `accent_color`, `font_scale`
  (`settings_schema.py:263-267`): das Blatt ist fest (`design.hpp`); der Port schaltet nur
  System/Hell/Dunkel über Qt, nicht Paletten oder Akzentfarbe.
- `rounded_artwork`, `sharpen_artwork`, `grid_item_size` (`settings_schema.py:255-257`).

**Medien-Pipeline (braucht ffmpeg/fpcalc; bewusst nicht portiert)**
- `ffmpeg_path`, `fpcalc_path`, `transcode_cache_dir`, `max_cache_size_gb`
  (`settings_schema.py:213-214`, `:226-227`; `settingsPage.py:1320-1360`).
- Encoder-Optionen `lossy_encoder`, `lossy_quality`, `bitrate_mode`,
  `music_lossy_cbr_bitrate`, `vbr_level`, `spoken_lossy_cbr_bitrate`, `aac_cutoff`,
  `aac_tns`, `aac_pns`, `aac_ms_stereo`, `aac_intensity_stereo`, `fdk_afterburner`,
  `video_crf`, `video_preset`, `prefer_lossy`, `always_encode_lossy`,
  `convert_wav_to_alac`, `normalize_sample_rate`, `mono_for_spoken`,
  `smart_quality_by_type` (`settings_schema.py:229-250`).
- `sync_workers`, `device_write_workers` (`settings_schema.py:246-247`).
- `compute_sound_check` (akustischer Fingerabdruck), `write_back_to_pc`,
  `rating_conflict_strategy`, `rotate_tall_photos_for_device`, `fit_photo_thumbnails`
  (`settings_schema.py:220-224`).

**Dialoge und Gerätefunktionen**
- `gui/widgets/artworkUnifier.py`: „Artwork vereinheitlichen“ fehlt.
- `gui/widgets/itunesdbForensics.py`: interaktive iTunesDB-Analyse; der Port hat nur die
  Geräteprüfung (`device_integrity.cpp`).
- `gui/widgets/databaseStorageInspectionDialog.py` / `databaseStorageBrowser.py`: der Port
  zeigt einen Bericht (`storage_breakdown`/`storage_report`), keinen navigierbaren
  Speicher-Browser.
- `gui/widgets/devicePicker.py` (28 kB): der Port scannt Geräte (`device_scan.cpp`) ohne
  Gerätekarten und Diagnose.
- `gui/widgets/selectiveSyncBrowser.py` (163 kB): der Port wählt Dateien über einen
  Dateidialog (`chooseManualTransfer`).
- `gui/widgets/syncReview.py` (217 kB) und `backupBrowser.py` (100 kB): Sync-Seite und
  Backup-Liste sind schlanke Nachbauten.
- `gui/widgets/musicPlayer.py` (45 kB) gegen `local_player.cpp`: keine Warteschlange und
  keine Player-Oberfläche im Port.
- `gui/widgets/aboutPodSync.py`: Reiter „Projekt/Komponenten/Lizenzen“ statt des
  About-Textes des Ports.


## 77. „Podcast-Abos anzeigen“ war eine Erfindung des Ports

Der Eintrag `Datei → Podcasts → Podcast-Abos anzeigen` (checkbar, `podcastShow`) öffnete
unten ein `QDockWidget` mit einer zweiten Feed-/Folgenliste. Die Vorlage hat diesen
Eintrag nicht: `podsyncHeader.py:184-197` (`connect_podcast_menu`) beginnt das
Podcast-Untermenü mit „Podcast abonnieren…“ und arbeitet sonst auf der Podcast-Seite
(`musicBrowser.stack`-Index 2). Der Port hatte den Dock als Datenhalter für die
Feed-/Folgenmodelle und ihre Befehle gebaut und ihn zusätzlich als Fenster angeboten —
dadurch „poppte“ beim Umschalten eine doppelte Oberfläche über der Liste auf.

Der Eintrag ist entfernt (`podcast_show_` samt Text, Aktivierung und
Sichtbarkeits-Synchronisierung), der Dock bleibt als rein interner Datenhalter dauerhaft
verborgen (`openPodcasts()` blendet ihn am Ende aus). Die Podcast-Seite ist die einzige
sichtbare Podcast-Oberfläche; der Leerzustand, die Suche und der Datei-Import liegen dort.

Nachweis: `qt-window-tests` prüft, dass das Podcast-Untermenü mit „Podcast abonnieren…“
beginnt und kein `podcastShow` mehr existiert; der Dock bleibt weiterhin vorhanden und
unsichtbar (`podcastDock`), `ctest` **67/67**, `ui-shots` ohne Befund und ohne Eintrag im
Dump.

## 78. „Cannot keep the previous podcast subscriptions file: file exists“ — jeder zweite Speichervorgang brach ab

`save_local_subscriptions()` legte die angenommene Abo-Datei als
`subscriptions.previous.json` ab (`podcasts/local_store.py:194-204`), und zwar mit
`std::filesystem::copy_file(target, previous, overwrite_existing)`. Sobald die
Sicherung aus dem ersten Lauf existierte, meldeten manche Dateisysteme trotz
`overwrite_existing` `file_exists`; die Ausnahme brach den **kompletten**
Speichervorgang ab, und die Oberfläche zeigte den englischen Text im Podcast-Status
(im alten Build zusätzlich im „Podcast-Abos anzeigen“-Dock, das den unteren Teil des
Inhaltsbereichs einnahm — siehe §77).

Jetzt liest der Store die angenommene Datei einmal als Text (`read_text()`), prüft sie
wie bisher (`document_of()`, eine kaputte Datei wird vor jedem Schreiben abgelehnt) und
schreibt die Sicherung **byte-gleich** über denselben atomaren Weg wie die Hauptdatei
(`write_bytes()`: Temp-Datei + Rename mit Remove-Rückfall). Damit ist das Überschreiben
einer vorhandenen `subscriptions.previous.json` normal, und der Ablauf entspricht der
Vorlage, die die Sicherung ebenfalls durch ihren atomaren Schreiber schickt.

Nachweis: `podcast-store-tests` speichert zweimal hintereinander und prüft, dass der
zweite Lauf die Datei ersetzt, die Sicherung existiert und die Liste den neuen Stand
hat; die bestehenden Prüfungen (kaputte Datei wird nicht überschrieben) laufen weiter.
`ctest` **67/67**, `ui-shots` ohne Befund.

## 79. Podcast-Ansicht: die linke Leiste wird zur Abo-Liste, Folgen in Seiten, „Neueste Podcasts“ mit Zeitraum

Die Vorlage zeigt Podcasts in zwei Spalten: links die Liste der Abos mit
„↩ Bibliotheksübersicht“ (`localPodcastBrowser.py`, `podsyncHeader.py:66-71`), rechts die
Folgen. Der Port ließ links die sieben Kategorien stehen und zeigte rechts alle Sendungen
als Baum.

Neu umgesetzt:

- **Zwei Gesichter der linken Leiste** (`libraryPaneStack`): Seite 0 sind die Kategorien
  „Auf diesem PC“, Seite 1 die Abo-Liste `libraryPodcastShows` mit eigenem Delegat (Cover,
  Titel, Autor, Folgenzahl je Zeile) und dem Zurück-Knopf `libraryPodcastBack`
  („↩ Übersicht“, Tooltip „Bibliotheksübersicht“; der volle Text wäre in den 248 px
  abgeschnitten worden).
- **„Auf diesem PC → Podcasts“** (`openLibraryCategory(1)`) schaltet die Leiste um, öffnet
  die Podcast-Seite und wählt das **erste Abo**; der Zurück-Knopf stellt die Kategorien
  wieder her und öffnet die Bibliotheksübersicht. Schließen der Datenbank setzt die Leiste
  ebenfalls zurück.
- **Eine Auswahl zeigt eine Sendung**: `PodcastTreeModel::showOnly(feed)` lässt nur dieses
  Abo als Wurzelzeile stehen (aufgeklappt). Die Folgen kommen in **Seiten von 50**
  (`episodeLimit`, `fetched_` zählt statt eines Ja/Nein), „Mehr laden“ holt die nächste
  Seite, „Alle Folgen laden“ (`fetchAll`) den Rest; beide Knöpfe erscheinen nur, solange
  Zeilen übrig sind. Die gewählte Zeile spiegelt sich in die Dock-Tabellen, damit
  Download/Senden/Entfernen unverändert greifen.
- **„Podcastreihen“ / „Neueste Podcasts“** existieren als Knöpfe **auf der Seite** (zweite
  Werkzeugzeile, weil eine einzige Zeile die langen Beschriftungen abschneidet) und weiter
  im Ansicht-Menü; `setPodcastPresentation` hält Knöpfe, Menüeinträge und Baum zusammen.
  „Neueste Podcasts“ listet alle Folgen chronologisch und bietet `podcastLatestRange` mit
  **7, 14, 90, 365 Tagen, „Alle Folgen“ und „…“ (eigene Tageszahl)**; der Filter läuft in
  `PodcastTreeModel::latestDays`.
- Die Seiten-Podcast-Leiste nach §77 bleibt interner Datenhalter; die Abo-Liste liest
  dasselbe Modell und füllt sich bei jedem Katalog-Refresh (`refreshPodcastViews`).

Nachweis: `podcast-tree-tests` (showOnly, Seitengröße mit „mehr“, `fetchAll`, Zeitraum),
`qt-window-tests` (Leistenwechsel, Zurück-Knopf, Modusknöpfe samt Ansicht-Menü,
Zeitraumfeld), `ctest` **67/67**, `ui-shots` ohne Befund.

## 80. Der Podcast-Knopf der rechten Leiste gehört zum iPod — ohne Gerät ist er grau

Befund am laufenden Programm: ohne gemounteten iPod war „Podcasts“ in der rechten Leiste
**klickbar** und zeigte danach das Abo **dieses PCs**. Richtig ist: die sieben Zeilen aus
`sidebar.py:1062` gehören zum Gerät (`library_navigation.py:17-20`), also sind sie ohne
Gerät grau; die Abos dieses PCs sind die Zeile „Podcasts“ der **linken** Leiste
(`podsyncHeader.py:70`).

Zwei Ursachen, die zweite war der eigentliche Grund für die Ausnahme:

- `updateDeviceActions` machte für die Podcast-Zeile eine Ausnahme
  (`(device_loaded || index == podcast) && has_content`) und `sidebarCategoryMask` zählte
  die PC-Abos als Geräteinhalt. Damit war die Zeile ohne Gerät aktiv und
  `showCategory(kSidebarPodcastCategory)` fiel in `openPodcasts(true)` auf den PC-Katalog
  zurück.
- **`Sidebar::setCategoryEnabled` hob die Auswahl um**: wurde eine Zeile grau, rief es
  `selectCategory(zeile)`, das auf die erste sichtbare Zeile zurückfiel und `category_changed`
  feuerte — der Seitenwechsel folgte. Weil `device_present` auch `!busy_` verlangt, graute
  `updateDeviceActions` die Zeilen für einen Augenblick (z. B. direkt nach dem Öffnen einer
  Gerätekategorie über das Ansicht-Menü); die Auswahl sprang auf „Musik“ und die Seite auf
  die Geräteansicht. Die Podcast-Ausnahme oben hat diesen Sprung nur übertüncht, solange die
  Zeile aktiv blieb.
  Die Vorlage kennt das nicht: `sidebar.py:1216-1240` weist nur den **Klick** auf eine graue
  Zeile ab, und `_ensure_selected_category_visible` (`sidebar.py:1154-1158`) räumt nur
  **versteckte** Zeilen um. `setCategoryEnabled` graut jetzt nur noch.

Neu:

- Alle sieben Zeilen verlangen ein **geladenes Gerät**; „Podcasts“ ist mit Gerät auch ohne
  Abo klickbar, weil die Seite „Abo hinzufügen…“ anbietet (kein toter Weg).
- `sidebarCategoryMask` zählt die PC-Abos nicht mehr — sie sind keine Gerätekategorie.
- `showCategory(kSidebarPodcastCategory)` ohne Geräte-Snapshot tut nichts (Gürtel und
  Hosenträger; die Zeile ist ohnehin grau).
- Die linke Zeile „Podcasts“ (`libraryLocal1`) bleibt der Weg zum PC-Katalog, auch ohne
  Index (`localCategoryReady`).

Nachweis: `qt-window-tests` (graue iPod-Zeile ohne Gerät, PC-Zeile öffnet die Podcast-Seite,
Gerätezeile öffnet nach dem Öffnen der Datenbank den Gerätekatalog, Seiten-/Kategorie-Erhalt
über einen Sprachwechsel), `sidebar-tests` (Grauen verschiebt die Auswahl nicht, ein Klick
auf die graue Zeile fällt auf die erste sichtbare zurück), `ctest` **67/67**.

## 81. „Alle Datenbanken schließen“ war eine Erfindung — „Datei“ entspricht wieder der Vorlage

Befund am laufenden Programm: im Menü „Datei“ stand zwischen „Lokale Mediathek sichern /
übernehmen…“ und „Beenden“ ein Eintrag **„Alle Datenbanken schließen“** (Strg+W). Er war
nirgends erklärt und hinterließ ein leeres Fenster.

Die Vorlage kennt weder ihn noch ein Gegenstück: `podsyncHeader.py:36-48` füllt „Datei“ mit
„Neu ▸“, „Podcasts ▸“, „Dateien zur Mediathek hinzufügen…“, „Ordner zur Mediathek
hinzufügen…“, „Musikordner festlegen…“, „Lokale Mediathek sichern / übernehmen…“ und
„Beenden“; „Podcast-Abos importieren…“ wird zur Laufzeit oben eingefügt
(`podsyncHeader.py:188-189`, ohne eigenen Trenner). Die Vorlage verwaltet eben eine
Mediathek und erkennt den angesteckten iPod selbst — sie öffnet und schließt nichts.

Der Eintrag war eine Krücke des Ports (wie §77): er brach den Reader ab, verwarf **beide**
Datenstände (iPod und PC-Index), leerte Titelbaum, Podcast-Katalog und iPod-Karte
(`clearDeviceInfo`) und graute sich selbst aus. Dieselbe Rücksetzung braucht aber genau
eine Stelle im Code: nach einem Auswurf ist der Pfad der offenen Sammlung weg.

Neu:

- Der Menüeintrag **fehlt**; Strg+W ist frei (die Vorlage belegt es nicht).
- Der Rumpf lebt als `Window::closeDatabases()` weiter und wird nur noch von
  `ejectDevice()` gerufen (vorher: `if (close_->isEnabled()) close_->trigger();`). Der
  Zustand „etwas ist offen“ hängt damit nicht mehr an einem Knopf-`enabled`.
- Die beiden port-eigenen Öffnen-Einträge („Datenbank öffnen…“, Strg+O, und
  „PC-Mediathekindex öffnen…“, Strg+Shift+O) sitzen jetzt im Untermenü **„Mediathek“**
  (`libraryMenu`) am Kopf der Mediathek-Gruppe, direkt vor „Dateien zur Mediathek
  hinzufügen…“. Damit bleibt „Datei“ in der Form der Vorlage; die Krücke ist an einer
  Stelle sichtbar und beschriftet. Titel folgt der Sprache (`Mediathek`/`Library`,
  `retranslate`).
- Der Trenner nach „Podcast-Abos importieren…“ ist weg — die Vorlage fügt den Eintrag
  ohne Trenner über „Neu ▸“ ein (`podsyncHeader.py:189`).

Nachweis: `qt-window-tests` (Untermenü `libraryMenu` mit genau den beiden Öffnen-Aktionen
in Reihenfolge, englischer Titel, kein Datei-Eintrag mit „schließen“/„Close“),
`ctest` **67/67**, `ui-shots` mit `libraryMenu` im Dump und „Befunde (0)“.

## 82. Die Menüleiste folgt iTunes: „Podcast“ als eigenes Menü, „Mediathek ▸“ und „Geräte ▸“ unter „Datei“

Vorgabe: die Menüleiste oben soll sich an iTunes orientieren (die Vorlage ist ein iTunes-Nachbau),
Einträge ohne Gegenstück im Port bleiben weg. Bisher standen nur sechs Menüs in der Reihenfolge
der Vorlage (`podsyncHeader.py:36-133`): Datei, Bearbeiten, Ansicht, Steuerung, iPod, Hilfe,
und die Podcast-Befehle hingen als Untermenü unter „Datei“.

Neu ist die Leiste **Datei · Bearbeiten · Podcast · Anzeige · Steuerung · iPod · Hilfe**:

- **Podcast** ist ein eigenes Menü (iTunes hat dort die Folgen-Befehle). Es übernimmt die
  Einträge des bisherigen „Datei ▸ Podcasts ▸“ (`podcastMenu`, `podsyncHeader.py:184-197`):
  „Podcast-Abos importieren…“, „Alle Feeds aktualisieren“ (F5), „Ausgewählte Folgen laden“,
  „Downloads…“, „Download-Ordner“, „Folge auf den iPod übertragen…“, „Ausgewählte Abonnements
  beenden…“, „Ablage anwenden…“ — und, aus „Ansicht“ hierher verschoben, das Untermenü
  **„Podcastdarstellung ▸“** (Podcastreihen, Neueste Podcasts, Nur ungespielte Folgen, Zähler
  bei Podcastreihen ▸). „Podcast abonnieren…“ bleibt wie bei iTunes in „Datei“ (Strg+U).
- **Anzeige** (bisher „Ansicht“, wie iTunes' deutsches Menü): Mediathekübersicht, „Auf diesem
  PC ▸“, „Auf diesem iPod ▸“, „Schnell-Buttons in Zeilen“, Erscheinungsbild ▸, Sprache.
- **Datei** in iTunes-Reihenfolge: **Neu ▸** (Playlist…, Intelligente Playlist…, Vorlage ▸),
  ───, „Dateien zur Mediathek hinzufügen…“, „Ordner zur Mediathek hinzufügen…“, ───,
  **Mediathek ▸** (Musikordner festlegen…, Lokale Mediathek sichern / übernehmen…, ───,
  Datenbank öffnen… (Strg+O), PC-Mediathekindex öffnen… (Strg+Umschalt+O)), **Geräte ▸**
  (Sync-Einstellungen und Vorschau…, Geräte-Backups…), ───, „Podcast abonnieren…“ (Strg+U),
  ───, „Beenden“.
- **Bearbeiten**, **Steuerung**, **iPod** und **Hilfe** bleiben in Inhalt und Reihenfolge; das
  iPod-Menü behält die Gerätearbeit (Auswählen, Neu einlesen, Auswerfen, Verwaltung ▸ mit
  Speicherverwaltung, Tag-Normalisierung, Prüfungen), weil iTunes dort nur den „Account“ hat.

Bewusst **nicht** gebaut, weil ohne Gegenstück im Port: „Playlist auf Disc brennen…“,
„Privatfreigabe ▸“, „Stream offen…“, „Konvertieren ▸“ (keine Transcode-Pipeline),
„Seite einrichten…“/„Drucken…“, „In Windows Explorer zeigen“ (kein solcher Befehl),
Genie/Genius und der „Account“ samt Store.

Der iPod-Menüpunkt heißt weiter „iPod“ an der Stelle, an der iTunes „Account“ hat: für dieses
Programm ist das Gerät der einzige „Account“.

Nachweis: `qt-window-tests` (Reihenfolge der sieben Menüs im `headerMenus`, „Podcast“ nicht mehr
unter „Datei“, Reihenfolge und Umfang des Podcast-Menüs, `Mediathek ▸` mit Wartung + Öffnen,
`Geräte ▸` mit Sync + Backups, deutsche Titel „Anzeige/Podcast/Geräte/Mediathek“, Strg+U auf
„Podcast abonnieren…“), `ctest` **67/67**, `ui-shots` mit `libraryMenu`/`devicesMenu`/
`podcastMenu` im Dump und „Befunde (0)“.

## 83. „iTunes Library.itl“ wird gelesen — der Import verweist nicht mehr auf den XML-Export

Befund am laufenden Programm: **Podcast ▸ Podcast-Abos importieren…** bietet im Dateidialog
„iTunes-Bibliothek (*.itl)“ an und lehnt genau diese Datei danach ab — mit dem Hinweis, in
iTunes die XML-Version zu exportieren. Die Vorlage liest die binäre Mediathek selbst
(`native/src/iopenpod/podcasts/subscription_import.py:111-173`): Body per AES-128-ECB
(Schlüssel `BHUILuilfghuila3`, ab Bibliotheksformat 10 nur die ersten 102.400 Bytes),
danach zlib-Inflate, danach die `hohm`/`mhoh`-Datensätze — Art `0x25`/`0x131` mit Typ- und
Längenfeld bei 24/28 und Text ab 40, Art `0x67` mit typisiertem `" lru"`/`"url "`-Atom.
Der Port hatte diesen Pfad nur als Ablehnung (`subscription_import.cpp:82-87`), weil der
Geräte-Crypto-Provider ausschließlich zwei 16-Byte-Blöcke in CBC kann
(`crypto_provider.hpp:60-62`).

Neu:

- `cpp/include/deintunes/ipod/aes.hpp` und `cpp/src/aes.cpp`: `aes128_ecb()` als eigene
  Kernfunktion (bcrypt auf Windows, OpenSSL sonst), ganze Blöcke, ohne Padding. Der
  Geräte-Signierpfad (`device_aes_cbc`) bleibt unverändert.
- `subscription_import.cpp` weicht wie die Vorlage nach Format aus (`:45-48`):
  `hdfm`/`mfdh` → `read_itl()`, `.itl` ohne Container-Magic → Hinweis der Vorlage, sonst
  XML/OPML. `read_itl()` prüft Kopf, Dateigröße und Version (`:112-121`), entschlüsselt die
  führenden ganzen Blöcke, inflatet gebunden auf 512 MiB und läuft die Datensätze ab
  (`:137-172`). Zeichenketten werden strikt dekodiert (ASCII, UTF-16 in der Byte-Reihenfolge
  des Containers, UTF-8, CP1252); die NUL-Endung fällt weg.
- Die Dublettenprüfung nach `feed_key` liegt in einem gemeinsamen Helfer und gilt für beide
  Pfade (`:51-55`).
- Der Importdialog zeigt den Fehlertext des Lesers. Der bisherige Sonderfall „…wird nicht
  gelesen, exportiere XML“ ist entfallen, weil die Meldungen jetzt den tatsächlichen Befund
  nennen (abgeschnittener Kopf, falsche Größe, beschädigter Body).

Bewusst unverändert: eine ungültige Adresse (z. B. `file:///…`) wird weiterhin still
verworfen, während die Vorlage dort eine Ausnahme wirft. Der Unterschied ist im
Parity-Skript dokumentiert und durch `subscription-import-tests` abgedeckt.

Nachweis: `subscription-import-tests` baut die Fixture der Vorlage
(`native/tests/test_subscription_import.py:12-28`) selbst und prüft beide Byte-Reihenfolgen,
UTF-16-Adressen, unkomprimierten Body, Bibliotheksformat 9 (ganzer Body verschlüsselt),
beide Atom-Lagen, die Dublettenprüfung und drei Ablehnungsfälle.
`cpp/tests/subscription_import_parity.py` vergleicht 13 Dateien (ITL-Varianten, XML, OPML,
Fehlerfälle) mit `iopenpod.podcasts.subscription_import` und ist grün; es läuft jetzt in
`scripts/build_cpp_desktop.ps1` und in `.github/workflows/cpp-desktop.yml`. `ctest` **67/67**.


## 84. Die acht Befunde der Prüfung vom 7. November 2026 sind umgesetzt

Reihenfolge wie vorgeschlagen: Leistenbreiten (P1) mit `ui-shots --check` als Prüfschritt,
i18n (Delegat-Beschriftung, gemischte Meldungen, Fehler-Codes aus der Dienstschicht),
Cover-Pipeline mit Katalog-Cache und Worker, Text-/Höhen-Cache der Podcast-Liste,
linearisiertes `reconcile()`, Qt-Mindestversion und Toolchain samt Pfadkonvertierung, CI mit
allen Parity-Skripten, Deployment und Artefakt, und `window.cpp` aufgeteilt.

Kurzfassung der Ergebnisse:

- Die Werte der rechten Leiste sind nicht mehr auf 88 px festgenagelt („124 GB frei“ braucht
  132 px). Neu ist `ui-shots --check de|en` als `ctest`-Test — ohne Gerät bleibt der Block
  verborgen, deshalb war der Befund in der alten Routine unsichtbar.
- `PodcastRowDelegate` kennt die Sprache; die Geräteprüfung sammelt strukturierte Details
  statt fertiger Mischtexte; `UserError`/`user_error_text()` übersetzen Dienstfehler in der
  aktiven Sprache (deutscher Text bleibt in `what()`).
- `read_artwork_catalog()` parst `ArtworkDB` einmal je Gerätedatei, ein Worker dekodiert die
  sichtbaren Cover zu `QImage`, der Icon-Cache ist begrenzt.
- Inhaltsangaben werden einmal umgewandelt und ihre Höhe je (Zeile, Breite, Länge) gemerkt.
- Ein Matcher-Index je Katalog statt je Abo; eine Kopie weniger.
- `Qt6 6.9` als Untergrenze, MSVC bricht für dieses Ziel klar ab, `path_text.hpp` für
  Windows-Pfade.
- Die CI ruft das Release-Skript auf (alle Parity-Skripte, `windeployqt`,
  `check_cpp_desktop_runtime.py`) und lädt das `app`-Verzeichnis als Artefakt hoch.
- Cover-Block in `window_artwork.cpp`, Helfer in `window_support.hpp`.

Die Ausarbeitung steht in [docs/2026-11-07-review-fixes.md](docs/2026-11-07-review-fixes.md):
ab jetzt liegt die Ausarbeitung einer Änderung in `cpp/docs`, dieser Plan bleibt der
nummerierte Index, weil Code-Kommentare auf seine Abschnitte verweisen.

Nachweis: `ctest` **69/69** (neu `ui-layout-findings-de`/`-en`), `ui-shots --check` mit
„0 Befunde“ in beiden Sprachen, alle 16 Parity-Skripte des Build-Skripts grün (neu auch
`playcounts`, `device_models`, `device_integrity`, `artwork_shard`; `podcast_store` prüft
seinen Rundlauf jetzt über die gemeinsamen Schlüssel), Build warnungsfrei mit
`-Wall -Wextra -Wpedantic -Werror`.


## 85. Podcastseite: die Liste endet nicht mehr in der Mitte

Befund am laufenden Programm: die Podcastliste füllte nur die obere Hälfte der
Inhaltsfläche. Ursache war ein `addStretch(1)` am Ende des Seitenlayouts, das sich mit der
bereits streckenden Liste den Rest der Höhe teilte.

Messung aus `qt-window-tests` (die Zahl steht jetzt in jedem Testprotokoll): vorher
**702×239** in einer **726×622** großen Seite, nachher **702×478**. Die Breite war nie
betroffen (726 − 2 × 12 Rand).

Neu ist ein Regressionstest auf der Podcastseite (Liste mindestens `Höhe − 220 px` hoch
und `Breite − 24 px` breit); er schlug vor der Änderung mit den genannten Zahlen fehl.
Die übrigen Seiten wurden geprüft — Formular- und Knopfspalten behalten ihren Stretch
bewusst.

Ausarbeitung: [docs/2026-11-07-podcast-page-height.md](docs/2026-11-07-podcast-page-height.md).
Nachweis: `ctest` **69/69**, `ui-shots --check de|en` mit „0 Befunde“.


## 86. Podcast-Abos: Auswahl hervorgehoben, „Aktualisieren“ unter der Liste

Nutzermeldung: der ausgewählte Podcast in der linken Abo-Liste war kaum zu erkennen, und
das Feed-Aktualisieren sollte direkt unter die Liste.

- Der Delegat der Abo-Liste malt die Auswahl jetzt selbst: Akzentfarbe mit 30 % Deckkraft
  plus ein 3-px-Akzentbalken links, unter dem Cursor 12 % (vorher kam die Auswahl nur aus
  dem Sheet und lag eine Stufe über dem Listenhintergrund). Der Text bleibt in der normalen
  Textfarbe, die weiße Auswahlfarbe wäre auf dem hellen Ton nicht lesbar.
- `podcastPageRefresh` sitzt jetzt direkt unter der Abo-Liste im linken Bereich statt in der
  Werkzeugleiste der Seite. Die Podcastseite zeigt diesen Bereich in beiden Pfaden
  (`setPage(kPagePodcasts)`), jede andere Seite stellt die Kategorienliste wieder her.
- Die volle Beschriftung passte nicht in die 248 px breite Leiste (`ui-shots --check`:
  Hinweis 271 px, Platz 224 px); die Schaltfläche heißt „Aktualisieren“/„Refresh“ und trägt
  „Alle Feeds aktualisieren“ als Tooltip.

Ausarbeitung: [docs/2026-11-07-podcast-pane-selection.md](docs/2026-11-07-podcast-pane-selection.md).
Nachweis: `qt_window_tests` prüft die Schaltfläche unter der Liste und den Abo-Bereich auf
der Podcastseite im Gerätepfad; die Vorschau-Gerätedatei enthält jetzt zwei Abos, sodass
`ui-shots` die Seite mit Liste und Auswahl rendert (`--check de|en`: 0 Befunde).
`ctest` **69/69**.


## 87. Podcast-Download folgt Weiterleitungen statt „unerwartete Antwort 302“

Nutzermeldung: ein Download endet mit „unerwartete Antwort 302“.

Ursache: `download_local_episode()` entscheidet über die Antwort im `metaDataChanged`-Signal.
Bei einer Weiterleitung feuert dieses Signal für die 3xx-Antwort selbst, bevor Qt die neue
Adresse anfragt; der Code setzte `decided = true` und wertete 302 als Endergebnis. Die
Vorlage lädt über `requests` und folgt Weiterleitungen — Podcast-Hoster leiten regelmäßig um.

Neu: 3xx (außer 304) entscheiden nicht, erst die Antwort mit der Nutzlast; der Rückfall am
Ende nennt den tatsächlichen Status statt „0“, und die Meldung ist ein
`UserError("download/unexpected-response", …)` mit dem Status als Argument
(„Unexpected download response: 302.“ in englischer Oberfläche, deutscher Text unverändert).

Ausarbeitung:
[docs/2026-11-07-podcast-download-redirect.md](docs/2026-11-07-podcast-download-redirect.md).
Nachweis: `podcast-download-tests` mit einem umleitenden Testserver (302 → Nutzlast über
die neue Adresse, ein Hops), `podcast_download_parity.py` 24 Namens- und 9 Downloadfälle
grün, `ctest` **69/69**.


## 88. Podcasts auf dem iPod: schlichte Liste aller Abos, „Auf diesem PC“ als Sidebar

Nutzermeldung: die Podcasts auf dem iPod sollen eine einfache Liste der Sendungen mit
Aufklappfunktion sein, ohne Bilder, und „Auf diesem PC“ soll als Sidebar stehen bleiben.

Der Gerätepfad benutzte den PC-Modus weiter: `syncPodcastPageMode()` pickte die im linken
Bereich gewählte Sendung, sodass der Inhalt **eine** Sendung samt Folgen zeigte — bei zwei
Abos sah das aus wie „nur die halbe Fläche“. Zusätzlich hatte §86 die Abo-Liste auch in den
Gerätepfad gelegt und der Baum zeichnete Vorschaubilder.

Neu:

- Nur der PC-Katalog pickt eine Sendung (`podcast_local_`); der Gerätepfad listet **alle**
  Sendungen, jede mit Aufklapp-Pfeil für ihre Folgen (erste Seite 50, wie die Vorlage).
- Im Gerätepfad bleibt „Auf diesem PC“ die Sidebar (`showLibraryCategoriesPane()`); die
  Abo-Liste der linken Leiste gehört dem PC-Katalog.
- Keine Vorschaubilder auf der Geräteseite: `updatePodcastMode()` entfernt den
  Artwork-Anbieter des Baums, der PC-Katalog behält seine Bilder.
- „Aktualisieren“ folgt der Liste, die die Abos zeigt (`placeFeedPoll()`): unter der
  Abo-Liste im PC-Katalog, unter der Sendungsliste auf der Geräteseite. Die Schaltfläche
  wurde dabei repariert — sie entstand ohne Elternteil und war deshalb unsichtbar.

Ausarbeitung: [docs/2026-11-07-podcast-device-view.md](docs/2026-11-07-podcast-device-view.md).
Nachweis: `qt_window_tests` (Sidebar-Index 0, Schaltfläche unter der Liste, keine
`DecorationRole` an einer Sendungszeile, Liste füllt die Seite: *726x622 / 702x448*),
`ui-shots --fixture` zeigt zwei Abos mit Aufklapp-Pfeil ohne Bilder, `ui-shots --check de|en`
0 Befunde, `ctest` 69 von 69.


## 89. Abo-Liste: Titel und Folgenzahl passen in die 248 px breite Leiste

Nutzermeldung: „Podcast-Titel und Folgenzahl in der Seitenleiste einpassen, man soll
nicht nach rechts scrollen müssen.“

Der Delegat der Abo-Liste kürzt Titel, Autor und Folgenzahl selbst, seine `sizeHint()`
kam aber aus `QStyledItemDelegate` und damit aus der ungeschnittenen Beschriftung. Der
Eintrag forderte mehr Breite an als die Leiste hat (Dump: `hint 256x192` bei 248 px),
die Liste bekam eine horizontale Bildlaufleiste und die Folgenzahl rutschte aus dem
Sichtbereich.

Jetzt: `sizeHint()` kappt die Breite auf 180 px, die Liste folgt dem Viewport
(`setResizeMode(QListView::Adjust)`), scrollt nie seitlich
(`ScrollBarAlwaysOff`, `ElideRight`), und die Folgenzahl bekommt höchstens die Hälfte
der Zeile (und wird selbst gekürzt). Der Tooltip trägt Titel, Autor **und** Folgenzahl.

Ausarbeitung: [docs/2026-11-07-sidebar-title-fit.md](docs/2026-11-07-sidebar-title-fit.md).
Nachweis: das Layout-Gate kennt einen neuen Befund `**SCROLL-HORIZONTAL**` (sichtbare
`QListWidget` mit `horizontalScrollBar()->maximum() > 0`); die Vorschau-Datei enthält
dafür eine bewusst lange Sendung — vor der Korrektur meldete das Gate sie, danach
`--check de|en` 0 Befunde. `qt_window_tests` prüft Scrollbalken-Politik, `maximum() == 0`
und je Zeile `visualItemRect().width() <= viewport()->width()`; `ctest` 69 von 69.

## 90. „Intelligente Playlist“: zweispaltig wie die Vorlage, mit echter Vorschau

Der Dialog war eine senkrechte Kette; die Vorlage (`playlistEditor.py:1160-1719`) stellt
Regeln und Optionen **nebeneinander** und rechnet nach jeder Änderung aus, welche Titel
die Regeln auswählen (`application/smart_playlist_preview.py`).

Neu: linke Spalte „Regeln“ mit eigener Werkzeugleiste und Spaltenköpfen
`Feld · Bedingung · Wert`, rechte Spalte „Optionen“ mit `Manuell: [25] [Objekte]`,
`Auswahl nach`, den beiden Schaltern und der **Anzeigereihenfolge**
(`smart_sort_orders()`, 24 Kennungen der Vorlage, gespeichert als `sort_order`).
Darunter eine **Vorschau**, die das Fenster mit `select_smart_playlist()` gegen den
geöffneten PC-Index rechnet: „Vorschau: 12 von 58 Titeln — Track 1 · Track 2 · …“,
ohne Index „kein PC-Index geöffnet“, bei einem nicht auswertbaren Feld „Vorschau nicht
möglich: <Grund>“ (200-ms-Timer, damit Tippen nicht bei jedem Zeichen auswertet).

Beim Nachmessen fielen vier Layoutfehler auf, die den Dialog unbrauchbar machten: er
öffnete **1202 px** breit (Inhalt der Regel-Liste wurde zur Mindestbreite), die
Regelzeilen verteilten sich über die volle Panel-Höhe (zwei Regeln 90 px auseinander),
Aufklapp-Menüs forderten die Breite ihres längsten Eintrags, und drei Beschriftungen
wurden in der 352 px breiten Leiste abgeschnitten. Alles behoben; der Dialog öffnet
1060×580 bei einer Mindestgröße von 1042×402.

Ausarbeitung: [docs/2026-11-07-smart-playlist-editor.md](docs/2026-11-07-smart-playlist-editor.md).
Nachweis: `playlist-rules-tests` prüft Spaltenköpfe, Options-Leiste, Vorschau-Text
(„12 von 58“, erster Titel) und den Rundlauf der Anzeigereihenfolge;
`ui-shots --fixture` schreibt **`ui-shots/10-playlist-rules.png`** und den Widget-Baum
des Dialogs in `ui-dump.txt`, `--check de|en` 0 Befunde, `ctest` 69 von 69.

## 91. Bestandsaufnahme: welche Funktionen der Vorlage noch fehlen

Auf Nutzerfrage verglichen: jede `def` der Vorlage in `gui/`, `application/`,
`podcasts/`, `device/` gegen die Kennungen in `cpp/` (auch CamelCase), und jeder
Treffer einzeln im Port nachgeschlagen. Ergebnis als Tabelle mit Referenzstelle,
Stand und Lücke — u. a. **Podcast-Downloadordner wählen**, Wiedergabevermerk in der
PC-Mediathek, Drag & Drop von Folgen, **Playlist-Ordner**, Player-Oberfläche,
Auswahl-Sync, iTunesDB-Forensik, Speicher-Browser, Cover vereinheitlichen,
Geräteauswahl mit Diagnose, Sync-Bestätigung, Backup-Erinnerung, Benachrichtigungen,
„Im Explorer zeigen“, Laufschrift und die Darstellungs-Schalter (Akzentfarbe,
Schriftgröße, runde/geschärfte Cover). Mit empfohlener Reihenfolge und der Abgrenzung
zu §76.2 (Medien-Pipeline bleibt bewusst draußen).

Ausarbeitung: [docs/2026-11-07-python-parity-gaps.md](docs/2026-11-07-python-parity-gaps.md).
Nachweis: die Tabelle nennt je Zeile die Vorlagendatei und die Stelle im Port; die
Scan-Kandidaten wurden nicht ungeprüft übernommen (Namensvettern wie `unsubscribe` →
`podcastRemoveAction` sind ausgeschlossen).



## 92. Geräteinhalt löschen: „Vom iPod entfernen…“ im Kontextmenü

Nutzermeldung: auf den Inhalten des iPods fehlt das Löschen per Rechtsklick und Auswahl.

Befund: die Titelliste des Geräts öffnete nur „Kopieren“ (das Entfernen lag allein unter
*Geräte ▸ Verwaltung* und arbeitete nur auf der aktuellen Zeile, obwohl die Liste
Mehrfachauswahl erlaubt); die Podcastseite bot auf dem Gerät nur „Ausgewählte
Abonnements beenden…“ an, was das **Abo** im Katalog beendet statt den Geräteinhalt zu
löschen. Die Vorlage entfernt die Auswahl und beschriftet den Eintrag mit ihrer Größe
(`trackContextMenu.py:261-272`), im Podcastbaum heißt er „Vom iPod entfernen…“
(`podcastTree.py:216-218`).

Neu:

- `Window::removeTracksFromDevice()` ist der gemeinsame Weg für Titel **und** Podcasts:
  ein Entwurf (`prepare_media_removal`) für alle Kennungen, eine Rückfrage mit der
  Auswahl im Text, ein Commit, danach `openDatabase()` (und damit die Neu-Abstimmung der
  Podcastzustände über `updateHeading()`).
- Die Titelliste hat das Entfernen im eigenen Kontextmenü (Zeile unter dem Cursor wird
  zur Auswahl, bestehende Mehrfachauswahl bleibt); `removeSelectedTracks()` nimmt alle
  gewählten Zeilen, die Beschriftung folgt der Anzahl („2 Titel vom iPod entfernen…“).
- Die Podcastseite im Gerätepfad hat eine eigene Aktion `podcastDeviceRemoveAction`
  („Vom iPod entfernen…“ / „Sendung vom iPod entfernen…“), die nur im Kontextmenü des
  Baums hängt — das Podcast-Menü der Vorlage kennt keinen solchen Eintrag. Eine
  Sendungszeile entfernt alle ihre Folgen, die wirklich auf dem Gerät liegen; ist keine
  dabei, sagt die Statuszeile das.
- Der PC-Katalog behält „Ausgewählte Abonnements beenden…“.

Ausarbeitung: [docs/2026-11-07-remove-from-device.md](docs/2026-11-07-remove-from-device.md).
Nachweis: `qt_window_tests` (Entfernen aktiv bei gewählter Gerätezeile, Beschriftung
„1“/„2 Titel“, `podcastDeviceRemoveAction` vorhanden und **nicht** im Podcast-Menü),
`ctest` **69 von 69**, `ui-shots --check de|en` 0 Befunde.

## 93. Intelligente Wiedergabelisten: Abgleich mit iTunes — zwei Fehler gefunden

Auf Auftrag hin die Smart-Playlist-Funktionen gegen die dokumentierten Möglichkeiten von
iTunes geprüft. Erreichbar waren in dieser Umgebung der Parser `cvzi/itunes_smartplaylist`
(getestet mit iTunes 12.13.10.3; Kennungstabellen für Limit-Einheiten, Sortierungen,
Felder und Bedingungs-Bits), ein Tutorial zur Oberfläche (Match all/any, „Limit to“,
„Live updating“) und Suchtreffer zu „is not in the last 4 weeks“ sowie zu halben Sternen
bei „greater/less than“. Apples eigener Guide antwortete mit HTTP 429, die libgpod-Quellen
waren gesperrt — die Geräte-Kennungen stammen daher weiter aus der Repo-Referenz
(`mhod_defs.py`).

Übereinstimmend: die fünf Limit-Einheiten (genau die iTunes-Werte 3/1/4/2/5), die
dreizehn Limit-Sortierungen samt echtem Mischen bei „Zufällig“, der Feldumfang (51 Felder
über alle Feldklassen), die Bedingungs-Bits (Vorzeichen 0–3 im oberen Byte, Regel 1/2/4/8/
0x10/0x40), die vier Schalter (Live-Aktualisierung, Regeln, Limit, „nur markierte Titel“),
verschachtelte Gruppen, die Unabhängigkeit von Groß-/Kleinschreibung und die Semantik von
„Regeln anwenden: aus“.

Behoben:

1. **„Am wenigsten …“ sortierte verkehrt.** Der gespeicherte `limit_sort` trägt im Bit 31
   die Umkehr-Richtung; `smart_preferences_of()` reichte den Wert unverändert in ein
   8-Bit-Feld weiter und setzte `reverse_sort = 0`. Dadurch nahmen „Am wenigsten gespielt“,
   „Zuletzt hinzugefügt – älteste“, „Zuletzt gespielt – älteste“ und „Niedrigste Wertung“
   dieselben Titel wie ihre Gegenstücke. Jetzt wird das Bit abgespalten; ein neuer Test
   prüft beide Richtungen über den ganzen Weg (JSON → Auswertung → Auswahl).
2. **„ist nicht im Bereich“ fehlte** in den Auswahllisten für Zahlen und Datum, obwohl
   iTunes die Bedingung anbietet, das Gerät sie als 0x02000100 kennt und der Auswerter sie
   bereits verstand. Damit ließen sich solche Regeln anzeigen, aber nicht anlegen.

Bewusste Abweichungen (im Dokument begründet): die Limit-Sortierungen tragen die
Geräte-Kennungen statt der Host-XML-Werte, Wertungen liegen wie bei iTunes in 0–100
(halbe Sterne), und der Port materialisiert die Mitglieder statt sie dem Gerät zu
überlassen.

Ausarbeitung: [docs/2026-11-07-smart-playlist-itunes-check.md](docs/2026-11-07-smart-playlist-itunes-check.md).
Nachweis: `smart-rules-tests` (6/6/8 Bedingungen, neue Negation), `smart-selection-tests`
(neues `limit_sorts`: Bit-Umwandlung und neuester vs. ältester Titel), `playlist-rules-tests`
(alle dreizehn Limit-Sortierungen im Dialog), `ctest` **69 von 69**, `ui-shots --check
de|en` 0 Befunde.


## 94. Podcasts auf dem iPod: die Seite zeigt alle Sendungen des Geräts

Nutzermeldung: „Wenn ich beim iPod auf Podcasts gehe, zeigt er mir erstmal nur Machine
Gods.“ Am angeschlossenen Gerät nachgesehen: `D:\iPod_Control\iOpenPodPodcasts\
subscriptions.json` enthält **ein** Abo (Machine Gods, 1 Folge auf dem iPod), die
`iTunesDB` aber **20 Podcast-Titel aus ~9 Sendungen** (Otherworld, Necronomipod,
The Daily, Song of the Day, MAD KINGS, Somewhere in the Skies, Freak Show, Stay Forever,
Machine Gods); der PC kennt 61 Abos, keines davon auf dem Gerät. Die Seite baute ihre
Liste nur aus der Abo-Datei — alles, was per iTunes auf den iPod kam, war unsichtbar.

Neu: `PodcastFeed::device_only` kennzeichnet eine Sendung, die nur auf dem Gerät
existiert. `device_only_podcast_feeds()` (`podcast_sync.cpp`) gruppiert die Podcast-Titel,
die kein Abo beansprucht, nach Sendungsname (Album-Feld), Folgen nach Datum absteigend,
Sendungen nach Namen, mit stabiler Kennung `device:<track_id>`, Status `on_ipod` und den
Abspieldaten des Geräts; Musik-Titel mit gleichem Albumnamen bleiben draußen. Der
**Geräte**katalog hängt diese Liste bei jedem Abgleich hinter die echten Abos (alte
abgeleitete Sendungen werden vorher entfernt), der PC-Katalog bleibt die Abo-Liste.
Gespeichert werden sie nie (`save_subscriptions()`/`save_local_subscriptions()`
überspringen sie), und die Aktionen bleiben ehrlich: „Aktualisieren“ nennt die fehlende
Feed-Adresse, „Alle Feeds aktualisieren“ zählt nur echte Abos, „Abonnement beenden…“
erklärt, dass die Folgen über „Vom iPod entfernen…“ gehen.

Ergebnis für das geprüfte Gerät: „Machine Gods“ (Abo) **und** die acht weiteren
Sendungen auf dem iPod — 20 Folgen statt einer.

Ausarbeitung: [docs/2026-11-07-podcast-device-shows.md](docs/2026-11-07-podcast-device-shows.md).
Nachweis: `podcast-sync-tests` (`device_only_shows`: Gruppierung, Reihenfolge, stabile
Kennung, Musik-Titel ausgeschlossen), `podcast-store-tests` (abgeleitete Sendung landet
nicht in der Datei), `qt_window_tests` (Seite listet auf dem Gerätefixture jetzt Abo +
Gerätesendung; ohne Gerät bleibt sie leer), `ctest` **69 von 69**, `ui-shots --check
de|en` 0 Befunde.


## 95. Podcasts auf dem iPod: keine Seiten, kein Feed-Abruf

Nutzermeldung: auf *iPod ▸ Podcasts* standen „Aktualisieren“, „Mehr laden“ und „Alle
Folgen laden“ — auf einem Gerät sinnlos, denn dort liegt, was dort liegt.

Herkunft: „Aktualisieren“ (`podcastPageRefresh`) ist der Feed-Abruf des **PC**-Katalogs,
den §88 auf die Geräteseite mitgenommen hatte; „Mehr laden“/„Alle Folgen laden“ gehören
zur seitenweisen Darstellung der PC-Abos (`episodeLimit(50)`, `localPodcastBrowser.py`).
Dazu ein Nebenbefund: die beiden Seitenknöpfe hingen nur an „es gibt noch Zeilen“ und
meldeten nach einem Modell-Reset auch dann „mehr“, wenn keine Seitengröße gesetzt war.

Jetzt setzt `updatePodcastMode()` die Seitengröße nach Quelle — **PC 50**, **Gerät 0**
(= alle Folgen auf einmal). `updatePodcastEpisodeButtons()` verlangt zusätzlich eine
gesetzte Seitengröße, und `placeFeedPoll()` hängt den Feed-Abruf nur noch an die Abo-Liste
des PC-Katalogs (im Gerätepfad wird er aus dem Layout genommen und versteckt; das ersetzt
§88 in diesem Punkt).

Ausarbeitung: [docs/2026-11-07-podcast-device-page-controls.md](docs/2026-11-07-podcast-device-page-controls.md).
Nachweis: `qt_window_tests` (`episodeLimit() == 0`, alle drei Knöpfe unsichtbar auf der
Geräteseite), `ui-shots --fixture` (alle drei `HIDDEN` in den Geräteabschnitten des
Dumps, „Aktualisieren“ nur auf der PC-Seite sichtbar), `ctest` **69 von 69**,
`ui-shots --check de|en` 0 Befunde.


## 96. Lade-Fortschritt am Titel und die Ansicht „Geladene Podcasts“

Zwei Wünsche: eine Illustration während eines Downloads und „Geladene Podcasts“ als
eigenes Auswahlkriterium.

**Ring statt Play-Knopf.** Das Modell hat die Rolle `ProgressRole` (`-1` kein Download,
`-2` läuft ohne bekannte Größe, sonst `0…1000` Promille) und
`setTransferProgress(feed, episode, per_mille)`, das nur die alte und die neue Zeile neu
zeichnet. `pollPodcasts()` speist das aus `PodcastProgress` (`feed`, `episode`,
`received/total`), der Delegat malt anstelle des Play-/Download-Knopfs einen sich
füllenden Ring (blasse Spur, Akzentbogen ab 12 Uhr, kleine Scheibe darunter; in der
Baumzeile am rechten Rand mit abgezogenem Textbereich). Der Balken über der Liste bleibt
für den Fall, dass die Zeile weggescrollt ist.

**Vierte Ansicht.** `PodcastPresentation::loaded` ist eine flache Kartenliste der Folgen,
deren Datei vorliegt (heruntergeladen oder auf dem Gerät), neueste zuerst; Knopf
`podcastModeLoaded` neben „Podcastreihen“/„Neueste Podcasts“ und Eintrag `podcastLoaded`
im Ansicht-Menü. Die Knopfzeile ist jetzt ein `FlowLayout`, damit drei deutsche
Beschriftungen umbrechen statt abgeschnitten zu werden — der Fenstertest für
abgeschnittene Texte hatte die gequetschte Schaltfläche (`218 < 254`) sofort gemeldet.

Ausarbeitung:
[docs/2026-11-07-podcast-download-ring-and-loaded-view.md](docs/2026-11-07-podcast-download-ring-and-loaded-view.md).
Nachweis: `podcast-tree-tests` („Geladen“ listet genau die verfügbaren Folgen; `ProgressRole`
`-1`/`500`/`-2` und das Zurücksetzen), `qt_window_tests` (Knopf sichtbar, schaltet die
Liste, markiert die aktive Ansicht, listet Gerätefolgen, führt zurück; keine
abgeschnittenen Texte), `ui-shots --fixture` (drei Knöpfe in einer Zeile mit voller
Breite 182/218/230), `ctest` **69 von 69**, `ui-shots --check de|en` 0 Befunde.


## 97. Übertragung auf den iPod: sichtbarer Fortschritt statt 12-Pixel-Balken

Nutzermeldung: die vorhandene Fortschrittsleiste beim Übertragen ist kaum zu sehen.

Bisher gab es nur eine **110 × 12 px** kleine Leiste in der Statuszeile (ohne Text) und
eine Statusmeldung. Die Vorlage hat dafür einen Block (`transferStatus.py:10-45`):
Überschrift, Meldung, 18-px-Leiste mit Prozent, „Abbrechen“.

Neu: ein Streifen `transferPanel` direkt unter der Adresszeile — also über **allen** Seiten
und damit dort sichtbar, wo der Lauf gestartet wurde. Er trägt die Überschrift des
Schritts („Gerät wird gelesen“, „Dateien werden geprüft“, „Dateien werden kopiert“,
„Datenbank wird geschrieben“, „wird abgeschlossen“), die Meldung des Laufs plus „3 von 12
Dateien“, eine 18 px hohe Leiste mit `%p%` und „Abbrechen“ (derselbe Abbruchweg wie Esc).
Er erscheint sofort beim Start, folgt dem 120-ms-Poll und nennt nach dem Lauf für sechs
Sekunden das Ergebnis. Die kleine Leiste in der Statuszeile bleibt als allgemeiner
„beschäftigt“-Indikator für Import und Einlesen.

Ausarbeitung: [docs/2026-11-07-transfer-progress-strip.md](docs/2026-11-07-transfer-progress-strip.md).
Nachweis: `qt_window_tests` (nach dem Bibliotheks-Sync ist das Panel sichtbar, die Leiste
steht auf 100 %, die Überschrift nennt die Übertragung, der Abbrechen-Knopf ist
beschriftet; im Ruhezustand verborgen), `ui-shots --fixture` (`transferPanel` `HIDDEN`,
Gate 0 Befunde in `de`/`en`), `ctest` **69 von 69**.


## 98. Die dünne Brotkrumen-Leiste über dem Inhalt entfällt

Nutzermeldung: zwischen Menü und Inhalt lag eine schmale Leiste, die nur wiederholte, was
ohnehin klar ist („Auf diesem PC › Podcasts“, „Musik“, …) — die braucht es nicht.

Das Widget `locationBar` stammte aus `window_layout.py:60` und stand im Port zusätzlich zur
Seitenleiste (die die Kategorie markiert) und zum Seitentitel. Es ist entfernt: das
Erzeugen im Inhaltsbereich, die vier Stellen, die seinen Text setzten
(`openDeviceCategory()`, `openLibraryCategory()`, `showCategory()`, `showPodcastPane()`),
die Stylesheet-Regel und die beiden nur dort benutzten Konstanten in `design.hpp`.
Die Seiten beginnen jetzt direkt unter der Menüleiste und gewinnen die 28 px der Leiste.

Ausarbeitung: [docs/2026-11-07-location-bar-removed.md](docs/2026-11-07-location-bar-removed.md).
Nachweis: `qt_window_tests` (`locationBar` existiert nicht mehr; die Geräte-Kategorie wird
über `viewTitle` geprüft), `ui-shots --fixture` (keine `locationBar` im Dump, Seiten direkt
unter dem Kopf), `ctest` **69 von 69**, `ui-shots --check de|en` 0 Befunde.


## 99. Podcast-Cover wurden oben und unten abgeschnitten

Nutzermeldung: „Es sieht aus, als wäre auf der linken Seite oben und unten etwas
rausgebissen“ — die Cover links in den Podcast-Zeilen wirkten beschnitten. Zwei Ursachen,
beide Male fehlte eine Zeile der Referenz.

Erstens hatte der Podcast-Baum (`podcastPageTree`) keine Symbolgröße. Ohne sie nimmt der
Stil die Größe des Symbols selbst, und `podcastIcon()` skaliert auf 64 px. Eine
Sendungszeile ist aber 40 px hoch (`podcastTree.py:179`), das Cover ragte also 12 px oben
und unten heraus und wurde an der Zeile abgeschnitten. Die Referenz setzt die Größe
ausdrücklich (`podcastTree.py:81: setIconSize(QSize(32, 32))`).

Zweitens malten die Zeichner das Cover zweimal: `initStyleOption()` legt das Symbol in die
Stiloption und `drawControl(CE_ItemViewItem)` malt es damit — danach malte der Delegate es
noch einmal an seiner eigenen Position (in der Abo-Liste 2–3 px daneben, als doppelter Rand
sichtbar). Die Referenz räumt die Option vorher auf (`podcastShowDelegate.py:34-38`,
`MBListView.py:736-737`).

Dieselbe Ursache traf die Titelliste: 32 px Cover in 28 px hohen Zeilen. Die Referenz gibt
der Zeile `ART_THUMB_SIZE + 4` = 36 px (`MBListView.py:635`, `:2025`), solange die
Artwork-Spalte sichtbar ist.

Behoben in `window.cpp` (`setIconSize`, die Konstanten `kTrackRowHeight` 28 und
`kTrackRowHeightWithArtwork` 36, gesetzt in `applyShowArtworkSetting()`) und in den beiden
Delegates (`PodcastRowDelegate`, `LibraryPodcastDelegate`), die das Symbol jetzt aus der
Stiloption nehmen und genau einmal malen.

Ausarbeitung: [docs/2026-11-07-podcast-artwork-cropped.md](docs/2026-11-07-podcast-artwork-cropped.md).
Nachweis: `qt_window_tests` (ein 64-px-Cover wird in beiden Zeilenarten 32 px breit und hoch
gerendert, in der Folge-Zeile auf dem 6-px-Rand — kein zweiter Abdruck; `podcastPageTree`
32 px, `libraryPodcastShows` 34 px, Titelliste 36 px mit Artwork-Spalte), `ctest` **69 von
69**, `ui-shots --check de|en` je 0 Befunde.


## 100. Zahlen an einer Stelle, eine Malhilfe, weniger Arbeit pro Zeile

Durchsicht nach §99. Der Fehler war kein Zufall: dieselben Pixelwerte standen in drei
Dateien und liefen auseinander (64 px Bild in 40 px Zeile, 32 px Bild in 28 px Zeile).
Beim Aufräumen kamen vier weitere Stellen dazu: das Leeren der Stiloption stand dreimal
wortgleich im Code, die Abo-Liste ließ die Basisklasse den vollen Showtitel vermessen, um
das Ergebnis danach auf eine feste Größe zu stutzen, sie lief ohne
`setUniformItemSizes(true)`, und ihr Umbau in `refreshPodcastShowList()` leerte und füllte
die Liste ohne `setUpdatesEnabled(false)`.

Die Bildgrößen und Zeilenhöhen stehen jetzt als benannte Metriken mit Referenzstelle in
`design.hpp` (`ART_THUMB_SIZE`, `ART_ROW_HEIGHT`, `TEXT_ROW_HEIGHT`, `PODCAST_TREE_ICON`,
`PODCAST_ROW_ICON`, `PODCAST_CARD_ICON`, `PODCAST_FEED_ICON`,
`PODCAST_FEED_ROW_HEIGHT`). Die Abo-Liste zeigt damit 36 px wie die Referenz
(podcastBrowser.py:1837, vorher 34). Das neue `item_delegate.hpp` bringt
`take_item_decoration()`, das die drei Malstellen gemeinsam nutzen. `sizeHint()` der
Abo-Zeile gibt die feste Größe zurück, die Liste nutzt einheitliche Zeilen, die PC-Liste
bekommt dieselbe Symbolgröße, und der Fensteraufbau macht einen Spaltenumbau statt zwei.

Ausarbeitung: [docs/2026-11-07-artwork-metrics-and-paint-helper.md](docs/2026-11-07-artwork-metrics-and-paint-helper.md).
Nachweis: `ctest` **69 von 69**, `ui-shots --check de|en` je 0 Befunde, der CI-Weg
`scripts/build_cpp_desktop.ps1 -Configuration Release -BuildPath cpp/build-Qt-Release`
(Konfiguration, Bau, `ctest`, alle Parity-Skripte, Laufzeitprüfung) läuft durch.
Offen und im Dokument begründet: `refreshPodcastViews()` hält den Katalog zweimal im
Speicher (Kopie für das Feed-Modell, `std::move` in den Baum), und der dauerhaft verborgene
Podcast-Dock liefert weiterhin die Auswahl für die Zeilenaktionen.



## 101. „Metadata exceeds device text budget“ beim Laden einer Folge

Nutzermeldung: beim Laden einer Podcast-Folge auf den iPod kam „meta data exeeds device
text budget“ und die Folge landete nicht auf dem Gerät.

Der Port schreibt die kompletten Show-Notes als MHOD 14. Der Codec kürzt einen Text-MHOD
auf das Budget der Referenz — 8192 UTF-16-Bytes (4096 Zeichen) für Kommentar, Beschreibung
und Lyrics, 4096 Bytes für alle anderen Texte — und verwirft dabei ein hängendes
Surrogat-Paar (`mhod_writer.py:74-124`). Podcast-Notes sind regelmäßig länger. Die Prüfung
`strict_text()` verglich den Rückweg des geschriebenen MHOD aber mit dem *ungeschnittenen*
Text und warf deshalb für jede Folge mit mehr als 4096 Zeichen Notes ab.

Beim Fix kam ein zweiter Fehler ans Licht: in `mhod_codec.cpp` ist `Bytes` der
`std::span`-Alias aus `binary.hpp`; der neue Helfer `text_payload()` gab damit einen Span
auf einen lokalen Vector zurück (dangling), was der Golden-Test `mhod-codec-tests` als
„Text MHOD layout differs“ meldete.

Behoben: `text_payload()` gibt ausdrücklich `std::vector<std::uint8_t>` zurück,
`mhod_text_as_stored()` beschreibt den Text, wie er auf dem Gerät landet, und
`strict_text()` vergleicht gegen diesen Wert. Gekürzt wird nur, was von Natur aus lang ist
(Kommentar, Lyrics, Beschreibung); ein zu langer Titel oder Show-Name wird weiterhin
abgelehnt, weil Kürzen den Track still umbenennen würde. `binary.hpp` trägt den Hinweis,
dass produzierende Funktionen einen Vector zurückgeben müssen.

Ausarbeitung: [docs/2026-11-07-podcast-notes-text-budget.md](docs/2026-11-07-podcast-notes-text-budget.md).
Nachweis: `media-addition-tests` (neuer Block: 5000 Zeichen Notes → 4096, Kommentar-Kopie
ebenso, 3000 Zeichen Show-Name wird abgelehnt, Surrogat-Paar an der Schnittkante fällt ganz
weg; vor dem Fix scheiterte derselbe Block mit der Nutzermeldung), `mhod-codec-tests` und
`music-addition-and-identities` wieder grün, `ctest` **69 von 69**, `ui-shots --check
de|en` je 0 Befunde.


## 102. Die Inhaltsangabe einer Folge wird nicht mehr abgeschnitten

Nutzermeldung: ist der Beschreibungs-/Inhaltstext einer Folge lang, wird er in der Anzeige
einfach abgeschnitten. Klappte man die Folge auf, erschien darunter eine Zeile, die den Text
auf einer einzigen Zeile kürzte — der Rest war nicht lesbar.

Die Beschreibungszeile ist ein gewöhnlicher Modell-Row: sie liefert ihren Text als
`DisplayRole`, und der Zeilen-Zeichner kannte sie nicht. Damit fiel sie in den Standardzweig,
und weil der Baum `setWordWrap(false)` setzt, zeichnete der Stil eine rechts gekürzte Zeile
bei festen 40 px. Die Referenz legt dort ein schreibgeschütztes Textfeld ab, das den Text
umbricht, zwischen 48 px und 220 px mitwächst und den Rest scrollt (`podcastTree.py:15-57`).

Jetzt markiert `DetailRole` die Zeile; der Zeichner malt den umbrochenen Text und gibt ihr
`clamp(Text + 12, 48, 220)` px. Reicht der Platz nicht, steht unten rechts „mehr“ und klappt
die Zeile auf ihre volle Höhe („weniger“ schließt sie) — ein gemalter Row kann nicht
scrollen, deshalb dieser Ersatz für den Scrollbalken der Referenz. Das Modell führt den
Zustand getrennt von den Karten (`expanded_details_`), damit das Aufklappen im Baum die
Karte derselben Folge in „Ungespielt“/„Neueste“ nicht verändert.

Ausarbeitung: [docs/2026-11-07-episode-notes-not-cut.md](docs/2026-11-07-episode-notes-not-cut.md).
Nachweis: `podcast-tree-tests` (`DetailRole`, Auf-/Zuklappen, getrennter Kartenzustand),
`qt_window_tests` (Notes mit ~4.000 Zeichen → Zeile 220 px, mit `ExpandedRole` höher),
`ctest` **69 von 69**, `ui-shots --check de|en` je 0 Befunde.


## 103. Doppelte Titel auf dem iPod (überlappende Ordner im Sync)

Nutzermeldung: „In Musik auf diesem PC tauchen Titel doppelt und mehrfach auf.“ Der
PC-Index war sauber (12 Tracks, 12 Pfade). Die Doppelung lag auf dem Gerät: die iTunesDB
hatte **509 Tracks bei 404 verschiedenen Titeln** (105 doppelte Zeilen, teils 3- und 4-fach),
jede Kopie mit eigener Gerätedatei und gleicher Größe — aus zwei Sync-Läufen (22.09., 01.10.).

`SessionInventory::additions()` führt je konfiguriertem Ordner eine eigene Sitzungs-Baseline.
Überlappen sich zwei Ordner (Ordner + Unterordner, oder derselbe Ordner zweimal), sieht jeder
die neue Datei als „neu“; `added.keys` wurde gefüllt, aber nie geprüft. Im Test meldete die
Sitzung dieselbe Datei **viermal** — so oft wäre sie auch auf den iPod gewandert.

Behoben: `additions()` überspringt Dateien, deren Schlüssel schon in `added.keys` steht.
Ausarbeitung: [docs/2026-11-07-duplicate-tracks-on-device.md](docs/2026-11-07-duplicate-tracks-on-device.md).
Nachweis: `sync-policy-tests` (überlappende Ordner melden eine neue Datei einmal; vorher
viermal), `ctest` **69 von 69**, `ui-shots --check de|en` je 0 Befunde. Die 105 Alt-Zeilen
bleiben: sie lassen sich mehrfach auswählen und mit „Titel vom iPod entfernen…“ (§92) löschen;
ein eigener Befehl „Doppelte Titel entfernen…“ ist der nächste Schritt.

## 104. Der „Aktualisieren“-Knopf unter der linken Leiste

Der Knopf lag als einzelnes Widget in der vertikalen Abo-Leiste und wurde dadurch über die
volle Breite gezogen, linksbündig beschriftet und ohne eigene Betonung.

Jetzt sitzt er in einer eigenen Zeile (`feedPollRow`) mit Dehnungsfeldern links und rechts,
behält seine natürliche Breite und steht mittig; farblich trägt er die Akzentfarbe
(`control.primary.fill`) mit `canvas`-Schrift, fett, 6/18 px Innenabstand, Hover auf
`control.primary.hover_fill`. Für die Geräte-Seite bleibt er verborgen (§95).

Ausarbeitung: [docs/2026-11-07-feed-poll-button-centred.md](docs/2026-11-07-feed-poll-button-centred.md).
Nachweis: `qt_window_tests` (Knopf unter der Abo-Liste, Zeile breiter als der Knopf, Mitte
höchstens 2 px versetzt), `ctest` **69 von 69**, `ui-shots --check de|en` je 0 Befunde.


## 105. Der Aktualisieren-Knopf: Beschriftung mittig, und er zeigt den Fortschritt

Nach §104 stand der Knopf mittig, sein Wort aber links: die Leisten-Regel
`#podsyncLibrary QPushButton` setzt `text-align: left`, und nach den Qt-Stylesheet-Regeln
schlägt ein Nachfahren-Selektor mit einer ID (101) eine einzelne ID (100). Die Regel heißt
jetzt `#podsyncLibrary #podcastPageRefresh` und gewinnt.

Für „Alle Feeds aktualisieren“ gab es keine Fortschrittsanzeige. `PodcastCatalog::refresh_all()`
meldet jetzt nach jedem Feed `received`/`total`; der Knopf wird selbst zum Balken
(`FeedPollButton`): Akzentfarbe als Fläche, `accent_light` für den erledigten Anteil, und die
Beschriftung „Aktualisiere… 3/12 · 7 s“ — Feeds erledigt, gesamt, laufende Sekunden. Nach dem
Lauf (auch bei Abbruch) setzt `resetFeedPollProgress()` den Knopf zurück. Der Zustand liegt als
Property `progressPerMille` am Knopf, damit der Test ihn lesen kann.

Ausarbeitung: [docs/2026-11-07-feed-poll-progress.md](docs/2026-11-07-feed-poll-progress.md).
Nachweis: `qt_window_tests` (vor dem Klick −1, danach ≥ 0 mit „/1“ in der Beschriftung, nach
dem Lauf wieder −1 und „Aktualisieren“), `ctest` **69 von 69**, `ui-shots --check de|en` je 0
Befunde.

## 106. Die Podcastseite des iPods zeigt wieder alle Sendungen (und keine Seitenknöpfe)

Nutzermeldung: auf iPod → Podcasts erschien weiterhin nur „Machine Gods“, und „Mehr laden“ /
„Alle Folgen laden“ standen weiter unten. Das Gerät trug 22 Podcast-Folgen in 10 Sendungen.

`reconcilePodcasts()` verlangte, dass der *angezeigte* Snapshot die Gerätedatenbank ist —
sobald eine PC-Sammlung auf dem Schirm war, lief `device_only_podcast_feeds()` nie; und
`openPodcasts(true)` öffnete den Katalog, ohne selbst abzustimmen (die Abstimmung lief nur
beim Kopfzeilen-Update, also vorher). Außerdem setzte `updatePodcastMode()` die Seitengröße,
rief aber nie `updatePodcastEpisodeButtons()` auf.

Behoben: die Abstimmung nimmt die Gerätedatenbank aus `snapshot_` **oder** `device_snapshot_`
und leitet den Wurzelpfad mit `deviceRootOf(source)` ab; `openPodcasts(true)` stimmt nach dem
Öffnen und auf dem Pfad „Katalog ist schon der des Geräts“ ab; `updatePodcastMode()` aktualisiert
die Seitenknöpfe.

Ausarbeitung: [docs/2026-11-07-device-podcasts-and-paging.md](docs/2026-11-07-device-podcasts-and-paging.md).
Nachweis: `qt_window_tests` (Geräteseite listet „Testshow“ **und** „Album“, beide Seitenknöpfe
unsichtbar; vor dem Fix fehlte „Album“), `ctest` **69 von 69**, `ui-shots --check de|en` je 0
Befunde.

## 107. Die Wiedergabelisten des iPods sind eine Liste, nicht eine einzige Playlist

Nutzermeldung: „Und wenn ich bei iPod auf Playlists gehe, sehe ich nicht die vorhandenen
Playlists, sondern nur die Letzte Musik-Playlist. Nicht die anderen.“

Die Gerätedatenbank trägt in Dataset 2 fünf Wiedergabelisten (Master plus „Letzte Musik“,
„Letzte Podcasts“, „Oft gespielt“, „Podcasts“); `desktop_library.cpp` liest sie alle. Die
Seitenleiste öffnete davon aber nur die erste: `openDeviceCategory(kSidebarPlaylistCategory)`
klappte den Knoten „Playlists“ des versteckten Quellenbaums auf und wählte dessen erstes
Kind – der Baum ist reiner Navigationszustand, die übrigen Listen waren im Fenster nicht
erreichbar. Die Vorlage zeigt dafür das Listenfenster `PlaylistListPanel` des
`PlaylistBrowser` (playlistBrowser.py:1458-1471, :1795-1815).

Behoben: die Geräteseite hat neben der Titelliste einen Wiedergabelisten-Bereich
(`deviceSplit`/`devicePlaylistPane`, `devicePlaylists`, `devicePlaylistsHeader`), den
`updateDevicePlaylists()` aus `device_snapshot_->playlists` füllt – Gruppen
„Wiedergabelisten“ und „Intelligente Wiedergabelisten“, ohne Master. `openDevicePlaylist(id)`
öffnet die gewählte Liste (Filter `playlist_id`, `source_order`); `device_playlist_mode_`
blendet den Bereich für die übrigen Kategorien wieder aus.

Ausarbeitung: [docs/2026-11-07-device-playlist-list.md](docs/2026-11-07-device-playlist-list.md).
Nachweis: `qt_window_tests` (Gerät mit vier Benutzerlisten: alle vier Zeilen sichtbar, erste
Liste geöffnet, „Oft gespielt“ zeigt ihren einen Titel, „Musik“ blendet den Bereich aus),
`ctest` **69 von 69**, `ui-shots --check de|en` je 0 Befunde (der Gate-Lauf öffnet die
Kategorie „Playlists“ und prüft den neuen Bereich mit).


## 108. Ruhigere Optik: native Buttons, keine Zebra-Streifen, mehr Luft

Nutzermeldung: die Optik wirkte „altbacken“ — kantige, selbst gemalte Button-Flächen,
enge Abstände, Zebra-Listen, flache Hierarchie. Gewählt: **port-eigene, reduzierte
Optik** (keine 1:1-Vorlagenwerte).

`design.hpp` malt Buttons nicht mehr selbst (nur Geometrie, den Rest malt der Stil —
wie `styles.py:643`); Seitentitel 14 pt/fett, Status sekundär/kleiner, Kopfzeile und
Kopfspalte ruhiger, Splitter-Griff mit Akzent-Hover. Listen ohne Zebra (Hover + Akzent-
Selektion wie `table_css()` der Vorlage): `setAlternatingRowColors(false)` überall.
Abstände auf `PAGE_MARGIN`/`CONTROL_GAP`-Tokens (Seite 20, Zeilen 28/36, Radien 8/12
statt 6/8); Sidebar-Befehlszeile teilt die freie Breite nicht mehr gleich (sonst
`CUT-HORIZONTAL`); Sync-Knöpfe 9 pt; `sidebar.cpp`-Sonderregeln entfernt.

Ausarbeitung: [docs/2026-11-07-visual-polish.md](docs/2026-11-07-visual-polish.md).
Nachweis: `ctest` **69 von 69**, `ui-shots --check de|en` je 0 Befunde; Vorher/Nachher:
`ui-shots/01-window-initial.png`, `ui-shots/08-track-table.png` (Tofu dort = fehlendes
Offscreen-Fontpaket der Testumgebung, keine echten Zeichen).
