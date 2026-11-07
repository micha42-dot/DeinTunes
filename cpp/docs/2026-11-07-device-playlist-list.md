# §107 Die Wiedergabelisten des iPods sind eine Liste, nicht eine einzige Playlist

Nutzermeldung: „Und wenn ich bei iPod auf Playlists gehe, sehe ich nicht die vorhandenen
Playlists, sondern nur die Letzte Musik-Playlist. Nicht die anderen.“

## Befund

Die iTunesDB des Geräts (`D:\iPod_Control\iTunes\iTunesDB`) trägt in Dataset 2 fünf
Wiedergabelisten: die Master-Liste („iPod Mini von Michael“) und vier Benutzerlisten
(„Letzte Musik“ mit 25, „Letzte Podcasts“ mit 22, „Oft gespielt“ mit 15 und „Podcasts“ mit
22 Titeln). Der Port liest sie alle (`desktop_library.cpp:86-103`, jede mit
`dataset_type == 2`); `core-probe.exe desktop-library` auf der echten Datei meldet genau
diese fünf Einträge.

Angezeigt wurde davon nur die erste: `openDeviceCategory(kSidebarPlaylistCategory)`
klappte den Knoten „Playlists“ des **versteckten** Quellenbaums auf und öffnete dessen
erstes Kind. Der Baum ist reiner Navigationszustand (window.cpp:1275-1283: „not a column of
the device view“), also blieb „Letzte Musik“ als einzige erreichbare Liste übrig – die drei
anderen waren im Fenster nicht anklickbar.

Die Vorlage hat dafür ein eigenes Listenfenster: `PlaylistBrowser` (`playlistBrowser.py`)
zeigt links `PlaylistListPanel` mit **allen** Wiedergabelisten des Geräts, gruppiert in
„NORMALE PLAYLISTS“ und „INTELLIGENTE PLAYLISTS“ (`loadPlaylists`, :1458-1471), rechts die
Titelliste der gewählten Liste (:1795-1815).

## Umsetzung

Die Geräteseite hat jetzt dieselbe Aufteilung wie die PC-Seite (dort `library_playlists_`,
localPlaylists.py:138-240):

- `deviceSplit` (QSplitter) mit `devicePlaylistPane` links und der Titelliste rechts; der
  Bereich bleibt unsichtbar, bis die Kategorie „Playlists“ geöffnet wird.
- `devicePlaylists` (QListWidget, `setHorizontalScrollBarPolicy(AlwaysOff)` und
  `setTextElideMode(ElideRight)` wie die Podcastliste) unter der Überschrift
  `devicePlaylistsHeader` („Listen“, wie die Liste der PC-Seite).
- `updateDevicePlaylists()` füllt die Liste aus `device_snapshot_->playlists`: der Master
  entfällt, Gruppen „Wiedergabelisten“ und „Intelligente Wiedergabelisten“, je Zeile der
  Titel (Tooltip: Titelzahl); ohne Listen steht dort „Keine Wiedergabelisten auf diesem
  iPod“. Die Auswahl folgt der offenen Playlist.
- `openDevicePlaylist(id)` setzt den Filter `playlist_id` (Sortierung `source_order`) und
  wählt die Zeile im versteckten Baum mit blockierten Signalen, damit die Abfrage genau
  einmal läuft.
- `device_playlist_mode_` schaltet den Bereich: `openDeviceCategory(6)` setzt ihn, jede
  andere Kategorie und jede Zeile des Quellenbaums ohne `playlist_id` (`activateSource`)
  löscht ihn; `closeDatabases()` räumt ihn ab.
- Ein Gerät ohne Wiedergabelisten öffnet statt eines leeren Bereichs die Bibliothek
  (`submit({})`), damit nie die Liste der vorigen Kategorie stehen bleibt.

## Grenzen

- Die Zeilen der Bibliothek tragen nur das Merkmal „intelligent“ (`MAPP`+`MRPR`), nicht die
  Art der Vorlage (`is_playlist_folder`, `is_podcast_playlist`). Der Bereich trennt deshalb
  reguläre und intelligente Listen, keine Ordner oder Podcast-Listen („Podcasts“ steht wie
  jede andere Liste unter „Wiedergabelisten“).
- Das Bearbeiten, Importieren und Exportieren des `PlaylistBrowser` ist nicht Teil dieses
  Schritts; die vorhandenen Aktionen (`playlist_edit/rules/delete`, Playlist-Sync) bleiben,
  wie sie sind.

## Nachweis

- `qt_window_tests`: neuer Abschnitt mit einem Gerät aus fünf Wiedergabelisten („Manual“,
  „Letzte Musik“, „Letzte Podcasts“, „Oft gespielt“). Geprüft: Bereich sichtbar, Zeilen in
  Datenbankreihenfolge, erste Liste geöffnet (Kopfzeile „Manual“), „Oft gespielt“ öffnet
  genau seinen einen Titel, „Musik“ blendet den Bereich wieder aus. Vor dem Fix schlug
  dieser Abschnitt mit „The device page shows no playlist list“ fehl.
- `ctest` **69 von 69**; `ui-shots --check de|en` je **0 Befunde**; der Gate-Lauf öffnet die
  Kategorie „Playlists“ und prüft die Zeilen des Bereichs mit, `ui-shots --fixture` schreibt
  dafür das Bild `11-device-playlists.png`.
- Vor dem Fix meldete das Gate einen Befund am Bereich (`SCROLL-HORIZONTAL`, 4 px); die
  Liste blendet den waagerechten Balken jetzt aus und kürzt lange Titel.
