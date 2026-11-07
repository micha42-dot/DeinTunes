# Podcast-Abos: Auswahl hervorheben, Aktualisieren unter die Liste

Nutzermeldung: „Können wir es mit einer farbigen Hinterlegung etwas deutlicher machen,
welcher Podcast aus der Sidebar gerade ausgewählt ist? Und das Feed-Aktualisieren direkt
unter die Liste mit den Podcasts packen?“

## 1. Auswahl der Abo-Liste

Die Liste (`libraryPodcastShows`) zeichnet ihre Zeilen über einen eigenen Delegaten; die
Auswahl kam aus dem Stylesheet (`selection-background-color: surface_raised`) und lag damit
nur eine Stufe über dem Listenhintergrund — der ausgewählte Podcast war kaum zu erkennen.

- Der Delegat malt die Zeile jetzt selbst: ausgewählt = Akzentfarbe mit 30 % Deckkraft,
  gerundet, plus ein 3-px-Akzentbalken am linken Rand; unter dem Cursor 12 % Deckkraft.
- Der Text nutzt die normale Textfarbe statt der weißen Auswahlfarbe des Sheets: der Ton
  bleibt hell, und in der hellen Palette wäre weiße Schrift darauf nicht lesbar.
- Die Liste verfolgt die Maus (`setMouseTracking`), damit die Zeile unter dem Cursor schon
  vor dem Klick reagiert.

## 2. „Aktualisieren“ unter der Abo-Liste

Die Schaltfläche `podcastPageRefresh` stand in der Werkzeugleiste oben auf der Seite, weit
weg von den Feeds. Sie sitzt jetzt direkt unter der Abo-Liste im linken Bereich.

- Damit die Liste dort auch im Gerätepfad erreichbar ist, zeigt `setPage(kPagePodcasts)`
  den Abo-Bereich des linken Fensters; der Ortsbalken nennt „Auf diesem PC › Podcasts“ bzw.
  „Auf diesem iPod › Podcasts“. Jede andere Seite stellt die Kategorienliste wieder her
  (`openLibraryCategory`, `setPage(kPageDevice)`).
- Die volle Beschriftung passte nicht in die 248 px breite Leiste: `ui-shots --check` meldete
  `CUT-HORIZONTAL` (Hinweis 271 px, Platz 224 px). Die Schaltfläche heißt deshalb
  „Aktualisieren“/„Refresh“ und trägt „Alle Feeds aktualisieren“ als Tooltip.

## Nachweis

- `qt_window_tests`: die Schaltfläche liegt im selben Elternteil unterhalb der Liste
  (Prüfung über `y` und Listenunterkante), und die Podcastseite zeigt ihren Abo-Bereich
  auch, wenn sie über die Gerätezeile geöffnet wurde. Vor der Änderung schlugen beide
  Prüfungen fehl.
- `ui-shots`: die Gerätedatei der Vorschau enthält jetzt zwei Abos, damit die Podcastseite
  mit Liste, Auswahl und Abo-Aktionen gerendert wird; `--check de` und `--check en` melden
  **0 Befunde**.
- `ctest`: 69 von 69.
