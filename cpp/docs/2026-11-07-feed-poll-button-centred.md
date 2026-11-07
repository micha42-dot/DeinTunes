# §104 — Der „Aktualisieren“-Knopf unter der linken Leiste ist zentriert und hervorgehoben

**Befund (Nutzermeldung).** Der Knopf „Aktualisieren“ unter der Abo-Liste der linken Leiste
soll mittig stehen und etwas mehr auffallen. Er lag bisher als einzelnes Widget in der
vertikalen Leiste und wurde deshalb über die **volle Breite** gezogen; die Beschriftung
stand links, und die neutrale Knopf-Optik (`QPushButton` aus dem Stylesheet) unterschied ihn
nicht von den Werkzeugknöpfen der Seite.

**Umsetzung.**

- `window.cpp` / `placeFeedPoll()`: der Knopf sitzt jetzt in einer eigenen Zeile
  (`feedPollRow`) mit zwei Dehnungsfeldern links und rechts. Die Zeile gehört weiterhin der
  Leiste (unter der Abo-Liste, für das Gerät bleibt sie verborgen), der Knopf behält aber
  seine natürliche Breite und steht mittig.
- `design.hpp`: neue Regeln `#podcastPageRefresh` mit der Akzentfarbe
  (`control.primary.fill`) als Füllung und `{canvas}` als Schrift (dieselbe Kombination wie
  im Menü-Highlight), fetter Schrift, 6/18 px Innenabstand und 128 px Mindestbreite; Hover
  auf `control.primary.hover_fill`, gedrückt zurück auf den Akzent, deaktiviert neutral.
- `window.hpp`: `feed_poll_layout_` (QLayout*) wird zu `feed_poll_row_` (QWidget*), weil das
  Verschieben zwischen Layouts entfällt — die Leiste ist fest.

**Nachweis.**

- `qt_window_tests`: der Knopf sitzt unter der Abo-Liste (Zeile unterhalb der Liste, gleicher
  Elternteil wie die Liste) **und** ist zentriert — die Zeile ist breiter als der Knopf, und
  die Mitte des Knopfes weicht höchstens 2 px von der Mitte der Zeile ab. Auf der
  Geräte-Seite bleibt der Knopf unsichtbar (§95).
- `ctest` **69 von 69**, `ui-shots --check de|en` je 0 Befunde.

**Grenze.** Die Hervorhebung ist die Akzentfarbe des dunklen Themas; im hellen Thema trägt
sie denselben Ton aus `podsync-dark.json` (die Palette hat nur einen Akzentwert), Schrift
bleibt die dunkle `canvas`-Farbe.
