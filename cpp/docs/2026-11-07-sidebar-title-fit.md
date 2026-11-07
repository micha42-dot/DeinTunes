# §89 — Podcast-Titel und Folgenzahl passen in die Seitenleiste

**Befund.** In der Abo-Liste der linken Leiste (`libraryPodcastShows`, 248 px breit)
verschwand bei längeren Sendungsnamen die Folgenzahl am rechten Rand, und die Liste
bekam eine **horizontale Bildlaufleiste**. Ursache war der Delegat: er zeichnet Titel,
Autor und Folgenzahl selbst und kürzt sie (`elidedText`), seine `sizeHint()` kam aber
aus `QStyledItemDelegate` und damit aus der **ungeschnittenen** Beschriftung. Der
Eintrag forderte deshalb mehr Breite an, als die Leiste hat; die Folgenzahl saß am
rechten Rand des zu breiten Eintrags und damit außerhalb des Sichtbereichs. Der
Widget-Dump zeigte das offen: `QListWidget "libraryPodcastShows" … hint 256x192` bei
248 px Leistenbreite.

**Umsetzung.**

| Stelle | Änderung |
|---|---|
| `LibraryPodcastDelegate::sizeHint` | Breite auf `kFitWidth = 180` gekappt; die Zeile streckt sich über die Viewport-Breite |
| `library_podcast_shows_` | `setResizeMode(QListView::Adjust)`, `setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff)`, `setTextElideMode(Qt::ElideRight)` |
| Delegat, Folgenzahl | Anteil auf `max(28, area.width() / 2)` begrenzt und selbst gekürzt — in einer sehr schmalen Leiste bleibt der Titel lesbar |
| Tooltip der Zeile | Titel, Autor **und** Folgenzahl (der gekürzte Text bleibt so vollständig lesbar) |

**Nachweis.**

- Neuer Befund im Layout-Gate (`ui-shots --check`): eine sichtbare `QListWidget` mit
  `horizontalScrollBar()->maximum() > 0` meldet
  `**SCROLL-HORIZONTAL** content is Npx wider than the viewport`. Die Vorschau-Datei
  enthält dafür jetzt eine bewusst lange Sendung
  („Werkstattgespräche über Handwerk, Werkzeuge und den Rest der Woche“); **vor** der
  Korrektur meldete das Gate genau diesen Befund, danach 0 Befunde in `de` und `en`.
- `qt_window_tests` prüft am echten Fenster: `horizontalScrollBarPolicy() == AlwaysOff`,
  `horizontalScrollBar()->maximum() == 0` und für **jede** Zeile
  `visualItemRect(item).width() <= viewport()->width()`.
- `ui-shots --fixture`: die Abo-Liste zeigt beide Sendungen mit gekürztem Titel und
  Folgenzahl am rechten Rand, ohne Bildlaufleiste; `ui-dump.txt` führt nur noch die
  vertikale Leiste (`qt_scrollarea_vcontainer`).

**Grenze.** Gekürzt wird rechts (`ElideRight`) — das ist die Konvention der Vorlage
(`localPodcastBrowser.py` zeichnet die Zeile mit `QFontMetrics.elidedText(..., Qt.ElideRight)`).
Eine Zeile zeigt weiterhin Cover (34 px), Titel und Autor; die Folgenzahl steht rechts.
