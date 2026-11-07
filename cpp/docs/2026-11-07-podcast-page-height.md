# Podcastseite: die Liste endete in der Mitte der Seite

Nutzermeldung: „Die Podcasts nutzen nicht den gesamten Bereich der Inhaltsfläche in der
Mitte, sondern gehen nur bis zur Mitte.“

## Ursache

Das Layout der Podcastseite endete mit `podcast_layout->addStretch(1)`, während die
Liste (`podcast_tree_view_`) selbst schon mit Streckung 1 eingehängt ist. Beide teilen
sich den Rest der Höhe — die Liste bekam also die Hälfte des freien Platzes, die untere
Hälfte blieb leer.

Die Breite war nicht betroffen: 702 px Liste in einer 726 px breiten Seite sind genau die
zwei 12-px-Ränder.

## Messung

`qt-window-tests` gibt die gemessene Geometrie jetzt bei jedem Lauf aus (die Zahl ist der
einzige sichtbare Unterschied, die Invariante allein sagt nichts über das Ausmaß):

| Stand | Seite | Liste |
| --- | --- | --- |
| vorher | 726×622 | 702×**239** |
| nachher | 726×622 | 702×**478** |

## Änderung

- Der abschließende Stretch entfällt. Die Liste trägt die Streckung der Seite und bekommt
  die volle Resthöhe; ohne Katalog trägt der Leerzustand (`podcastEmpty`, ebenfalls
  Streckung 1) diese Rolle.
- Die übrigen Seiten wurden geprüft: `settings_layout` (Formular) und die Knopfspalte des
  Fotobetrachters halten ihren Stretch bewusst, die Sync-Zeilen sind Zeilenlayouts ohne
  streckende Ansicht.

## Nachweis

- Neuer Regressionstest in `qt_window_test.cpp`: auf der Podcastseite muss die Liste
  mindestens `Seitenhöhe − 220 px` hoch und `Seitenbreite − 24 px` breit sein. Vor der
  Änderung schlug er mit „The podcast list does not fill the page: tree 702x239, page
  726x622“ fehl.
- `ctest`: 69 von 69.
- `ui-shots --check de` und `--check en`: 0 Befunde.
