# §99 — Podcast-Cover wurden oben und unten abgeschnitten

**Befund (Nutzermeldung).** „Es sieht aus, als wäre auf der linken Seite oben und unten
etwas rausgebissen“ — gemeint sind die Cover links in den Podcast-Zeilen. Dafür gab es zwei
Ursachen, beide Male fehlte eine Zeile der Referenz:

1. Der Podcast-Baum (`podcastPageTree`) hatte keine Symbolgröße. Ohne sie nimmt der Stil die
   Größe des Symbols selbst — `podcastIcon()` skaliert auf 64 px. Eine Sendungszeile ist aber
   40 px hoch (`podcastTree.py:179`), also ragte das Cover 12 px oben und unten heraus und
   wurde an der Zeile abgeschnitten. Die Referenz setzt die Größe ausdrücklich:
   `podcastTree.py:81: self.setIconSize(QSize(32, 32))`.
2. Die Zeichner malten das Cover zweimal. `initStyleOption()` legt das Symbol in die
   Stiloption, `drawControl(CE_ItemViewItem)` malt es damit — und der Delegate malte es
   danach noch einmal an seiner eigenen Position (in der Abo-Liste 2–3 px daneben, also als
   doppelter Rand sichtbar). Die Referenz räumt die Option vorher auf:
   `podcastShowDelegate.py:34-38: opt.icon = QIcon()` und
   `MBListView.py:736-737: item_option.icon = QIcon(); features &= ~HasDecoration`.

Dieselbe Ursache traf die Titelliste: 32 px Cover in 28 px hohen Zeilen. Die Referenz gibt
der Zeile `ART_THUMB_SIZE + 4` = 36 px (`MBListView.py:635`, `:2025`) und schaltet die
Spalte über „Artwork in der Titelliste anzeigen“ (`show_art_in_tracklist`).

**Umsetzung.**

- `window.cpp`: `podcast_tree_view_->setIconSize(QSize(32, 32))` (podcastTree.py:81).
- `PodcastRowDelegate::paint()`/`paintCard()` und `LibraryPodcastDelegate::paint()`: das
  Symbol wird aus der Stiloption genommen (`background.icon = QIcon()` und
  `features.setFlag(HasDecoration, false)`) und genau einmal gezeichnet — 32 px in der
  Zeile, 44 px in der Karte, 34 px in der Abo-Liste.
- `window.cpp`: die Konstanten `kTrackRowHeight = 28` und `kTrackRowHeightWithArtwork = 36`;
  `applyShowArtworkSetting()` setzt die Zeilenhöhe passend zur Spalte, und der Aufbau des
  Fensters ruft diese Funktion statt `setArtwork()` getrennt zu setzen. Damit gilt die
  Regel auch beim Umschalten der Einstellung, nicht nur beim Start.

**Nachweis.**

- `qt_window_tests`, neuer Block „the artwork of a podcast row“: ein 64-px-Cover liegt in
  einem `QTreeView` mit `PodcastRowDelegate`; gerendert werden beide Zeilenarten (Sendung
  40 px, Folge 60 px). Beide zeigen das Cover 32 px breit und 32 px hoch, also nichts
  abgeschnitten, und in der Folge-Zeile beginnt es exakt auf dem 6-px-Rand der Zeile — kein
  zweiter Abdruck links davon. Dazu die Größen am Fenster selbst: `podcastPageTree` 32 px,
  `libraryPodcastShows` 34 px, Zeilenhöhe der Titelliste 36 px bei sichtbarer
  Artwork-Spalte (28 px ohne).
- `ctest` **69 von 69**, `ui-shots --check de` und `--check en` je 0 Befunde (die höheren
  Zeilen erzeugen kein neues CUT/SQUASHED).

**Grenze.** Auf der Podcastseite des iPods bleiben die Cover weiterhin aus (bewusste
Entscheidung aus §88); sie erscheinen im PC-Katalog, in der Abo-Liste und in der Titelliste.
Die Thumbnails der Titelliste kommen unverändert aus der ArtworkDB des Geräts.
