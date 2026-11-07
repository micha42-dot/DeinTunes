# Prüfbefunde vom 7. November 2026 — Umsetzung

Diese Datei gehört zu `cpp/DESKTOP-PLAN.md` §84. Der Plan bleibt der nummerierte
Gesamtindex (Code-Kommentare verweisen auf seine Abschnitte); die Ausarbeitung einer
größeren Änderung liegt ab jetzt in einer eigenen Datei hier.

## 1. Speicherwerte der rechten Leiste (P1)

`sidebar.cpp` setzte für beide Messwerte `setFixedWidth(88)`. `ui-shots --fixture` meldete
danach „124 GB frei“ (132 px nötig) und „0% belegt“ (108 px nötig) als `CUT-HORIZONTAL`.

- `reserve_value_width()` setzt die Mindestbreite aus einem Drei-Ziffern-Muster der
  aktiven Sprache; den Rest verteilt der Stretch der Kopfzeile.
- Neu ist `ui-shots --check [de|en]`: es baut eine Gerätedatei in einem temporären
  Verzeichnis, läuft alle Seiten ab und endet mit Rückgabecode 3, sobald ein Text
  abgeschnitten ist. Beide Sprachen laufen als `ctest`-Tests
  (`ui-layout-findings-de`, `ui-layout-findings-en`). Ohne Gerät bleibt der Block
  verborgen — genau deshalb war der Befund in der alten Routine unsichtbar.

## 2. i18n: Delegat, gemischte Meldungen, Fehler-Codes

- `PodcastRowDelegate` schrieb „mehr“/„weniger“ fest. Er hat jetzt ein Sprachfeld
  (`english`), das `applyQuickActionsSetting()` aus `retranslate()` setzt; `more_label()`
  liefert Beschriftung und reservierte Breite aus derselben Quelle.
- Die Geräteprüfung baute ihre Details im Worker als fertige Mischtexte („(ohne Titel)“
  neben „needs a guarded rebuild“). Der Worker sammelt jetzt strukturierte
  `IntegrityDetail`-Einträge, `pollIntegrity()` formuliert sie in der aktiven Sprache.
- Neu: `user_error.hpp`/`user_error.cpp` mit `UserError(code, german_text)` und
  `user_error_text(error, english)`. `what()` bleibt der deutsche Text (Tests und
  Protokolle unverändert), die Oberfläche übersetzt über den Code. Umgestellt sind
  Podcast-Katalog („Das Abo existiert nicht mehr.“, „Die Folge existiert nicht mehr.“),
  Übertragung, Download, Playlist-Datei und der Datei-Leser des Fensters; alle
  Anzeigestellen in `window.cpp` rufen `user_error_text()`.
- Bewusst offen: Meldungen, die Dienste über einen `std::string&`-Ausgabeparameter
  liefern (`PodcastCatalog::open`, `cover_art`, `playlist_store`) bleiben einsprachig.

## 3. Cover-Pipeline: Katalog-Cache und Worker

- Kern: `read_artwork_catalog()` liest und parst `ArtworkDB` einmal;
  `read_artwork_preview(root, catalog, id)` liest danach nur den einen `.ithmb`-Shard.
  Vorher parste jeder Treffer die komplette Datenbank neu (mehrere MB pro Zeile).
- Fenster: `artwork_catalog_` ist an (Geräteordner, Dateizeit, Dateigröße) gebunden und
  wird bei Änderung verworfen; der Icon-Cache ist auf 600 Einträge begrenzt.
- Off-Thread: `requestArtworkPrefetch()` dekodiert nach jedem veröffentlichten
  Gerätebestand bis zu 256 fehlende Bilder zu `QImage` (QPixmap und QIcon bleiben im
  GUI-Thread), `pollArtworkPrefetch()` legt sie in den Cache und löst `dataChanged` aus.
  Der synchrone Pfad bleibt als Rückfall, damit eine sofort gezeichnete Zeile nie leer
  wirkt.

## 4. Text- und Höhen-Cache der Podcast-Liste

- `PodcastTreeModel` wandelt die Inhaltsangabe einmal je Folge um (`plain_`,
  `plainDescription()`), statt bei jedem `data()`-Aufruf HTML zu strippen.
- `PodcastRowDelegate` merkt sich die umbrochene Höhe je (Zeile, Breite, Textlänge) in
  `notes_height_`; der „mehr“-Test in `cardGeometry()` und `cardHeight()` teilen ihn.

## 5. `reconcile()` linearisiert

- Neu `build_podcast_track_index()`: die beiden Suchmaps entstehen einmal je Katalog
  statt je Abo; `reconcile_feed(feed, index)` ist die neue Signatur, die Vector-Variante
  bleibt für Einzelaufrufe und Tests.
- `PodcastCatalog::reconcile` gibt den Feed-Vektor per `std::move` zurück (eine Kopie
  weniger).
- Kein zusätzliches Entprellen: mehrfache Änderungen laufen im Fenster über
  `suspend_store(true)` mit einem Abschluss-Schreibvorgang, ein einzelner Wechsel
  schreibt genau einmal.

## 6. Qt-Mindestversion, Toolchain, Pfadkonvertierung

- `find_package(Qt6 6.8 …)` war zu niedrig: der Code braucht
  `QSortFilterProxyModel::beginFilterChange` (Qt 6.9). Jetzt `Qt6 6.9`; geprüft wird
  gegen das gepinnte SDK 6.11.3.
- `DEINTUNES_BUILD_DESKTOP` bricht mit MSVC im Configure-Schritt mit klarer Meldung ab:
  gebaut und getestet wird nur die gepinnte MinGW-13.1.0-Toolchain (§1), ein fremder
  Compiler erzeugte ein ungeprüftes Binary.
- Neu `path_text.hpp` mit `qt_path()` und `fs_path()` (breite Form unter Windows).
  Umgestellt sind die Stellen, die `path::string()` (ANSI) durch
  `QString::fromStdString` (UTF-8) schickten oder umgekehrt: `photo_image.cpp` (3×),
  `podcast_artwork.cpp`, `window.cpp` (2×). `backup_store.cpp` und `storage_report.cpp`
  waren bereits korrekt (`#ifdef _WIN32` mit `fromStdWString`) und bleiben unverändert.

## 7. CI

- `cpp-desktop.yml` ruft jetzt
  `scripts/build_cpp_desktop.ps1 -Configuration Release -Deploy -BuildPath cpp/build-qt-ci`
  auf: alle Parity-Skripte mit Referenzgegenstück (neu: `playcounts`, `device_models`,
  `device_integrity`, `artwork_shard`), danach `windeployqt` und
  `check_cpp_desktop_runtime.py`.
- Das Skript findet Python, CMake, CTest und Ninja auch ohne `.venv` (PATH), damit
  derselbe Ablauf lokal und in der CI gilt.
- Das Layout-Gate läuft als `ctest`-Test (Punkt 1); das fertige `app`-Verzeichnis wird als
  Artefakt `DeinTunes-desktop-windows` hochgeladen.
- Ein toter Prüfblock im Skript („podcast subscription compatibility“ ohne Aufruf) ist
  entfernt.
- `podcast_store_parity.py` prüfte den Rundlauf gegen das Referenzmodell, das die beiden
  Port-Zusätze (`favorite`, `disliked`) nicht kennt. Der Vergleich läuft jetzt über die
  gemeinsamen Schlüssel, die Zusätze werden einzeln geprüft; der Aufruf im Build-Skript
  wertet außerdem sein Ergebnis aus (vorher fehlte dort die `$LASTEXITCODE`-Prüfung, ein
  Fehlschlag blieb unbemerkt).

## 8. `window.cpp` aufteilen

- Neu `window_support.hpp`: die Text- und Pfadhelfer des Fensters an einer Stelle.
- Der Cover-Block (fünf Funktionen, 138 Zeilen) lebt jetzt in `window_artwork.cpp`;
  `window.cpp` bleibt mit 8.828 Zeilen der größte Block und ist durch die ausgelagerten
  Helfer (`window_support.hpp`) für weitere Schnitte vorbereitet.
- Dokumentation: diese Ausarbeitung liegt in einer eigenen Datei, `DESKTOP-PLAN.md` bleibt
  der nummerierte Index, weil Code-Kommentare auf seine Abschnitte verweisen.

## Nachweis

- Build warnungsfrei (`-Wall -Wextra -Wpedantic -Werror`).
- `ctest`: 69 von 69 (neu: `ui-layout-findings-de`, `ui-layout-findings-en`).
- `ui-shots --check de` und `ui-shots --check en`: 0 Befunde (vor der Änderung zwei
  verschiedene).
- `cpp/tests/subscription_import_parity.py`: 13 Fälle grün; die übrigen Parity-Skripte des
  Build-Skripts unverändert grün.
- Kein Gerät geöffnet, keine Mediathek verändert: alle Prüfungen laufen auf erzeugten
  Dateien in temporären Verzeichnissen.

