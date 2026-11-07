# Podcast-Download: eine 302-Weiterleitung wurde als Antwort gemeldet

Nutzermeldung: „Beim Download-Versuch für Podcasts bekomme ich nur ‚unerwartete Antwort 302‘
angezeigt.“

## Ursache

`download_local_episode()` entscheidet über die Serverantwort im `metaDataChanged`-Signal
(dort werden Status, Größe, Validator und Zieldatei festgelegt, bevor die Nutzlast läuft).
Bei einer Weiterleitung feuert dieses Signal **für die 3xx-Antwort selbst**, bevor Qt die
neue Adresse anfragt — die Richtlinie `NoLessSafeRedirectPolicy` ist gesetzt, der Abruf des
Ziels passiert also erst danach. Der Code setzte `decided = true` und wertete 302 als
Endergebnis: Abbruch mit „Unerwartete Downloadantwort: 302“, obwohl die Datei hinter der
Weiterleitung liegt.

Podcast-Hoster leiten regelmäßig um (http→https, CDN, Tracking). Die Vorlage lädt über
`requests`, das Weiterleitungen folgt — der Port war hier strenger als die Referenz.

## Änderung

- `metaDataChanged` ignoriert 3xx (außer 304): erst die Antwort mit der Nutzlast entscheidet.
  Die Lesezeitgrenze startet weiterhin schon beim ersten Header, damit eine hängende
  Weiterleitungskette abbricht.
- Der Rückfall am Ende nennt den tatsächlichen Status (vorher stand dort „0“), wenn Qt eine
  Weiterleitung ablehnt — etwa eine Herabstufung von https auf http.
- Die Meldung ist jetzt `UserError("download/unexpected-response", …)` mit dem Status als
  Argument; `user_error_text()` füllt `{v0}` („Unexpected download response: 302.“), der
  deutsche Text bleibt unverändert.

## Nachbesserung: stille Wege sprechen jetzt

Zwei Wege taten bei einem Klick auf „Herunterladen…“ nichts und hinterließen keine Meldung —
was wie „der Download funktioniert nicht“ aussieht:

- `Window::downloadPodcastRows()` kehrte zurück, ohne etwas zu sagen, wenn eine andere
  Katalogaufgabe lief oder keine der gewählten Folgen ladbar war (schon geladen oder auf
  dem iPod). Beide Fälle setzen jetzt die Statuszeile.
- Der Downloadordner meldete sich bereits (`podcastDirectory()`), bleibt so.
- Lehnt Qt eine Weiterleitung ab (etwa https→http), nennt die Meldung weiterhin den Status
  (`Unerwartete Downloadantwort: 302`).

## Nachweis

- `podcast-download-tests`: der lokale Testserver kann jetzt umleiten (302 mit `Location`);
  der neue Fall lädt die Nutzlast vollständig über die Weiterleitung, aktualisiert Status und
  Größe und zählt genau einen Hops. Vor der Änderung schlug er mit dem 302-Fehler fehl.
- `cpp/tests/podcast_download_parity.py` gegen `resumable_download.py`: 24 Namensfälle und
  9 Downloadfälle grün.
- `ctest`: 69 von 69.
