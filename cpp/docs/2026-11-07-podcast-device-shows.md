# §94 — Podcasts auf dem iPod: alle Sendungen des Geräts, nicht nur die Abos

**Befund (am angeschlossenen Gerät nachgesehen).** Die Podcastseite zeigte genau **eine**
Sendung. Die Ursache stand in den Dateien:

| Quelle | Inhalt |
|---|---|
| `D:\iPod_Control\iOpenPodPodcasts\subscriptions.json` | **1** Abo: „Machine Gods“ (NPR), 1 Folge `on_ipod` (Track 85780) |
| `D:\iPod_Control\iTunes\iTunesDB` | 507 Titel, davon **20 Podcast-Titel** aus **~9 Sendungen**: Otherworld (6), Necronomipod (4+2), The Daily (2), Song of the Day, MAD KINGS, Somewhere in the Skies, Freak Show, Machine Gods, Stay Forever |
| PC-Abo-Datei (`runtime/native-state/data/library/podcasts/subscriptions.json`) | **61** Abos, keines davon auf dem Gerät |

Die Seite baute ihre Liste ausschließlich aus `subscriptions.json`. Alles, was per iTunes
(oder früher) auf den iPod kam, ohne dass der Port es abonniert hat, war damit unsichtbar —
obwohl es auf dem Gerät liegt.

**Umsetzung.**

- `PodcastFeed::device_only` markiert eine Sendung, die **nur auf dem Gerät** existiert:
  kein Abo, keine Feed-Adresse, Folgen sind die Podcast-Titel des Geräts.
- `device_only_podcast_feeds()` (`podcast_sync.cpp`) gruppiert die Podcast-Titel, die
  **kein** Abo beansprucht, nach Sendungsname (Feld „Album“, wie iTunes ihn schreibt und
  wie ihn der Matcher benutzt): Folgen nach Datum absteigend, Sendungen nach Namen
  sortiert, jede Folge mit stabiler Kennung `device:<track_id>`, Status `on_ipod`,
  Abspielzähler und „zuletzt gespielt“ aus dem Gerät. Nicht-Podcast-Titel (Musik mit
  gleichem Albumnamen) bleiben draußen.
- `PodcastCatalog::reconcile()` baut diese Liste bei **jedem** Abgleich neu auf (alte
  abgeleitete Sendungen werden zuerst entfernt, damit eine auf dem Gerät gelöschte Folge
  keine leere Sendung hinterlässt) und hängt sie hinter die echten Abos.
- Nur der **Geräte**katalog leitet Sendungen ab; der PC-Katalog bleibt die Liste dessen,
  was der Nutzer abonniert hat.
- Abgeleitete Sendungen werden **nie gespeichert**: `save_subscriptions()` und
  `save_local_subscriptions()` überspringen sie, sonst würden sie zu Abos ohne Adresse.
- Aktionen bleiben ehrlich: „Aktualisieren“ meldet für so eine Sendung „Diese Sendung
  liegt nur auf dem iPod — sie hat keine Feed-Adresse.“, „Alle Feeds aktualisieren“ zählt
  nur echte Abos, „Abonnement beenden…“ erklärt, dass es hier kein Abo zu beenden gibt
  (die Folgen entfernt „Vom iPod entfernen…“, §92), und „Folgen laden“ ist ohne
  Enclosure-Adresse ohnehin gesperrt.

**Ergebnis für das geprüfte Gerät:** Die Seite listet künftig „Machine Gods“ (Abo, 1
Folge) **und** die acht weiteren Sendungen, die auf dem iPod liegen — 20 Folgen
insgesamt statt einer.

**Nachweis.**

- `podcast-sync-tests`, neuer Abschnitt `device_only_shows`: zwei nicht beanspruchte
  Titel einer Sendung werden zu **einer** Sendung mit zwei Folgen (neueste zuerst),
  eine zweite Sendung bleibt getrennt, ein Musik-Titel mit gleichem Albumnamen wird
  ignoriert, die Kennung `device:<id>` ist stabil, der Status `on_ipod`, und die
  abgeleitete Sendung hat keine Feed-Adresse.
- `podcast-store-tests`: `save_subscriptions()` schreibt eine `device_only`-Sendung
  **nicht** in die Datei (die gespeicherte Liste bleibt bei einer Sendung).
- `qt_window_tests`: auf dem Gerätefixture listet die Seite jetzt **zwei** Sendungen —
  das Abo und die Sendung, die das Gerät selbst trägt („Album“) — und der ungespielte
  Filter zeigt entsprechend drei statt zwei Karten; ohne Gerät bleibt die Liste leer
  (kein erfundenes Abo).
- `ctest` **69 von 69**, `ui-shots --check de|en` 0 Befunde.

**Grenzen.**

- Eine abgeleitete Sendung hat keine Feed-Adresse: sie lässt sich weder aktualisieren
  noch abonnieren. Wer sie wirklich verfolgen will, abonniert sie über „Podcast
  abonnieren…“.
- Der Sendungsname kommt aus dem Album-Feld des Geräts; zwei Schreibweisen derselben
  Sendung (etwa „necronomipod“ und „Necronomipod“) werden ohne Rücksicht auf Groß- und
  Kleinschreibung zusammengefasst, unterschiedlich geschriebene Namen bleiben getrennt.
