# §96 — Lade-Fortschritt in der Zeile und die Ansicht „Geladene Podcasts“

Zwei Wünsche: eine Illustration (Balken oder sich füllender Kreis), solange eine Folge
lädt, und „Geladene Podcasts“ als eigenes Auswahlkriterium neben „Podcastreihen“ und
„Neueste Podcasts“.

## 1. Der Ring in der Zeile

Bisher gab es nur den Fortschrittsbalken über der Liste (`podcastProgress`) und den
Prozenttext in der Statuszeile — beides weit weg von der Folge, die gerade lädt.

- **Modell** (`PodcastTreeModel`): neue Rolle `ProgressRole` mit `-1` (kein Download),
  `-2` (läuft, Größe unbekannt) oder `0…1000` (Anteil in Promille).
  `setTransferProgress(feed, episode, per_mille)` merkt sich genau eine Zeile und schickt
  `dataChanged` nur für die alte und die neue Zeile — kein Neuaufbau der Liste, obwohl der
  Poll alle 120 ms läuft. `replace()` setzt den Fortschritt zurück.
- **Fenster** (`pollPodcasts()`): solange `PodcastProgress` einen Download meldet, wandern
  `feed`, `episode` und `received/total` in das Modell; endet die Aufgabe, wird der Ring
  gelöscht. Läuft etwas anderes (Feed-Abruf, Speichern), bleibt die Liste ringfrei.
- **Delegat** (`PodcastRowDelegate::paintTransferRing`): statt des Play-/Download-Knopfs
  zeichnet die Karte einen Ring — blasse Spur, der Anteil als Bogen ab 12 Uhr im
  Akzentton, darunter eine kleine Scheibe, damit ein langer Titel nicht durch den Ring
  läuft. In der Baumzeile sitzt der Ring am rechten Rand, und der Text bekommt den Platz
  abgezogen. Unbekannte Größe (`-2`) zeigt einen Viertelring als „läuft“-Zeichen.
- Der Balken über der Liste bleibt: er zeigt den Lauf auch dann, wenn die Zeile gerade
  aus dem Sichtbereich gescrollt ist.

## 2. „Geladene Podcasts“ als vierte Ansicht

- `PodcastPresentation::loaded`: eine flache Liste (Karte wie „Ungespielt“, mit Sendungsname,
  Datum und Länge) der Folgen, deren **Datei vorliegt** — heruntergeladen auf diesem PC
  oder bereits auf dem Gerät (`status` `downloaded`/`on_ipod` oder gesetzter
  `downloaded_path`). Neueste zuerst, wie die Liste „Neueste Podcasts“; die drei
  Tabellenspalten sind dort ausgeblendet, weil die Karte sie schon nennt.
- Bedienung: Knopf `podcastModeLoaded` („Geladene Podcasts“) in der Zeile der
  Ansichts-Knöpfe, zusätzlich der Eintrag `podcastLoaded` im Ansicht-Menü (dieselbe
  Gruppe wie „Podcastreihen“/„Neueste Podcasts“, mit dem Öffnen des Katalogs freigeschaltet).
- Die Zeile der Ansichts-Knöpfe ist jetzt ein **FlowLayout** (`flow_layout.hpp`, wie die
  Referenz es für ihre Feed-Einstellungen nutzt): bei drei deutschen Beschriftungen passt
  die Zeile auf der 702 px breiten Seite gerade eben — auf einer schmaleren bricht sie um,
  statt eine Beschriftung abzuschneiden. Der Fenstertest, der abgeschnittene Texte meldet,
  hatte die gequetschte Schaltfläche (`218 < 254`) sofort angezeigt.

## 3. Nachweis

- `podcast-show-tree` (`podcast-tree-tests`): die Ansicht „Geladen“ listet genau die zwei
  verfügbaren Folgen (`B0` auf dem iPod, `A0` heruntergeladen), neueste zuerst, mit
  Sendungsnamen und ohne Kinder; `ProgressRole` ist `-1`, wird nach
  `setTransferProgress(1, 0, 500)` zu `500` (andere Zeilen bleiben `-1`), `-2` erreicht
  den Delegaten, und das Zurücksetzen löscht den Ring.
- `qt_window_tests`: der Knopf `podcastModeLoaded` ist sichtbar, schaltet die Liste auf
  `PodcastPresentation::loaded`, markiert sich als aktive Ansicht und listet auf dem
  Gerätefixture Folgen; „Podcastreihen“ führt zurück. Der Test, der abgeschnittene Texte
  meldet, ist mit der neuen Schaltfläche grün.
- `ui-shots --fixture`: im Dump stehen die drei Knöpfe in einer Zeile mit ihrer vollen
  Breite (`podcastModeShows 182`, `podcastModeLatest 218`, `podcastModeLoaded 230`), das
  Gate meldet 0 Befunde; `ctest` **69 von 69**.

## 4. Grenzen

- Es läuft immer nur ein Download (der Katalog hat eine Aufgabe zur Zeit), also gibt es
  auch nur einen Ring.
- Bei unbekannter Größe pulsiert nichts: der Viertelring ist statisch. Eine Animation
  bräuchte einen eigenen Timer je Zeile.
- „Geladen“ ist kein Filter über einer der anderen Ansichten, sondern eine eigene Liste —
  wie „Neueste Podcasts“ und „Ungespielt“.
