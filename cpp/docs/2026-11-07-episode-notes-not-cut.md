# §102 — Die Inhaltsangabe einer Folge wird nicht mehr abgeschnitten

**Befund (Nutzermeldung).** Ist der Beschreibungs-/Inhaltstext einer Folge lang, wurde er in
der Anzeige einfach abgeschnitten: Klappte man die Folge auf, erschien darunter eine Zeile,
die den Text auf **einer** Zeile kürzte — der Rest war nicht lesbar.

**Ursache.** Die Beschreibungszeile ist ein gewöhnlicher Modell-Row: Sie liefert ihren Text
als `DisplayRole`, und der Zeilen-Zeichner kannte sie nicht. Damit fiel sie in den
Standardzweig (`QStyledItemDelegate::paint`) — und weil der Baum `setWordWrap(false)`
setzt, zeichnete der Stil eine einzige, rechts gekürzte Zeile; `sizeHint()` gab ihr fest
40 px. Die Referenz legt dort dagegen ein eigenes, schreibgeschütztes Textfeld ab, das den
Text **umbricht**, zwischen 48 px und 220 px mitwächst und alles darüber scrollt
(`podcastTree.py:15-57`).

**Umsetzung.**

- `podcast_row_delegate.hpp`: neues `DetailRole` markiert die Beschreibungszeile. Sie wird
  jetzt selbst gezeichnet: umbrochener Text (kleine Schrift, gedämpfte Farbe), Höhe
  `clamp(Text + 12, 48, 220)` wie in der Referenz. Reicht der Platz nicht, steht unten
  rechts „mehr“; ein Klick klappt die Zeile auf ihre volle Texthöhe („weniger“ schließt
  sie wieder). Ein gemalter Row kann nicht scrollen, deshalb dieser Ersatz für den
  Scrollbalken der Referenz — ohne ihn bliebe der Rest unlesbar.
- `podcast_tree_model.{hpp,cpp}`: `DetailRole` (Spiegel des Delegaten), eigener Zustand
  `expanded_details_`, `detailExpanded()`; `toggleCardExpanded()` schaltet je nach Zeile
  den Karten- oder den Beschreibungszustand um, damit das Aufklappen im Baum nicht die
  Karte derselben Folge in „Ungespielt“/„Neueste“ verändert.
- Hintergrund, Auswahlfarbe und Zeilenhöhe kommen unverändert vom Stil (die Zeile ist
  weiterhin nicht selektierbar).

**Nachweis.**

- `podcast-tree-tests`: die Beschreibungszeile nennt sich über `DetailRole`, startet
  zugeklappt, lässt sich über `toggleCardExpanded()` auf- und wieder zuklappen, und der
  Kartenzustand derselben Folge bleibt dabei unberührt.
- `qt_window_tests`: eine Folge mit ~4.000 Zeichen Notes bekommt beim Aufklappen eine
  Zeile von **220 px** (Referenzhöhe); mit `ExpandedRole` wächst sie darüber hinaus, sodass
  der Rest sichtbar wird.
- `ctest` **69 von 69**, `ui-shots --check de`/`--check en` je 0 Befunde.

**Grenze.** Die Zeile zeigt weiterhin reinen Text (HTML wird wie bisher entfernt,
`podcast_plain_description`), und sie wächst erst auf Klick über 220 px hinaus — die
Referenz scrollt stattdessen in einem eigenen Feld. Die zweite Zeile der **Folge** selbst
bleibt eine gekürzte Vorschau (`podcastShowDelegate.py:52-59`); der vollständige Text steht
in der Beschreibungszeile darunter.
