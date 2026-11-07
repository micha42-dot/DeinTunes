# §108 — Ruhigere Optik: native Buttons, keine Zebra-Streifen, mehr Luft

**Befund (Nutzer-Feedback).** Die Optik wirkte „altbacken“: kantige, selbst gemalte
Button-Flächen statt nativem Stil, enge 4–8-px-Abstände, zebra-gestreifte Listen,
kleine Seitenränder, flache Typografie-Hierarchie.

**Umsetzung (port-eigene Optik, vom Nutzer so gewählt).**

- `design.hpp`: Das Stylesheet malt Buttons nicht mehr selbst (keine `background`-/
  `border`-/`hover`-Farben, kein eigener Fokus) — es setzt nur Geometrie
  (`padding`, `font-size`), den Rest malt der Stil (wie die Vorlage in
  `styles.py:643`: „leave control painting … to Qt“). Einzige Ausnahme bleibt der
  Feed-Poll-Knopf (`FeedPollButton`), dessen Fortschrittsbalken per `paintEvent`
  gezeichnet wird. Neu: Seitentitel-Regel (14 pt, fett), Status-/Hint-Texte
  sekundär + kleiner, Kopfzeile ruhiger (kleinere graue Schrift, mehr Padding),
  Splitter-Griff 1 px mit Akzent bei Hover. Die Tokens weichen bewusst von der
  Vorlage ab: Seite 20 statt 16, Zeilen 36 statt 32, Radien 8/12 statt 6/8.
- Listen: `setAlternatingRowColors(false)` überall (Geräte-, PC-, Podcast-, Feed-,
  Dialog-Listen); stattdessen dezentes Hover (`surface_hover`) und Selektion in
  Akzent — wie `table_css()` der Vorlage.
- Abstände: Seitenränder/Spacings auf `PAGE_MARGIN`/`CONTROL_GAP`-Tokens
  umgestellt (vorher verstreute `12, 8`-Literale); Zeilenhöhen 24 → 28
  (`LIST_ROW_HEIGHT`); Kategorie-/Befehlszeile der Sidebar: freie Fläche geht an
  den breiteren Knopf („iPod auswählen“), sodass kein Label unter seinen Hint
  gerät (vorher: `CUT-HORIZONTAL` im Gate); Sync-Seiten-Knöpfe auf 9 pt, damit
  „Playlist-Vorschau…“ passt; Suchfeld der Bibliothek 220 → 140 px Mindestbreite.
- `sidebar.cpp`: lokale `setStyleSheet`-/`setFont`-Tweaks der Befehlsgruppe und
  des „Neu einlesen“-Knopfs entfernt — sie gelten jetzt aus dem Sheet.
- `qt_window_test.cpp`: Höhen-Breitentoleranz der Podcastseite an das neue
  `PAGE_MARGIN` gebunden (vorher hart `2 * 12`); Prüfung läuft ungültig-Code-pfadfrei
  (neuer `#include "design.hpp"`).

**Nachweis.**

- `ctest` **69 von 69**, `ui-shots --check de|en` je 0 Befunde.
- Vorher-/Nachher-Bilder: `ui-shots/01-window-initial.png`,
  `ui-shots/08-track-table.png` (Tofu-Kästchen dort sind nur das fehlende
  Offscreen-Fontpaket der Testumgebung, keine echten Zeichen).

**Grenze.** Schriftfamilie bleibt System-Default („Segoe UI“ auf Windows), keine
neue Font-Abhängigkeit; kein Hell/Dunkel-Umschalter für die Port-Optik — das
Theme-Menü (System/Hell/Dunkel) bleibt wie es ist.