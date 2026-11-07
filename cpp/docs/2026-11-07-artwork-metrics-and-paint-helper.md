# §100 — Zahlen an einer Stelle, eine Malhilfe, weniger Arbeit pro Zeile

**Befund (Durchsicht nach §99).** Der Fehler aus §99 war kein Zufall: dieselben Pixelwerte
standen in drei Dateien (`window.cpp`, `podcast_row_delegate.hpp`, Test) und liefen
auseinander — 64 px Bild in 40 px Zeile, 32 px Bild in 28 px Zeile. Beim Aufräumen fielen
vier weitere Stellen auf:

1. Das Leeren der Stiloption stand dreimal wortgleich im Code (Zeilen-Zeichner,
   Karten-Zeichner, Abo-Liste).
2. `LibraryPodcastDelegate::sizeHint()` rief die Basisklasse auf, nur um das Ergebnis
   danach auf eine feste Größe zu stutzen — die Basis vermaß dafür den vollen Showtitel,
   den die Zeile nie zeigt (sie kürzt selbst).
3. `library_podcast_shows_` lief mit `setUniformItemSizes(false)`, obwohl jede Zeile
   exakt 48 px hoch ist; Qt fragte also für jedes Element erneut den Delegate.
4. `refreshPodcastShowList()` leerte und füllte die Liste ohne `setUpdatesEnabled(false)`;
   jede neu eingefügte Zeile konnte eine Neuberechnung des Layouts auslösen.

Dazu zwei Kleinigkeiten: die PC-Liste (`libraryTable`) hatte gar keine Symbolgröße — sie
zeigt dasselbe Modell wie die Geräteliste, also dieselbe Artwork-Spalte, und hätte das
Bild in seiner eigenen Pixmap-Größe gezeichnet. Und der Fensteraufbau rief
`applyColumnLayout()` zweimal hintereinander auf.

**Umsetzung.**

- `design.hpp` (namespace `style::design`) trägt jetzt die Bildgrößen mit ihrer
  Referenzstelle: `ART_THUMB_SIZE` (MBListView.py:635), `ART_ROW_HEIGHT` (:2025),
  `TEXT_ROW_HEIGHT`, `PODCAST_TREE_ICON` (podcastTree.py:81), `PODCAST_ROW_ICON`
  (podcastShowDelegate.py:49), `PODCAST_CARD_ICON`, `PODCAST_FEED_ICON`
  (podcastBrowser.py:1837) und `PODCAST_FEED_ROW_HEIGHT`. `window.cpp` und der
  Zeilen-Zeichner lesen nur noch diese Namen; die Abo-Liste zeigt damit 36 px wie die
  Referenz (vorher 34).
- `item_delegate.hpp` (neu, header-only): `take_item_decoration()` leert Text und Bild der
  Stiloption und gibt das Bild zurück — die drei Malstellen rufen es auf.
- `LibraryPodcastDelegate::sizeHint()` gibt `QSize(kFitWidth, PODCAST_FEED_ROW_HEIGHT)`
  zurück; die Liste nutzt `setUniformItemSizes(true)`.
- `refreshPodcastShowList()` schaltet die Neuzeichnung für die Dauer des Umbaus ab.
- `library_table` bekommt `setIconSize(ART_THUMB_SIZE)`.
- Der Fensteraufbau setzt erst `content(music)`, dann `applyShowArtworkSetting()` — ein
  Spaltenumbau und ein Layoutdurchlauf statt zwei.

**Nachweis.**

- `ctest` **69 von 69** (unverändert, inklusive der §99-Rendermessung).
- `ui-shots --check de` und `--check en`: je **0 Befunde**; die 36-px-Cover und die 36-px-
  Zeilen erzeugen kein neues CUT/SQUASHED.
- Der CI-Weg (`scripts/build_cpp_desktop.ps1 -Configuration Release -BuildPath
  cpp/build-Qt-Release`) läuft durch: Konfiguration, Bau, `ctest`, alle Parity-Skripte
  gegen die Python-Referenz und die Laufzeitprüfung der Deployment-Kopie.

**Grenze / nächste Kandidaten (geschätzt, nicht geändert).**

- `refreshPodcastViews()` hält den Katalog zweimal im Speicher: `feeds()` liefert eine
  Kopie, `podcast_feeds_->replace(feeds)` kopiert sie ein zweites Mal, der Baum bekommt
  sie per `std::move`. Bei 61 Abos mit 23.259 Folgen sind das grob 2 × 12 MB
  Allokation pro Aktualisierung. Eine gemeinsame `shared_ptr<const vector<PodcastFeed>>`-
  Momentaufnahme für beide Modelle würde eine Kopie sparen; sie berührt aber
  `PodcastFeedModel` und `PodcastTreeModel` samt Tests, deshalb bleibt sie offen.
- Der Podcast-Dock (`podcastDock`) ist dauerhaft verborgen, seine beiden Tabellen liefern
  aber weiterhin die Auswahl für die Zeilenaktionen. Ein Rückbau wäre Aufräumen, kein
  Fehler — und braucht dieselbe Sorgfalt wie §92.
