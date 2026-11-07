# §95 — Podcasts auf dem iPod: keine Seiten, kein Feed-Abruf

**Befund (Nutzermeldung).** Auf *iPod ▸ Podcasts* standen „Aktualisieren“, „Mehr laden“
und „Alle Folgen laden“. Auf einem Gerät ist das sinnlos: was dort liegt, liegt dort —
man sollte alles sofort sehen.

**Woher die drei kamen.**

| Element | Herkunft | Warum es auf dem Gerät falsch war |
|---|---|---|
| „Aktualisieren“ | `podcastPageRefresh` ist der Feed-Abruf des **PC**-Katalogs („Alle Feeds aktualisieren“). §88 hatte ihn auf die Geräteseite mitgenommen, weil dort die Sendungsliste steht | Die Geräteseite zeigt, was auf dem iPod liegt — darunter Sendungen **ohne** Feed-Adresse (§94). Ein Abruf kann daran nichts ändern |
| „Mehr laden“ / „Alle Folgen laden“ | Seitenweise Darstellung der PC-Abos (`PodcastTreeModel::episodeLimit(50)`, `localPodcastBrowser.py`: neueste 50 mit „mehr“/„alle Folgen“) | Die Zahl der Folgen auf dem Gerät ist endlich und klein; eine Seitengröße versteckt nur, was schon da ist |

Nebenbefund: die Sichtbarkeit der beiden Seitenknöpfe hing nur an „es gibt noch Zeilen“.
Nach einer Modell-Aktualisierung (`fetched_` zurückgesetzt) meldeten sie deshalb auch dann
„mehr“, wenn es gar keine Seitengröße gab.

**Umsetzung.**

- `updatePodcastMode()` setzt die Seitengröße nach Quelle: **PC 50** (wie die Vorlage),
  **Gerät 0** — `0` heißt im Modell „alle Folgen auf einmal“ (`episodeLimit(0)`).
- `updatePodcastEpisodeButtons()` zeigt die beiden Knöpfe nur noch, wenn überhaupt eine
  Seitengröße gesetzt ist **und** Zeilen übrig sind.
- `placeFeedPoll()` hängt den Feed-Abruf nur noch an die Abo-Liste des **PC**-Katalogs;
  im Gerätepfad wird er aus dem Layout genommen und versteckt. (§88 hatte ihn unter die
  Geräteliste gelegt — das ist damit erledigt.)
- Die Modell-Seite blieb unverändert: `canFetchMore()` liefert bei Grenze 0 nichts nach,
  und ein Wechsel zurück auf den PC setzt die Seite 50 wieder (das Modell setzt dabei
  seine materialisierten Zeilen zurück).

**Nachweis.**

- `qt_window_tests` (Geräteabschnitt): `PodcastTreeModel::episodeLimit() == 0`,
  `podcastMoreEpisodes`, `podcastAllEpisodes` und `podcastPageRefresh` sind **nicht**
  sichtbar; die Geräteseite listet weiterhin Abo und die Sendung, die das Gerät trägt.
- `ui-shots --fixture`: der Dump führt alle drei Knöpfe auf den Geräteseiten als
  `HIDDEN`; sichtbar ist „Aktualisieren“ nur auf der PC-Seite (`[0,774 224x32]`).
- `ctest` **69 von 69**, `ui-shots --check de|en` 0 Befunde.

**Grenze.** Der PC-Katalog behält die Seiten (seine Abos haben tausende Folgen; die
Vorlage zeigt dort bewusst die neuesten 50) und den Feed-Abruf — dort ist beides Teil des
Abo-Workflows.
