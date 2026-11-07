# C++-Desktop: Ausarbeitungen

`cpp/DESKTOP-PLAN.md` ist der nummerierte Gesamtindex der Portierung; Code-Kommentare
verweisen auf seine Abschnittsnummern (`DESKTOP-PLAN.md §77`). Eine größere Änderung legt
ihre Ausarbeitung als eigene Datei hier ab und bekommt im Plan einen Abschnitt, der auf
diese Datei zeigt:

- [2026-11-07-review-fixes.md](2026-11-07-review-fixes.md) — §84: die acht Befunde der
  Prüfung vom 7. November 2026 (Leistenbreiten, i18n, Cover-Pipeline, Text-/Höhen-Cache,
  `reconcile()`, Qt-Mindestversion und Toolchain, CI, `window.cpp`).
- [2026-11-07-podcast-page-height.md](2026-11-07-podcast-page-height.md) — §85: die
  Podcastliste füllt die Inhaltsfläche (vorher endete sie nach der Hälfte der Höhe).
- [2026-11-07-podcast-pane-selection.md](2026-11-07-podcast-pane-selection.md) — §86: die
  Abo-Liste hebt den ausgewählten Podcast farbig hervor, „Aktualisieren“ sitzt darunter.
- [2026-11-07-podcast-download-redirect.md](2026-11-07-podcast-download-redirect.md) — §87:
  der Download folgt einer 302-Weiterleitung, statt sie als Antwort zu melden.
- [2026-11-07-podcast-device-view.md](2026-11-07-podcast-device-view.md) — §88: Podcasts
  auf dem iPod sind eine schlichte Liste aller Abos, „Auf diesem PC“ bleibt Sidebar.
- [2026-11-07-sidebar-title-fit.md](2026-11-07-sidebar-title-fit.md) — §89: Titel und
  Folgenzahl der Abo-Liste passen in die 248 px breite Leiste; das Layout-Gate kennt
  dafür den Befund `SCROLL-HORIZONTAL`.
- [2026-11-07-smart-playlist-editor.md](2026-11-07-smart-playlist-editor.md) — §90:
  „Intelligente Playlist“ zweispaltig wie die Vorlage, mit Spaltenköpfen, Anzeige­
  reihenfolge und einer Vorschau, die die Treffer wirklich ausrechnet.
- [2026-11-07-python-parity-gaps.md](2026-11-07-python-parity-gaps.md) — §91:
  Bestandsaufnahme, welche Funktionen der Python-Vorlage der Port noch nicht hat.
- [2026-11-07-remove-from-device.md](2026-11-07-remove-from-device.md) — §92:
  „Vom iPod entfernen…“ im Kontextmenü der Geräteliste und des Podcastbaums, für die
  ganze Auswahl.
- [2026-11-07-smart-playlist-itunes-check.md](2026-11-07-smart-playlist-itunes-check.md) —
  §93: Abgleich der intelligenten Wiedergabelisten mit iTunes (Quellen, Übereinstimmungen
  und die zwei gefundenen Fehler: Umkehr-Sortierungen, fehlende Negation des Bereichs).
- [2026-11-07-podcast-device-shows.md](2026-11-07-podcast-device-shows.md) — §94: die
  Podcastseite des iPods listet alle Sendungen, die auf dem Gerät liegen, nicht nur die
  Abos aus der Abo-Datei.
- [2026-11-07-podcast-device-page-controls.md](2026-11-07-podcast-device-page-controls.md) —
  §95: auf dem Gerät keine Seiten („Mehr laden“/„Alle Folgen laden“) und kein Feed-Abruf.
- [2026-11-07-podcast-download-ring-and-loaded-view.md](2026-11-07-podcast-download-ring-and-loaded-view.md) —
  §96: ein sich füllender Ring am ladenden Titel und die vierte Ansicht „Geladene Podcasts“.
- [2026-11-07-transfer-progress-strip.md](2026-11-07-transfer-progress-strip.md) — §97: der
  Fortschritt einer iPod-Übertragung steht als Streifen über den Seiten statt als
  12-Pixel-Balken in der Statuszeile.
- [2026-11-07-location-bar-removed.md](2026-11-07-location-bar-removed.md) — §98: die
  Brotkrumen-Leiste über dem Inhalt ist entfernt; Seitenleiste und Seitentitel genügen.
- [2026-11-07-podcast-artwork-cropped.md](2026-11-07-podcast-artwork-cropped.md) — §99: die
  Podcast-Cover saßen in zu kleinen Zeilen (64 px Bild in 40 px Zeile, 32 px in 28 px) und
  wurden zweimal gezeichnet; Baum, Abo-Liste und Titelliste malen sie jetzt einmal, passend
  groß.
- [2026-11-07-artwork-metrics-and-paint-helper.md](2026-11-07-artwork-metrics-and-paint-helper.md)
  — §100: Bildgrößen und Zeilenhöhen stehen als benannte Metriken in `design.hpp`, die
  Malhilfe `take_item_decoration()` ersetzt drei gleiche Blöcke, die Abo-Liste misst und
  baut schneller auf.
- [2026-11-07-podcast-notes-text-budget.md](2026-11-07-podcast-notes-text-budget.md) — §101:
  „Metadata exceeds device text budget“ beim Laden einer Folge: die Prüfung verglich mit dem
  ungekürzten Text, obwohl der Codec wie die Referenz auf 4096 Zeichen kürzt.
- [2026-11-07-episode-notes-not-cut.md](2026-11-07-episode-notes-not-cut.md) — §102: die
  Inhaltsangabe unter einer aufgeklappten Folge wird umbrochen und wächst bis 220 px wie in
  der Referenz; „mehr“ zeigt den Rest statt ihn abzuschneiden.
- [2026-11-07-duplicate-tracks-on-device.md](2026-11-07-duplicate-tracks-on-device.md) — §103:
  doppelte Titel kamen von überlappenden Ordnern im Sync (dieselbe Datei mehrfach in der
  Hinzufügen-Liste); `additions()` meldet sie jetzt einmal.
- [2026-11-07-feed-poll-button-centred.md](2026-11-07-feed-poll-button-centred.md) — §104:
  der „Aktualisieren“-Knopf unter der Abo-Liste steht mittig in einer eigenen Zeile und trägt
  die Akzentfarbe.
- [2026-11-07-feed-poll-progress.md](2026-11-07-feed-poll-progress.md) — §105: die
  Beschriftung des Knopfes sitzt jetzt wirklich mittig (Stylesheet-Spezifität), und während
  „Alle Feeds aktualisieren“ läuft, zeigt der Knopf selbst den Fortschritt (Feeds erledigt,
  gesamt, laufende Sekunden).
- [2026-11-07-device-podcasts-and-paging.md](2026-11-07-device-podcasts-and-paging.md) — §106:
  die Podcastseite des iPods zeigt wieder alle Sendungen des Geräts (auch bei offenem
  PC-Index) und blendet „Mehr laden“/„Alle Folgen laden“ sofort aus.
- [2026-11-07-device-playlist-list.md](2026-11-07-device-playlist-list.md) — §107: „Playlists“
  auf dem iPod zeigt jetzt alle Wiedergabelisten des Geräts in einem eigenen Bereich neben
  der Titelliste (vorher öffnete die Zeile nur die erste Liste des versteckten Quellenbaums).
- [2026-11-07-visual-polish.md](2026-11-07-visual-polish.md) — §108: port-eigene, ruhigere
  Optik (native Buttons, keine Zebra-Streifen, mehr Luft, Seitentitel-Hierarchie).







Konvention: Befund, Umsetzung und Nachweis (Befehle, Zahlen, Grenzen) je Punkt. Zahlen aus
`ctest`, `ui-shots` und den Parity-Skripten gehören dazu; ein Abschnitt ohne Nachweis gilt
als offen.
