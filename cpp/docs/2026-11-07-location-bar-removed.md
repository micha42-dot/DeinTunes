# §98 — Die dünne Brotkrumen-Leiste über dem Inhalt entfällt

**Befund (Nutzermeldung).** Zwischen Menü und Inhaltsbereich lag eine schmale Leiste, die
nur wiederholte, was ohnehin klar war — „Auf diesem PC › Podcasts“, „Musik“ und so weiter.
Sie stammte aus `window_layout.py:60` (`libraryChrome`), wo sie den Pfad der angezeigten
Sammlung nennt; im Port stand sie zusätzlich zur Seitenleiste (die die Kategorie bereits
markiert) und zum Seitentitel (`viewTitle`, `podcastPageTitle`).

**Umsetzung.**

- Das Widget `locationBar` und seine Texte sind entfernt: das Erzeugen im Inhaltsbereich,
  die vier Stellen, die seinen Text setzten (`openDeviceCategory()`,
  `openLibraryCategory()`, `showCategory()`, `showPodcastPane()`).
- `design.hpp`: die Regel `#locationBar` und die beiden nur dort benutzten Konstanten
  (`LOCATION_BAR_HEIGHT`, `LOCATION_BAR_MARGIN_V`) sind weg.
- Die Seiten beginnen direkt unter der Menüleiste; der Inhaltsbereich gewinnt die 28 px der
  Leiste (samt ihren 4-px-Rändern) zurück.

**Nachweis.**

- `qt_window_tests`: `findChild<QLabel*>("locationBar") == nullptr` an der Stelle, an der
  der Podcast-Pfad geprüft wurde; die Prüfung „Inhaltsbereich vorhanden“ hängt nicht mehr
  an der Leiste; die Geräte-Kategorie wird jetzt über den Seitentitel geprüft
  (`viewTitle == "Music"`), der sie ohnehin nennt.
- `ui-shots --fixture`: der Dump führt keine `locationBar` mehr, die Seiten stehen direkt
  unter dem Kopf; das Gate meldet **0 Befunde** in `de` und `en`; `ctest` **69 von 69**.
- Messung aus dem Fenstertest: Der Podcast-Bereich beginnt bei `y=0` des Inhaltsbereichs
  (vorher stand dort die Leiste); die Seitenfläche wächst um die eingesparten 28 px, wenn
  kein Übertragungsstreifen (§97) sichtbar ist.

**Grenze.** Der Pfad ist damit nur noch an zwei Stellen ablesbar: an der markierten Zeile
der Seitenleiste und am Seitentitel. Für die Podcasts steht die Quelle zusätzlich im
Hinweistext der Seite („Abos dieses PCs“ / „Abos des geöffneten Geräts“).
