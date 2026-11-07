# §103 — Doppelte Titel auf dem iPod (überlappende Ordner im Sync)

**Befund (Nutzermeldung).** „In Musik auf diesem PC tauchen Titel doppelt und mehrfach auf.“
Der PC-Index war sauber (12 Tracks, 12 Pfade, keine Dubletten) — die Doppelung lag auf dem
**Gerät**: die iTunesDB hatte **509 Tracks bei 404 verschiedenen Titeln**, also 105 doppelte
Zeilen, teils 3- und 4-fach. Jede Kopie hatte eine eigene Gerätedatei (`F28:BTWH.mp3`,
`F25:GQXA.mp3`, …) und dieselbe Dateigröße; die `date_added`-Werte zeigten **zwei Sync-Läufe**
(22.09. und 01.10.), in denen jede Datei doppelt ankam.

**Ursache.** `SessionInventory::additions()` (sync_policy.cpp) führt je konfiguriertem Ordner
eine eigene Sitzungs-Baseline. Überlappen sich zwei Ordner (ein Ordner und sein Unterordner,
oder derselbe Ordner zweimal eingetragen), sieht **jeder** von beiden die neue Datei als
„neu“. Die Datei landete dadurch mehrfach in der Hinzufügen-Liste; `added.keys` wurde zwar
gefüllt, aber nie geprüft. Im Test mit zwei überlappenden Ordnern meldete die Sitzung
dieselbe Datei **viermal** — und genau so oft wäre sie auf den iPod gewandert (je Lauf).

**Umsetzung.**

- `sync_policy.cpp`: `additions()` überspringt eine Datei, deren Schlüssel schon in
  `added.keys` steht — ein Ordnerpaar meldet sie damit einmal.
- Der Rest des Wegs bleibt unverändert: die Review baut je PC-Titel höchstens einen
  Hinzufügen-Eintrag, der Plan übernimmt ihn einmal, und der Transfer schreibt eine Datei.

**Nachweis.**

- `sync-policy-tests`, neuer Block: zwei überlappende Ordner (Basis + Unterordner) mit
  frischer Baseline melden eine neue Datei **einmal**; vor dem Fix meldete derselbe Aufbau
  sie viermal.
- `ctest` **69 von 69**, `ui-shots --check de|en` je 0 Befunde.

**Grenze / Aufräumen der Altlast.** Der Fix verhindert neue Dubletten, entfernt aber die
vorhandenen nicht. Die 105 Zeilen lassen sich im Gerät auswählen (Mehrfachauswahl in der
Titelliste) und mit „Titel vom iPod entfernen…“ (§92) löschen; ein Spiegel-Sync würde sie
ebenfalls entfernen, aber auch alles, was nicht im konfigurierten PC-Ordner liegt. Ein
eigener Befehl „Doppelte Titel entfernen…“ (Gruppe bilden, einen behalten, Rest löschen,
gleicher Entwurf/Bestätigung wie §92) ist der nächste sinnvolle Schritt.
