# §90 — Intelligente Playlist: zweispaltiger Editor mit echter Vorschau

**Befund.** Der Dialog „Intelligente Playlist“ war eine einzige senkrechte Kette:
Name, „Einschränkung“-Zeile, Regel-Liste, „Regel/Gruppe hinzufügen“, Grenze, Schalter,
Zusammenfassung, Knöpfe. Die Vorlage (`gui/widgets/playlistEditor.py:1160-1719`)
gliedert denselben Inhalt in **zwei Spalten**: links das Regel-Panel mit eigener
Werkzeugleiste, rechts eine Options-Leiste („Optionen“) mit Grenze, Schaltern und
Anzeigereihenfolge. Außerdem fehlte die **Vorschau**: die Vorlage rechnet nach jeder
Änderung aus, welche Titel die Regeln auswählen
(`application/smart_playlist_preview.py`, `preview_changed`), der Port zeigte nur den
Regelsatz als Satz. Beim Nachmessen fiel auf, dass der Dialog überhaupt nicht die
beabsichtigte Größe hatte: er öffnete **1202 px** breit, weil der Inhalt der
Regel-Liste (breite Aufklapp-Menüs) zur Mindestbreite des Dialogs wurde, und die
Regelzeilen verteilten sich über die volle Panel-Höhe (zwei Regeln standen 90 px
auseinander, darüber leerer Raum).

**Umsetzung** (`desktop/playlist_rules_dialog.{hpp,cpp}`, `desktop/smart_rules.{hpp,cpp}`,
`desktop/window.cpp`):

| Teil | Verhalten |
|---|---|
| Kopf | „Name:“ + Eingabefeld über die volle Breite |
| Linke Spalte „Regeln“ | Werkzeugleiste mit „Regel hinzufügen“/„Gruppe hinzufügen“ (wie die Vorlage, nicht unter der Liste), darunter die Zeile `[Einschränkung ☑] [alle (UND) ▾] folgende Kriterien:`, darunter **Spaltenköpfe** `Feld · Bedingung · Wert` über der Liste |
| Regelzeile | `Feld ▾`, `Bedingung ▾`, Wert-Widget, `+` (Kriterium darunter einfügen), `−`; die Zeile ist vertikal `Fixed` |
| Rechte Spalte „Optionen“ | `Manuell: [25] [Objekte]`, `Auswahl nach [▾]`, „Automatisch aktualisieren“, „Nur markierte Titel“, `Anzeigereihenfolge [▾]` |
| Anzeigereihenfolge (neu) | `smart_sort_orders()` — die 24 Kennungen der Vorlage (`playlistEditor.py:1725-1735`) mit ihren deutschen Namen; die Wahl landet als `sort_order` im Payload und wird von dort auch wieder geladen |
| Vorschau (neu) | `SmartPreview` + `PreviewLookup`: das Fenster rechnet die **echte** Auswahl mit `select_smart_playlist()` gegen den geöffneten PC-Index und liefert Trefferzahl, Gesamtzahl und die ersten drei Titel; Zeile: „Vorschau: 12 von 58 Titeln — Track 1 · Track 2 · Track 3 und weitere“ |
| Ohne Index | „Vorschau: kein PC-Index geöffnet — die Auswahl entsteht beim Speichern.“ |
| Fehlerfall | „Vorschau nicht möglich: <Grund>“ (z. B. ein Feld, das der Index nicht führt) |
| Takt | Die Vorschau läuft über einen 200-ms-Timer, damit Tippen im Wertfeld nicht bei jedem Zeichen die Bibliothek auswertet |

Layout-Korrekturen, die dabei nötig waren:

- `QDialog::resize()` **nach** dem Layoutaufbau: der erste Layoutdurchgang hatte die
  Größe überschrieben und den Dialog auf seine Mindestbreite (1202 px) gezwungen.
  Jetzt 1060×580 bei einer Mindestgröße von 1042×402.
- Der Inhalt der Regel-Liste bestimmt nicht mehr die Dialogbreite:
  `QScrollArea::setSizeAdjustPolicy(AdjustIgnored)` und eine kleine Mindestgröße
  (360×160).
- Aufklapp-Menüs mit `AdjustToMinimumContentsLengthWithIcon` (Feld 14, Bedingung 11,
  Konjunktion 16 Zeichen) und Wertfelder mit `setMaximumWidth(140)`; sonst fordert
  „Zuletzt gespielt – älteste“ die Breite des ganzen Dialogs.
- Regelzeilen `QSizePolicy::Fixed` in der Höhe und ein abschließender Stretch in der
  Gruppe: ohne ihn verteilt ein `QBoxLayout` seinen Rest auf die Lücken.
- Beschriftungen wie die Vorlage gekürzt: „Manuell:“ statt „Manuell begrenzen auf“,
  „Nur markierte Titel“ statt „Nur markierte Objekte einschränken“, „folgende
  Kriterien:“ statt „für die folgenden Kriterien:“ — sonst schneidet die 352 px breite
  Leiste sie ab (das Gate meldete genau das).

**Nachweis.**

- `playlist-rules-tests` (neu: `layout_and_preview`): drei Spaltenköpfe, Abschnittstitel
  „Regeln“, Grenze und Anzeigereihenfolge **in** der Options-Leiste, Vorschau ruft den
  Lookup nach einer Regeländerung, Text enthält „12 von 58“ und den ersten Titel,
  `smartSortOrder` bietet alle Kennungen der Vorlage und schreibt `sort_order = 3`.
  Dazu weiterhin: gespeicherter Payload, Zeilen/Gruppen, Stern-Umrechnung.
- `ui-shots --fixture` rendert den Dialog als **`ui-shots/10-playlist-rules.png`** und
  schreibt seinen Widget-Baum samt Vorschau- und Zusammenfassungstext in
  `ui-dump.txt`; das Gate prüft ihn mit (`smartPlaylistDialog` erscheint jetzt in den
  Befunden des `--check`-Laufs, im Ergebnis 0).
- `ui-shots --check de|en`: 0 Befunde; `ctest`: 69 von 69.

**Grenzen.**

- Die Zusammenfassung der Regeln (`smart_rules_summary`) bleibt **englisch** — sie ist
  der 1:1-Port von `formatters.py:format_smart_rule`, den auch die Vorlage in der
  deutschen Oberfläche englisch zeigt.
- Die Vorlage bietet im selben Dialog einen **übergeordneten Ordner**
  (`parent_folder_combo`) und „Neuer Ordner“; Playlist-Ordner gibt es im Port noch nicht
  (siehe §91).
- Die Vorschau wertet gegen den **geöffneten PC-Index** aus, nicht gegen ein Gerät.
