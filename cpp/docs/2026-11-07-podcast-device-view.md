# Podcastseite (iPod): schlichte Liste aller Abos, „Auf diesem PC“ bleibt Sidebar

Nutzermeldung: „Wenn ich Podcasts auf dem iPod auswähle, soll das so aussehen: das ‚auf
diesem PC‘ soll dann als Sidebar bestehen … Podcasts auf dem iPod sind eine simple Liste
der Podcasts mit einer Aufklappfunktion um einzelne Folgen zu zeigen. Sie haben keine
Bilder.“

## Ist-Zustand (vor der Änderung)

Der Gerätepfad (`Sidebar → Podcasts`) benutzte denselben Seitenmodus wie die PC-Ansicht:

- `syncPodcastPageMode()` rief `showOnly(podcast_show_row_)` — der Baum zeigte **nur die
  eine ausgewählte Sendung** samt Folgen, nicht die Liste aller Abos. Bei zwei Abos sah
  das aus wie „die Podcasts nehmen nur die halbe Fläche ein“: eine Zeile plus Folgen, der
  Rest leer.
- Die Abo-Liste des PC-Katalogs wurde auch im Gerätepfad in die linke Leiste gelegt
  (Änderung aus §86), statt die Kategorien von „Auf diesem PC“ stehen zu lassen.
- Der Baum zeichnete Vorschaubilder (Delegat mit `artwork_for`).

## Änderung

- `syncPodcastPageMode()` pickt nur noch für den **PC**-Katalog eine Sendung
  (`podcast_local_`); der Gerätepfad zeigt **alle Sendungen** als Zeilen, jede mit
  Aufklapp-Pfeil für ihre Folgen (erste Seite 50 Folgen, wie die Vorlage).
- `setPage(kPagePodcasts)` lässt im Gerätepfad die Kategorien von „Auf diesem PC“ als
  Sidebar stehen (`showLibraryCategoriesPane()`); nur der PC-Katalog tauscht sie gegen die
  Abo-Liste (`showPodcastPane()`).
- Im Gerätepfad hat der Baum **keine Vorschaubilder**: `updatePodcastMode()` entfernt den
  Artwork-Anbieter des Modells (`artwork_for = {}`), der PC-Katalog behält seine Bilder.
- Die „Aktualisieren“-Schaltfläche folgt der Liste, die die Abos zeigt: im PC-Katalog unter
  der Abo-Liste, im Gerätepfad unter der Sendungsliste (`placeFeedPoll()` repariert sie
  dabei auch — sie wurde zuvor ohne Elternteil erzeugt und war deshalb unsichtbar).

## Nachweis

- `qt_window_tests`: im Gerätepfad ist die linke Leiste die Kategorienliste
  (`libraryPaneStack == 0`), die Schaltfläche sitzt unter der Sendungsliste, eine
  Sendungszeile trägt **keine** `DecorationRole`, und die Liste füllt die Seite
  (`device podcast page 726x622, list 702x448`). Im PC-Pfad bleiben Abo-Liste und
  Schaltfläche darunter bestehen.
- `ui-shots --fixture`: die Gerätedatei der Vorschau hat zwei Abos; das Bild zeigt die
  Kategorien-Sidebar, beide Sendungen mit Aufklapp-Pfeil (die zweite aufgeklappt mit ihren
  Folgen), ohne Bilder, und die Schaltflächenzeile unter der Liste.
- `ui-shots --check de|en`: 0 Befunde; `ctest`: 69 von 69.
