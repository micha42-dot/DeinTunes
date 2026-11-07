# §93 — Intelligente Wiedergabelisten: Abgleich mit iTunes

**Auftrag.** Die Smart-Playlist-Funktionen des Ports gegen die dokumentierten
Möglichkeiten von iTunes prüfen — nicht gegen die eigene Erwartung, sondern gegen
Quellen im Netz.

## 1. Quellen (was in dieser Umgebung erreichbar war)

| Quelle | Erreichbar | Was daraus stammt |
|---|---|---|
| `cvzi/itunes_smartplaylist` — README, `itunessmart/data_structure.py`, `itunessmart/parse.py` (Stand: getestet mit iTunes 12.13.10.3) | ja | Die **Kennungstabellen** des iTunes-Formats: `LimitMethods` (Minuten 0x01, MB 0x02, Objekte 0x03, Stunden 0x04, GB 0x05), `SelectionMethods` (13 Sortierungen), `StringFields`/`IntFields`/`DateFields`/`BooleanFields`/`MediaKindFields`/`PlaylistFields`/`LoveFields`/`CloudFields`/`LocationFields`, `LogicSign` (0x00–0x03) und `LogicRule` (Is 0x01, Contains 0x02, Starts 0x04, Ends 0x08, Greater 0x10, Less 0x40), dazu die Byte-Offsets für Live-Aktualisierung, Regel-/Limit-Schalter und „nur markierte Titel“ |
| Noteboom Tutorials, „Creating Smart Playlists“ | ja | Das Verhalten der Oberfläche: `Match All`/`Match Any`, Bedingungstypen (Feld → Bedingung → Wert, z. B. „Plays is greater than 4“), „Limit to“, „Live updating“ |
| Brave-Suchtreffer (Apple Community, slimy.com) | ja | „Last Played is not in the last 4 weeks“ als übliche Regel; seit iTunes 7.6 zählen „greater/less than“ bei Wertungen die halben Sterne mit |
| Apple Support Guide (`support.apple.com/guide/itunes/create-smart-playlists-itns3019`) | **nein** (HTTP 429) | — die Seite war in dieser Umgebung nicht abrufbar; die Dialogbeschreibung stammt deshalb aus den beiden Quellen oben |
| libgpod-Quellen (`itdb_spl.h`/`itdb_spl.c`) | nein (GitHub/GitLab/Debian/jsDelivr alle 401/403/404) | — die Geräte-Kennungen kommen wie bisher aus der Referenz im Repo (`itunesdb_shared/mhod_defs.py`, abgeleitet aus libgpod) |

## 2. Vergleich und Befunde

**Stimmt überein**

- **Limits-Einheiten**: Objekte 3, Minuten 1, Stunden 4, MB 2, GB 5 — identisch mit den
  iTunes-Kennungen (`LimitMethods`) und den Gerätewerten.
- **Dreizehn Limit-Sortierungen** (Zufällig, Name, Album, Künstler, Genre, zuletzt
  hinzugefügt neueste/älteste, meistgespielt/am wenigsten gespielt, zuletzt gespielt
  neueste/älteste, höchste/niedrigste Wertung). „Zufällig“ wird beim Auswerten wirklich
  gemischt (`std::shuffle` mit Startwert), wie iTunes es tut.
- **Feldumfang**: 51 Felder inklusive Album-Künstler, Sortier-Feldern, Skips/Zuletzt
  übersprungen, Medienart, Ort, iCloud-Status, Favorit/Love, Werk/Satz — deckt alle
  Feldklassen der Quelle ab.
- **Bedingungen**: Zeichenketten is/is not/contains/does not contain/begins with/ends
  with; Zahlen is/is not/greater/less/range; Datum zusätzlich is after/is before/in the
  last/not in the last — bitgleich zu `LogicSign`/`LogicRule` (Vorzeichen im oberen Byte).
- **Die vier Schalter**: Live-Aktualisierung, Regeln an/aus, Limit an/aus, „nur
  markierte Titel“ — genau die vier Flags der Quelle (LIVEUPDATE, MATCHBOOL, LIMITBOOL,
  LIMITCHECKED).
- **Verschachtelte Regeln**: iTunes kann sie (die Quelle nennt sie ausdrücklich als
  Unterschied zu Kodi); der Port hat UND/ODER-Gruppen.
- **Groß-/Kleinschreibung** der Textregeln wird ignoriert (`fold_unicode_text`), wie in
  iTunes.
- **„Regeln anwenden“ aus**: die gespeicherte Mitgliedschaft bleibt — dieselbe
  Semantik wie in iTunes.

**Zwei Fehler gefunden und behoben**

1. **Die „am wenigsten …“-Sortierungen liefen verkehrt herum.** Der gespeicherte
   `limit_sort` trägt im Bit 31 die Umkehr-Richtung (`spl_evaluator.py:369-370`:
   `base = limit_sort & 0x7FFFFFFF`, `reverse = limit_sort & 0x80000000`). Die Brücke
   `smart_preferences_of()` reichte den Wert unverändert weiter und setzte
   `reverse_sort = 0`; weil das Feld nur 8 Bit hat, ging das Bit verloren. Ergebnis:
   „Am wenigsten gespielt“, „Zuletzt hinzugefügt – älteste“, „Zuletzt gespielt –
   älteste“ und „Niedrigste Wertung“ nahmen dieselben Titel wie ihre Gegenstücke.
   Jetzt wird das Bit abgespalten (`smart_selection.cpp`), und ein neuer Test prüft
   beide Richtungen über den ganzen Weg (JSON → Bewertung → Auswahl): „zuletzt
   hinzugefügt“ nimmt den neuesten Titel, „älteste“ den ältesten.
2. **„ist nicht im Bereich“ fehlte im Dialog.** iTunes bietet „is not in the range“ für
   Zahlen und Datumsangaben, das Gerät hat dafür eine eigene Kennung (0x02000100), und
   der Auswerter verstand sie bereits — nur die Auswahlliste des Editors kannte sie
   nicht, sodass sich solche Regeln zwar anzeigen, aber nicht anlegen ließen. Jetzt in
   beiden Listen (`smart_rules.cpp`), geprüft von `smart-rules-tests`, und der
   Eigenschaftstest stellt sicher, dass die Auswahl der Limit-Sortierungen alle
   dreizehn Einträge samt Umkehr-Varianten anbietet.

## 3. Bewusste Abweichungen (keine Fehler)

- Die **Kennungen der Limit-Sortierungen** im Port sind die **Gerätewerte** (MHOD), nicht
  die Host-Werte aus dem iTunes-XML (`SelectionMethods`: Name 0x05, Album 0x06, …). Beide
  beschreiben dieselben dreizehn Möglichkeiten; das Gerät liest die MHOD-Werte.
- **Wertungen** liegen wie bei iTunes in 0–100 (halbe Sterne in 20er-Schritten); der
  Editor rechnet Sterne ↔ Rohwert, „größer als“ vergleicht den Rohwert — ab iTunes 7.6
  zählt das die halben Sterne mit.
- Der Port schreibt **materialisierte** Mitglieder in die Wiedergabeliste (die
  Referenz speichert bei lokalen Playlists die Pfade), iTunes überlässt die Auswertung
  dem Gerät. Die Regel-Payload ist in beiden Fällen dieselbe.

## 4. Nachweis

- `smart-rules-tests`: 6 Zeichenketten-, 6 Zahlen-, 8 Datums-Bedingungen inklusive der
  neuen Negation, Feld-/Wahl-/Limit-Tabellen unverändert.
- `smart-selection-tests`: neuer Abschnitt `limit_sorts()` — Umkehr-Bit in der
  Umwandlung und im Ergebnis (neuester vs. ältester Titel).
- `playlist-rules-tests`: Limit-Sortierungen des Dialogs vollständig, inklusive
  `0x80000010`/`0x80000017`.
- `ctest` **69 von 69**, `ui-shots --check de|en` 0 Befunde.
