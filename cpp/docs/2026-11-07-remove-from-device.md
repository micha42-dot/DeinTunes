# §92 — „Vom iPod entfernen…“ im Kontextmenü der Gerätelisten

**Befund.** Auf den Inhalten des iPods gab es kein Löschen über das Kontextmenü:

- Die **Titelliste** des Geräts (`trackTable`) öffnete per Rechtsklick nur „Kopieren“
  (`window.cpp`), während die PC-Bibliothek daneben ein volles Menü hatte. Das Entfernen
  lag allein unter *Geräte ▸ Verwaltung ▸ Titel vom iPod entfernen…*, und es arbeitete
  nur auf der **aktuellen** Zeile — obwohl die Liste Mehrfachauswahl erlaubt
  (`ExtendedSelection`). Die Vorlage entfernt genau die Auswahl und beschriftet den
  Eintrag mit ihrer Größe (`trackContextMenu.py:261-272`: „Remove N Track(s) from iPod“).
- Die **Podcastseite** auf dem Gerät bot nur „Ausgewählte Abonnements beenden…“ an —
  das beendet das Abo im Katalog, nicht den Inhalt des iPods. Die Vorlage zeigt dort
  „Vom iPod entfernen…“ für eine Folge und für eine ganze Sendung
  (`podcastTree.py:216-218`, `delete_requested`).

**Umsetzung.**

| Teil | Verhalten |
|---|---|
| `Window::removeTracksFromDevice(ids, what)` | gemeinsamer Weg für Titel und Podcasts: **ein** Entwurf (`ipod::prepare_media_removal`) für alle Kennungen, **eine** Rückfrage, die die Auswahl benennt, **ein** Commit (`ipod::commit_removal`), danach `openDatabase()` → `updateHeading()` → `syncPodcasts()`/`reconcilePodcasts()` (die Folgenzustände im Katalog ziehen mit) |
| `Window::removeSelectedTracks()` | sammelt **alle** gewählten Zeilen (dedupliziert); Beschriftung „N ausgewählte Titel“ bzw. der Titel bei einer Zeile |
| Kontextmenü der Titelliste | Zeile unter dem Cursor wird zur Auswahl (bestehende Mehrfachauswahl bleibt), dann „Kopieren“, Trennlinie, Entfernen — nur wenn ein **Geräte**index offen ist, nicht bei einem PC-Index |
| `removeTrack`-Beschriftung | folgt der Auswahl: „Titel vom iPod entfernen…“ / „2 Titel vom iPod entfernen…“ (auch im Geräte-Menü, weil `updateDeviceActions()` bei jeder Auswahländerung läuft) |
| Podcastseite, Gerätepfad | neue Aktion `podcastDeviceRemoveAction`: „Vom iPod entfernen…“ (Folgenzeile) bzw. „Sendung vom iPod entfernen…“ (Sendungszeile). Sie hängt nur am Kontextmenü des Baums — das Podcast-Menü der Vorlage hat keinen solchen Eintrag |
| Umfang einer Sendung | `removeSelectedPodcastEpisodes()` nimmt je gewählter Zeile die `ipod_db_track_id` der Folge(n); bei einer Sendungszeile alle Folgen, die wirklich auf dem Gerät liegen. Ist keine dabei: „Keine der gewählten Folgen liegt auf dem iPod.“ |
| PC-Katalog | unverändert „Ausgewählte Abonnements beenden…“ (die Abo-Verwaltung des PCs) |

**Nachweis.**

- `qt_window_tests` (Geräteabschnitt): das Entfernen ist bei gewählter Gerätezeile
  aktiv, seine Beschriftung nennt eine Zeile bzw. „2 Titel“, und
  `podcastDeviceRemoveAction` existiert, gehört aber **nicht** zum Podcast-Menü
  (die Menüreihenfolge der Vorlage bleibt damit unverändert geprüft).
- `ctest`: **69 von 69**; `ui-shots --check de|en`: 0 Befunde (das Menü selbst wird
  nicht gerendert, die Aktion erscheint aber im Dump nicht als totes Element).

**Grenzen.**

- Eine Rückfrage gilt der ganzen Auswahl; es gibt keinen Papierkorb — die Dateien werden
  gelöscht, die Sicherung auf dem Gerät bleibt (wie bisher).
- Der Entwurf lehnt eine Datenbank ab, die sich nicht neu schreiben lässt, und meldet
  den Grund (`UserError`); geschrieben wird in diesem Fall nichts.
- Das Entfernen einer Sendung löscht die **Folgen auf dem iPod**, nicht das Abo im
  PC-Katalog — dafür bleibt „Ausgewählte Abonnements beenden…“ zuständig.
