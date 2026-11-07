# §97 — Übertragung auf den iPod: sichtbarer Fortschritt statt 12-Pixel-Balken

**Befund.** Beim Übertragen gab es genau zwei Rückmeldungen: eine **110 × 12 px** kleine
Leiste in der Statuszeile (ohne Text) und eine Statusmeldung. Die Vorlage hat dafür einen
eigenen Block (`gui/widgets/transferStatus.py`): Überschrift („iPod-Übertragung“), eine
Meldungszeile, eine 18 px hohe Leiste mit Prozentanzeige und „Abbrechen“.

**Umsetzung.**

| Teil | Verhalten |
|---|---|
| Ort | Ein Streifen `transferPanel` im Inhaltsbereich, direkt unter der Adresszeile — sichtbar auf **jeder** Seite, egal wo der Lauf gestartet wurde |
| Überschrift `transferHeading` | nennt den Schritt: „iPod-Übertragung — Gerät wird gelesen / Dateien werden geprüft / Dateien werden kopiert / Datenbank wird geschrieben / wird abgeschlossen“ |
| Zeile `transferDetail` | Meldung des Laufs **plus** „3 von 12 Dateien“ |
| Leiste `transferBar` | 18 px hoch, volle Breite, mit `%p%`-Text; Bereich 0…Dateien (bei unbekannter Zahl unbestimmt) |
| `transferCancel` | „Abbrechen“, an denselben Abbruchweg wie die Esc-Aktion gebunden |
| Lebensdauer | erscheint **sofort** beim Start (vor dem ersten Poll), wird alle 120 ms aktualisiert und nennt nach dem Lauf für 6 Sekunden das Ergebnis („abgeschlossen“, „fehlgeschlagen“, „abgebrochen“), dann gibt die Seite den Platz zurück |
| Statuszeile | die kleine Leiste bleibt als allgemeiner „beschäftigt“-Indikator für andere Vorgänge (Import, Einlesen) |

**Nachweis.**

- `qt_window_tests`: nach dem Bibliotheks-Sync (der über den Transfer-Worker läuft) ist das
  Panel sichtbar, die Überschrift nennt die Übertragung, die Leiste steht auf 100 % und
  der Abbrechen-Knopf trägt eine Beschriftung; im Ruhezustand ist das Panel verborgen.
- `ui-shots --fixture`: `transferPanel` steht im Dump als `HIDDEN`; das Gate meldet
  **0 Befunde** in `de` und `en`; `ctest` **69 von 69**.

**Grenzen.**

- Es läuft immer nur eine Übertragung; es gibt also genau einen Streifen.
- Der Streifen sitzt über den Seiten, nicht in einer: er ist auch dann zu sehen, wenn der
  Lauf auf einer anderen Seite gestartet wurde (Bibliothek, Playlists, Podcasts).
- Sehr kleine Übertragungen (eine Datei) sind schneller fertig, als der Streifen
  aktualisiert werden kann — dann bleibt die Ergebniszeile stehen.
