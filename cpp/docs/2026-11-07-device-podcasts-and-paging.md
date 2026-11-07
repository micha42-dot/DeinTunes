# §106 — Die Podcastseite des iPods zeigt wieder alle Sendungen (und keine Seitenknöpfe)

**Befund (Nutzermeldung).** „Wenn ich auf iPod → Podcasts bin, wird weiterhin nur Machine
Gods als Podcast angezeigt. Und sind weiterhin die Mehr laden und Alle Folgen Laden Buttons
unten.“ Das Gerät trug laut iTunesDB **22 Podcast-Folgen in 10 Sendungen** (Otherworld 7,
Necronomipod 4 + 2, The Daily 2, Machine Gods 2, je 1 für Song of the Day, MAD KINGS,
Somewhere in the Skies, Freak Show, Stay Forever) — angezeigt wurde nur das eine Abo.

**Ursache 1 (fehlende Sendungen).** `Window::reconcilePodcasts()` verlangte, dass der
*angezeigte* Snapshot die Gerätedatenbank ist (`!snapshot_->host_index`). Sobald eine
PC-Sammlung auf dem Schirm war (der Normalfall, bevor man die Podcast-Zeile anklickt),
brach die Abstimmung ab und `device_only_podcast_feeds()` lief nie. Dazu kam die
Reihenfolge: `openPodcasts(true)` öffnete den Gerätekatalog, rief aber selbst keine
Abstimmung; die lief nur beim Kopfzeilen-Update, also **vor** dem Öffnen.

**Ursache 2 (Seitenknöpfe).** `updatePodcastMode()` setzt die Seitengröße
(`episodeLimit(50)` für den PC, `0` für das Gerät), rief aber nie
`updatePodcastEpisodeButtons()`. Die Knöpfe behielten den Zustand der vorigen Seitengröße.

**Umsetzung.**

- `reconcilePodcasts()` nimmt die Gerätedatenbank, egal was die Liste zeigt:
  `snapshot_`, wenn dort ein Gerät liegt, sonst `device_snapshot_`; der Gerätewurzelpfad
  kommt aus `deviceRootOf(source)`, damit Zeitstempel und Play-Counts zur richtigen Datei
  gehören.
- `openPodcasts(true)` stimmt nach dem Öffnen ab — und auch auf dem Pfad „Katalog ist schon
  der des Geräts“ (`reconcilePodcasts()` + `refreshPodcastViews()` + `updatePodcastMode()`
  statt stillem `return`).
- `updatePodcastMode()` ruft `updatePodcastEpisodeButtons()` auf, sodass „Mehr laden“ und
  „Alle Folgen laden“ mit der Seitengröße verschwinden.

**Nachweis.**

- `qt_window_tests`, neuer Block: iPod-Baumfixture mit `subscriptions.json` („Testshow“) und
  einer Gerätedatenbank, die zwei Podcast-Tracks der Sendung „Album“ trägt; danach wird der
  PC-Index geöffnet (er übernimmt die Liste) und die Podcast-Zeile des iPods geklickt. Die
  Seite listet **beide** Sendungen („Testshow“ und „Album“), und beide Seitenknöpfe sind
  unsichtbar. Vor dem Fix fehlte „Album“ und die Knöpfe blieben stehen.
- `ctest` **69 von 69**, `ui-shots --check de|en` je 0 Befunde.

**Grenze.** Die abgeleiteten Sendungen stammen aus der iTunesDB des Geräts: erst wenn sie
einmal eingelesen wurde (Gerät öffnen), kennt die Seite sie. Sendungen ohne Feed-Adresse
tragen keinen Abo-Status; „Aktualisieren“ überspringt sie (`PodcastFeed::device_only`).
