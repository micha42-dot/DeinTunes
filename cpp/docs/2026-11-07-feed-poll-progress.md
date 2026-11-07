# §105 — Der Aktualisieren-Knopf: Beschriftung mittig, und er zeigt den Fortschritt

**Befund (Nutzermeldung).** Nach §104 stand der Knopf zwar mittig unter der Abo-Liste, sein
**Wort** aber links — und für „Alle Feeds aktualisieren“ gab es keine sichtbare Anzeige, wie
weit der Lauf ist und wie lange er dauert.

**Ursache der Beschriftung.** Die Leisten-Regel `#podsyncLibrary QPushButton` setzt
`text-align: left`; nach den Regeln von Qt-Stylesheets (wie CSS) ist ein Nachfahren-Selektor
mit einer ID (`#a T` = 101) höher gewertet als eine einzelne ID (`#b` = 100). Die Regel aus
§104 verlor also gegen die Leiste. Sie heißt jetzt `#podsyncLibrary #podcastPageRefresh`
(zwei IDs) und gewinnt.

**Fortschritt.** Die Vorlage meldet den Lauf nur als Text („Refreshing {v0} feeds…“,
podcastBrowser.py:2600); der Port hatte `PodcastProgress` bisher nur beim Download gefüllt.
Jetzt meldet `PodcastCatalog::refresh_all()` nach jedem Feed `received`/`total` (Feeds
erledigt / Feeds zu aktualisieren), und der Knopf wird selbst zum Fortschrittsbalken:

- `FeedPollButton` (window.cpp) zeichnet während eines Laufs seinen eigenen Hintergrund in
  der Akzentfarbe, den erledigten Anteil heller (`accent_light`) und die Beschriftung
  zentriert. Damit bleibt die Anzeige auch lesbar, während das Stylesheet den Knopf als
  „deaktiviert“ grau färben würde.
- Die Beschriftung lautet während des Laufs „Aktualisiere… 3/12 · 7 s“ (Feeds erledigt,
  gesamt, laufende Sekunden) und danach wieder „Aktualisieren“.
- `pollPodcasts()` schiebt die Werte alle 120 ms nach; `take_finished()` setzt den Knopf
  über `resetFeedPollProgress()` zurück. Der Zustand liegt zusätzlich als Qt-Property
  `progressPerMille` (-1 = kein Lauf) am Knopf, damit der Test ihn ohne Kenntnis der
  privaten Klasse lesen kann.

**Nachweis.**

- `qt_window_tests`: der Knopf meldet vor dem Lauf `progressPerMille == -1`; ein Klick
  startet den Lauf (Wert ≥ 0, Beschriftung enthält „/1“), und nach dem Ende steht der Wert
  wieder auf -1 mit der normalen Beschriftung. Dieselben Assertions decken §94/§95 mit ab
  (Geräteseite listet die Sendungen des Geräts, ohne „Mehr laden“/„Alle Folgen laden“).
- `ctest` **69 von 69**, `ui-shots --check de|en` je 0 Befunde.

**Grenze.** Der Balken kennt nur ganze Feeds, nicht die Bytes innerhalb eines Feeds; ein
einzelner großer Feed füllt den Balken also erst am Ende. Ein Abbruch (Esc/„Abbrechen“)
setzt ihn über denselben Weg zurück.
