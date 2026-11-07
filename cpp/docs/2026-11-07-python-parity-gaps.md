# §91 — Bestandsaufnahme: Funktionen der Python-Vorlage, die der Port noch nicht hat

Der Plan führt seit §76.2 eine Liste „weiter offen“ auf **Schalter- und Seitenebene**.
Diese Ausarbeitung geht eine Ebene tiefer: welche **Funktionen** der Vorlage
(`native/src/iopenpod/...`) im C++-Port (`cpp/...`) keine Entsprechung haben.
Sie ist eine Momentaufnahme vom 7. November 2026, keine Zusage.

## 1. Wie verglichen wurde

1. Scan über alle Module der Vorlage: jede `def` der Bereiche `gui/`, `application/`,
   `podcasts/`, `device/` wurde mit den Kennungen aus `cpp/**/*.cpp`/`*.hpp` verglichen
   (auch in CamelCase-Form). Ergebnis: Kandidatenliste, keine Wahrheit — ein Port
   benennt Funktionen oft anders (`choose_music_folders` → `chooseMusicFolders`).
2. Jeder Kandidat der folgenden Tabelle wurde **einzeln** im Port nachgeschlagen
   (`grep`) und erst dann als „fehlt“ oder „teilweise“ eingetragen.
3. Bereits dokumentierte Lücken aus §76.2 sind hier nur zusammengefasst, nicht neu
   bewertet.

## 2. Tabelle

| Bereich | Vorlage | Stand im Port | Was fehlt |
|---|---|---|---|
| Podcast-Downloadordner | `localPodcastBrowser.py:choose_download_folder`, Schlüssel `download_folder` (`local_store.py:39`), Menü `podsyncHeader.py:197` | Der Ordner ist fest (`PodcastCatalog::podcast_directory()`); das Menü kann ihn nur **öffnen** (`Window::openPodcastDownloadFolder`) | Ordner **wählen** und je Katalog speichern |
| Podcast-Wiedergabevermerk | `localPodcastBrowser.py:record_completed_play`, `MBListView.py:podcast_conversion_changes_for_track` | `playPodcastEpisode()` spielt ab; `set_listened()` setzt den Vermerk auf der Folge | Wiedergabe in der **PC-Mediathek** vermerken (Wiedergabezähler/zuletzt gespielt) |
| Podcast-Ziehen | `gui/podcastDrag.py` (`begin_episode_drag`, `resolve_episode_drop`) | Kein Drag & Drop von Folgen | Folgen per Ziehen auf Gerät/Playlist legen |
| Playlist-Ordner | `playlistEditor.py:new_folder`, `parent_folder_combo`, `playlistBrowser.py:add_folder_tree` | `PlaylistStore` speichert Payloads unverändert; keine Ordner im Modell und keine Baumansicht | Ordner anlegen, Playlist einem Ordner zuordnen, Baum in der Seitenleiste |
| Player-Oberfläche | `gui/widgets/musicPlayer.py` (45 kB: `setQueueContext`, `setTransportAvailability`, `setPosition`, `setVolumePercent`, …) | `local_player.cpp` (3,8 kB): Start/Stopp der lokalen Wiedergabe | Warteschlange, Transportleiste, Lautstärke, Cover im Player |
| Auswahl-Sync | `gui/widgets/selectiveSyncBrowser.py` (163 kB: `loadCategory`, `loadPCCategory`, `setAllChecked`, `updateCheckStates`, `load_sync_plan`) | `chooseManualTransfer()` = Dateidialog; Sync-Seite zeigt einen Plan | Durchsuchbarer Auswahlbaum vor dem Übertragen |
| iTunesDB-Forensik | `gui/widgets/itunesdbForensics.py` (`generate_byte_walk`, `open_byte_walk_json`) | `device_integrity.cpp` prüft die Datenbank | Interaktive Byte-Wanderung/Strukturansicht |
| Speicher-Browser | `gui/widgets/databaseStorageBrowser.py`, `databaseStorageInspectionDialog.py` (`load_report`, `from_sizes`) | `storage_breakdown`/`storage_report` rechnen einen Bericht | Navigierbarer Speicher-Baum je Ordner |
| Cover vereinheitlichen | `gui/widgets/artworkUnifier.py` (`representative_artwork_variant`, `save_unified_artwork_temp`) | `artwork_authoring`/`artwork_addition` schreiben Cover | Dialog, der je Album ein Cover auswählt und neu schreibt |
| Geräteauswahl | `gui/widgets/devicePicker.py` (27 kB) | `device_scan.cpp` findet Geräte | Gerätekarten mit Diagnose und Auswahl bei mehreren Geräten |
| Sync-Bestätigung/-Zusammenfassung | `gui/syncConfirmation.py:confirm_sync`, `syncSummary.py` | Die Sync-Seite zeigt den Plan, der Lauf startet direkt | Bestätigungsdialog und Abschlussbericht |
| Backup-Erinnerung | `gui/widgets/backupReminder.py`, `infrastructure/backup_reminders.py` (50-Tage-Uhr) | Backups lassen sich anlegen und wiederherstellen | Erinnerungsleiste |
| Benachrichtigungen | `gui/notifications.py` (`notify_sync_complete`, `notify_sync_error`) | Statuszeile im Fenster | System-/Desktop-Hinweis nach einem Lauf |
| „Im Explorer zeigen“ | `gui/system_open.py` (`open_files_with_default_app`, `open_file_with_app_picker`) | `QDesktopServices` für den Downloadordner | Öffnen einer Datei/eines Titels aus der Liste |
| Laufschrift | `gui/widgets/scrollingLabel.py` | Titel werden gekürzt (`ElideRight`) | Laufschrift bei zu langen Titeln |
| Darstellung | `gui/styles.py` (`toggle_theme`, `accent_color`, `font_scale`, `rounded_artwork`, `sharpen_artwork`) | `design.hpp` ist fest; `Erscheinungsbild` schaltet System/Hell/Dunkel über Qt | Akzentfarbe, Schriftgröße, runde/geschärfte Cover |

## 3. Empfohlene Reihenfolge

1. **Podcast-Downloadordner** — klein, sofort sichtbar, schließt eine echte Lücke im
   Podcast-Workflow (die Ordnerwahl fehlt neben dem vorhandenen „Ordner öffnen“).
2. **Sync-Bestätigung + Benachrichtigung** — zwei kleine Stücke, die den Sync-Lauf
   nachvollziehbar machen.
3. **Playlist-Ordner** — größerer Schnitt (Modell, Baum, Seitenleiste), aber die
   Vorlage hat ihn an drei Stellen.
4. **Auswahl-Sync** — der größte verbleibende Baustein (~160 kB Vorlage).

Bewusst **nicht** vorgesehen bleiben die Medien-Pipeline (ffmpeg/fpcalc) und die
Einstellungen dazu; §76.2 begründet das.

## 4. Was der Port bereits abdeckt

Bibliothek (Musik, Podcasts, Hörbücher, Serien, Filme, Videos, Playlists), Suche und
Filter, Detailspalte, Alben-/Künstleransicht, Gerätescan und -karte, Gerätedatenbank
schreiben (Musik/Fotos/Podcasts/Playlists), Sync-Policy, Vorschau und Ausführung,
Playlist-Commit, Smart-Playlist-Auswertung inklusive Vorschau (§90), Tag-Normalisierung,
Backups (anlegen/wiederherstellen/löschen), Fotos importieren/löschen, Podcast-Abos
importieren (OPML/XML), Podcast-Download mit Fortsetzung und Weiterleitungen,
Speicherbericht, Einstellungsseite mit den in §76.1 genannten Schaltern.
