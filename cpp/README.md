# DeinTunes C++-Kern

Eigenständige C++20-Bibliothek für die schrittweise Übernahme der iPod-Verwaltung.
Die installierte Python/Qt-Anwendung bleibt während der Migration funktionsfähig.
Der neue Kern führt keinen Python-Code aus und hat keine Qt-Abhängigkeit.

Die lesende Qt/C++-Datenbankansicht ist jetzt startbar und wird parallel zum Kern erweitert:
[Nächste Meilensteine und Abnahmekriterien](DESKTOP-PLAN.md).

## Aktueller Stand

Implementiert sind der **Index und Metadatenleser unkomprimierter iTunesDB-Dateien**,
die Gerätezeitumrechnung, Smart-Playlist-Format und -Auswertung, Text-/Kapitelcodecs,
Datensatzbearbeitung, Bibliotheksindizes, Datenbankentwürfe im Speicher, HASH58/HASH72,
komprimierte iTunesCDB-Hüllen, ArtworkDB-Metadaten und ITHMB-Rastercodecs:

- Datenbankversion, Plattform, 64-Bit-ID und Kennung des Prüfsummenverfahrens.
- Datensatzreihenfolge und Eintragsgrenzen für Tracks, Playlists, Podcast- und
  Smart-Playlist-Datensätze, Alben, Künstler und leere Standarddatensätze.
- Prüfung von Headern, Dateilängen, Eltern-/Kindgrenzen und Eintragszahlen.
- Unbekannte Datensätze erhalten einen opaken Bytebereich und keinen erfundenen
  Eintragszähler. Dateipfade unterstützen Unicode unter Windows.
- Titel-, Album- und Künstlertexte, Podcast-URLs und Playlist-Metadaten mit
  UTF-16LE-/UTF-8-Dekodierung. Unbekannte Metadaten bleiben opak erhalten.
- Playlist-Einträge einschließlich Reihenfolge und separaten Datensätzen 2/3/5.
- 148 rohe Headerfelder in MHIT/MHYP/MHIP/MHIA/MHII, bei Bedarf gelesen.
  Fehlende erweiterte Felder bleiben fehlend. Der Quelldateistand bleibt vollständig
  und unveränderlich im Speicher; Rohbereiche und nachlaufende Bytes sind zugänglich.
- Explizite Gerätezeit-Kontexte aus Preferences oder Datenbankoffset, 159 gebündelte
  Gerätezeitzonen und die 32-Bit-Mac-Zeitgrenzen. Sommerzeitlücken und mehrdeutige
  Ortszeiten folgen der Python-Referenz. Zeitzonen werden einmal pro Kontext aufgelöst.
- Lesen, Bearbeiten und erneutes Kodieren von MHOD 50/51: Einstellungen, Limits,
  Text-/Zahlen-/Datumsregeln und verschachtelte Regelgruppen. Unbekannte Header,
  Nutzdaten und nachlaufende Bytes bleiben erhalten. Größen-, Knoten- und
  Verschachtelungsgrenzen gelten auch beim Kodieren.
- Smart-Playlist-Auswahl über 42 unterstützte Felder: Text, Zahlen, Datum,
  Schalter, Medien-/Ortsmasken und Playlist-Mitgliedschaft; einschließlich
  verschachtelter UND-/ODER-Gruppen, Sortierung und Limits. Zeit- und Größenlimits
  rechnen mit ganzen Millisekunden beziehungsweise Bytes. Textregeln verwenden
  Unicode-Casefolding ohne die Artikelbehandlung/NFKD der Bibliotheksindizes.
- Typisierte Track-Snapshots aus echten Datenbank-Metadaten, inklusive Abtastrate,
  expliziter Gerätezeitumrechnung, invertierter Markierung und Artwork-Kennung.
  Playlist-Mitgliedschaften erhalten 64-Bit-Identitäten und bekannte leere Listen;
  die primären Listen in Datensatz 2 haben Vorrang vor ihren Geräteableitungen.
- Die Auswertung erhält einen expliziten Auftragszeitpunkt und ist abbrechbar.
  Unbekannte aktive Regeln, fehlende referenzierte Playlists und benötigte,
  nicht dekodierbare Felder führen zu Fehlern statt erfundenen Treffermengen.
- Eine berechnete Geräteauswahl als echte MHIP-Mitgliedschaften materialisieren.
  Vorhandene Eintragsdaten und Smart-Playlist-Metadaten bleiben erhalten; passende
  Kopien in Datensätzen 2/3/5 werden gemeinsam aktualisiert. Podcast-Listen werden
  in Datensatz 3 nach Reihen gruppiert; Datensätze 2/5 bleiben flach. Der Auftrag
  liefert hinzugefügte/entfernte Track-IDs und einen Datenbankentwurf im Speicher.
  Eingefrorene Listen bleiben ohne ausdrücklichen Refresh unverändert.
- Normale flache Playlists und Podcast-Mitgliedschaften ebenfalls materialisieren,
  ohne Smart-Playlist-Metadaten vorauszusetzen. Gruppierung erhält vorhandene
  Gruppen-/Episoden-IDs, Header, unbekannte Metadaten und Trailer. Neue Einträge
  erhalten kollisionsfreie IDs; hinzugefügte/entfernte Gruppen sind Teil der Vorschau.
- Mehrere abhängige intelligente Playlists in einem Auftrag aktualisieren.
  Verschachtelte positive/negative Playlist-Verweise werden vorab aufgelöst,
  Kreisbezüge und fehlende Quellen zurückgewiesen. Statische Listen bleiben
  Abhängigkeitsblätter. Ein einziges Regelbesuchsbudget und ein einzelner
  Datenbank-Neuaufbau gelten für den gesamten Auftrag.
- HASH72 einschließlich HASHv0-Dateiformat, SHA1-/AES-CBC-Berechnung, Prüfung und
  Rückgewinnung von Signaturmaterial im Speicher. Die Rückgewinnung prüft beide
  Chiffreblöcke; Fehler und Abbruch lassen den Eingabepuffer unverändert.
- Tatsächliche iTunesCDB-Hüllen streamend dekomprimieren und erzeugen, einschließlich
  Headernormalisierung, Adler-Prüfsumme, Abbruch, Ein-/Ausgabegrößenlimits und
  Ablehnung widersprüchlicher Kennungen sowie nachlaufender komprimierter Bytes.
- ArtworkDB als eigenständiges, bearbeitbares Dokument lesen und kodieren:
  MHFD/MHSD, Bild-/Dateilisten, Bildobjekte, Bildformat-Verweise und UTF-8-/UTF-16LE-
  Strings. Titelzuordnung über vollständige persistente 64-Bit-IDs, Bild-IDs,
  Dateinamen, Offsets, Größen und vorzeichenbehaftete Paddingfelder sind zugänglich.
  Fotoalbumlisten, unbekannte Datensätze/Objekte, Headererweiterungen und Trailer
  bleiben erhalten. Strukturzähler und Längen werden beim Schreiben aktualisiert.
- Neue ArtworkDB-Metadaten aus ausdrücklich angegebenen, bereits kodierten
  Thumbnail-Verweisen erzeugen. Die Funktion führt keine Bildkonvertierung aus,
  öffnet keine Dateien und erfindet keine fehlenden Dateinamen oder Bildformate.
  Sie ersetzt keine vorhandene Datenbank; bestehende Daten werden über das
  vollständige Dokument bearbeitet, nicht aus einem verlustbehafteten Katalog neu gebaut.
- ITHMB-Rastercodecs für RGB565 LE/BE/BE-90°, RGB555 LE/BE, REC_RGB555_LE,
  UYVY und I420. Rotation, Zeilen-/Endpadding, Byte-Reihenfolge, Quantisierung
  und RGB888-Rückwandlung arbeiten auf ausdrücklich angegebenen Bildmaßen.
  45 globale Formatdefinitionen und vier Nano-7G-Coverdefinitionen sind aus
  der bisherigen Registry generiert. Geräteprofile werden ausdrücklich gewählt.
  Bilddateien laden, skalieren und JPEG kodieren gehören noch nicht dazu.
- HASH58-Schlüsselableitung, HMAC-SHA1, Signieren und Prüfen von Datenbankbytes.
  Das Signieren verändert ausschließlich Verfahrenskennung und Signatur im Speicher;
  ein Fehler lässt den Puffer unverändert. Die Berechnung streamt die Daten und
  benötigt keine vollständige zusätzliche Datenbankkopie.
- Erzeugen von Text- und Podcast-URL-MHODs mit den Gerätebudgets (4/8 KiB),
  ohne UTF-8-Sequenzen oder UTF-16-Surrogatpaare an der Grenze zu zerlegen.
- Kapitel-MHOD 17 lesen, bearbeiten und kodieren; einschließlich der Kapitel-Blobs
  für SQLite Extras.itdb. Atomheader, unbekannte FourCC-Typen, Nutzdaten und
  nachlaufende Bytes bleiben erhalten. Titel und Startpositionen sind bearbeitbar.
  Die Kapitelbäume werden bei Bedarf gelesen und vergrößern den normalen Trackindex nicht.
- Bestehende MHIT-/MHYP-/MHIP-/MHIA-/MHII-Datensätze als eigenständige Dokumente
  lesen und kodieren. Rohe Headerfelder, erweiterte Header, vollständige unveränderte
  MHODs, Playlist-Einträge und nachlaufende Bytes bleiben erhalten. Strukturzähler
  werden automatisch gepflegt; abweichende Playlist-Stringzähler bleiben relativ erhalten.
- Typisierte Änderungen an rohen Headerfeldern, ohne fehlende Versionsfelder
  zu erfinden. Falsche Feldtypen, Zahlenüberläufe und falsche Rohfeldlängen werden
  vor einer Änderung zurückgewiesen. Die Setter übernehmen keine fachlichen
  Transformationen wie Rating-Clamping oder Zeitumrechnung.
- Neue MHIP-Playlist-Einträge einschließlich Position, Podcast-Gruppenverweisen,
  persistenten 64-Bit-IDs und expliziter Gerätezeitumrechnung.
- Ausgewählte vollständige Datensätze in einer vorhandenen unkomprimierten
  Datenbank ersetzen. Die Eingabe bleibt unverändert; Datenbank-/Datensatzlängen
  werden neu berechnet, übrige Bereiche einschließlich unbekannter Datensätze
  bytegenau kopiert. Zielpositionen müssen an einem vorhandenen vollständigen
  Datensatz beginnen. Löschen, Hinzufügen und Ändern des Datensatztyps sind über
  diesen Baustein nicht möglich.
- Vorhandene bekannte Listen mit `rebuild_database_lists` vollständig zusammensetzen:
  Datensätze hinzufügen, entfernen und umordnen, auch bei zuvor leeren Listen.
  Quellverweise gelten ausschließlich für die ausdrücklich gewählte Datenliste.
  Die Ausgabe erhält unbekannte Daten, erweiterte Header und unveränderte
  Datensätze und berechnet Listenanzahl sowie Containerlängen neu. Strukturell
  entfernte Quellpositionen werden für die spätere Planprüfung zurückgegeben.
- IDs und Verweise mit `inspect_database_references` prüfen: Tracks und persistente
  Identitäten, Playlist-Mitglieder, Master-Abdeckung, Album-/Künstlerverweise,
  Podcast-Gruppen sowie Playlist-Ordner und deren Zyklen. Meldungen enthalten
  stabile Codes, Quelloffsets und betroffene IDs. Die Prüfung repariert nichts
  und gibt keine Geräte-Schreibfreigabe.
- Einen oder mehrere neue MP3-Musiktitel als zusammenhängenden Entwurf vorbereiten:
  kollisionsfreie IDs, neue oder eindeutig passende Album-/Künstlerdatensätze,
  Hauptplaylists mit Sortierindizes, optionale neue normale Playlist und vorhandene
  Live-Smart-Playlists. Gemeinsame Aufträge lösen Album-/Künstleridentitäten
  einmal auf und bauen Hauptindizes und Smart-Listen einmal pro Auftrag neu auf.
  Der erste Erzeuger unterstützt 0x19/0x2d/0x4f; weitere
  Medien- und Geräteprofile sind getrennte Arbeitspakete.
- MHOD-52-Sortierindizes und MHOD-53-Sprungtabellen für Titel, Alben, Künstler,
  Genres, Komponisten, Serien, Staffeln, Episoden und Album-Künstler erzeugen.
  Sortierfelder haben Vorrang vor Anzeigetexten; gleiche Schlüssel behalten ihre
  ursprüngliche Reihenfolge. Die Tabellen enthalten MHLT-Positionen, keine Track-IDs.
- Fest gebündelte Unicode-15-Daten für Artikelbehandlung, NFKD, Casefolding und
  Sprungbuchstaben. Sortierschlüssel werden pro identischem Ausgangstext nur einmal
  vorbereitet und für mehrere Kategorien wiederverwendet. Das vermeidet die
  wiederholte Normalisierung derselben Album-/Künstlernamen.
- Vorhandene Bibliotheksindizes einer Master-Playlist neu aufbauen. Kategorien,
  Metadatenreihenfolge, erweiterte Header, reservierte Headerbytes und Trailer
  bleiben erhalten. Unbekannte Kategorien, unvollständige Paare oder nichtnullige
  Sprungtabellen-Zeilenpadding werden ausdrücklich zurückgewiesen.
- Die primäre Master-Playlist im Datensatz 2 aus einem geparsten Datenbank-Snapshot
  aktualisieren. Track-IDs müssen eindeutig und vollständig zu dessen Einträgen
  passen. Andere Playlists und Datensätze bleiben unverändert. Nicht dekodierbare
  Sortiertexte werden nicht durch erfundene leere Titel ersetzt.
- Die Indexoperationen akzeptieren `std::stop_token` und liefern bei Abbruch einen
  eigenen Fehlercode. Eingaben bleiben auch bei einem abgebrochenen Auftrag erhalten.
- Ein separater C++-Desktopdienst lädt reale iTunesDB-/iTunesCDB-Dateien und
  liefert unveränderliche Tabellenmodelle. Suche, Filter, Sortierung und Seiten
  werden auf dem Worker berechnet; Suchschlüssel werden einmal vorbereitet.
  Neuere Aufträge verdrängen ältere Ergebnisse. Fehler oder Abbruch ersetzen
  keinen erfolgreichen Datenstand durch eine erfundene leere Bibliothek.

Dies ist **noch kein vollständiger Parser und kein Ersatz für den bisherigen
Kern**. Weitere Track-/Playlist-/Medienprofile neben dem ersten MP3-Erzeuger,
gerätespezifische Kategorien und weitere Library-/Artwork-Abhängigkeiten, HASHAB,
Bilddatei-Decoder/Skalierung/JPEG, ITHMB-Dateiverwaltung,
SQLite-Gerätedatenbanken und das Schreiben auf Geräte sind
noch zu übertragen. Eine erfolgreich indexierte Datei ist daher kein Nachweis,
dass ihr Inhalt oder ihre Gerätesignatur vollständig gültig ist.

`rewrite_database_records` und `rebuild_database_lists` liefern ausschließlich
einen **Entwurf im Speicher**.
Eine Änderung macht vorhandene Signaturen ungültig und kann abhängige Indizes
veralten lassen. Die rohe Signatur bleibt als Quelldatum erhalten; sie wird nicht
als gültig ausgegeben. Vor einem zukünftigen Geräte-Schreibweg müssen die jeweils
betroffenen Indizes neu aufgebaut, fachliche Regeln geprüft und die Daten signiert
werden. Die Funktion selbst führt keine Dateioperation aus. Der normale Lesepfad
benötigt keine editierbaren Dokumente pro Track.

Headerwerte verwenden bewusst noch die **rohen Geräteeinheiten**: Mac-Zeitstempel
werden nicht als Unix-Zeit ausgegeben; `sample_rate_1` bleibt 16.16-Festkomma.
Die Zeitumrechnung erfolgt ausdrücklich über `DeviceTimeContext`; weitere
fachliche Konvertierungen sind noch offen. Die Diagnose konvertiert rohe Header nicht.
Die JSON-Diagnose gibt ganze Zahlen als exakte Zeichenketten und Rohfelder als Hex
aus. Unbekannte Textkodierungen werden opak erhalten. UTF-8/UTF-16LE ersetzen
fehlerhafte Zeichen wie die Python-Referenz, während die Originalbytes erhalten bleiben.

`deintunes-db-inspect` liest ausschließlich den explizit angegebenen Dateipfad.
Es entdeckt und verbindet keine Geräte. Die Tests verwenden temporäre Dateien;
es finden keine iPod-Schreibzugriffe statt. Standard-Dateigrenze: 512 MiB.

## Bauen

Mit einem vorhandenen C++20-Compiler:

```powershell
cmake -S cpp -B cpp/build -DCMAKE_BUILD_TYPE=Release
cmake --build cpp/build --config Release
ctest --test-dir cpp/build -C Release --output-on-failure
```

Private Windows-Toolchain für diesen Entwicklungsrechner:

```powershell
.venv\Scripts\python.exe -m pip install --only-binary=:all: -r cpp/requirements-build.txt
.venv\Scripts\python.exe -m pip install --only-binary=:all: pycryptodome==3.23.0 Pillow==11.3.0 numpy==2.5.3
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build_cpp.ps1
.venv\Scripts\python.exe cpp/tests/reference_parity.py --executable cpp/build-Release/deintunes-db-inspect.exe
.venv\Scripts\python.exe cpp/tests/metadata_parity.py --executable cpp/build-Release/deintunes-db-inspect.exe
.venv\Scripts\python.exe cpp/tests/time_smart_parity.py --executable cpp/build-Release/core-probe.exe
.venv\Scripts\python.exe cpp/tests/hash58_parity.py --executable cpp/build-Release/core-probe.exe
.venv\Scripts\python.exe cpp/tests/mhod_codec_parity.py --executable cpp/build-Release/core-probe.exe
.venv\Scripts\python.exe cpp/tests/record_codec_parity.py --executable cpp/build-Release/core-probe.exe
.venv\Scripts\python.exe cpp/tests/database_rewrite_parity.py --executable cpp/build-Release/core-probe.exe
.venv\Scripts\python.exe cpp/tests/library_index_parity.py --executable cpp/build-Release/core-probe.exe
.venv\Scripts\python.exe cpp/tests/smart_evaluation_parity.py --executable cpp/build-Release/core-probe.exe
.venv\Scripts\python.exe cpp/tests/smart_materialization_parity.py --executable cpp/build-Release/core-probe.exe
.venv\Scripts\python.exe cpp/tests/smart_refresh_parity.py --executable cpp/build-Release/core-probe.exe
.venv\Scripts\python.exe cpp/tests/hash72_parity.py --executable cpp/build-Release/core-probe.exe
.venv\Scripts\python.exe cpp/tests/database_compression_parity.py --executable cpp/build-Release/core-probe.exe
.venv\Scripts\python.exe cpp/tests/podcast_grouping_parity.py --executable cpp/build-Release/core-probe.exe
.venv\Scripts\python.exe cpp/tests/artwork_database_parity.py --executable cpp/build-Release/core-probe.exe
.venv\Scripts\python.exe cpp/tests/ithmb_codec_parity.py --executable cpp/build-Release/core-probe.exe
.venv\Scripts\python.exe cpp/tests/desktop_library_parity.py --executable cpp/build-Release/core-probe.exe
.venv\Scripts\python.exe scripts/check_cpp_reference.py --build-dir cpp/build-Release --report cpp/build-Release/reference-report.json
.venv\Scripts\python.exe cpp/tests/benchmark_library_indices.py --executable cpp/build-Release/core-probe.exe --report cpp/build-Release/library-benchmark.json
cpp\build-Release\deintunes-db-inspect.exe --metadata "Pfad\zur\iTunesDB"
```

Zig stellt hier den Clang-basierten C++-Compiler bereit; die Anwendung bleibt
C++. Python organisiert nur Installation und Referenztests. Compiler und
Buildcache sind Entwicklungswerkzeuge und werden nicht ins Desktoppaket kopiert.
Tabellengenerierung und Referenzchecks verwenden CPython 3.12; die eingefrorenen
Unicode-Daten folgen dessen Unicode-15.0.0-Stand. Ein gewöhnlicher CMake-Build
mit den eingecheckten Tabellen benötigt keinen Python-Interpreter.
Die Kompressionsbibliothek zlib 1.3.2 liegt als geprüfter Quelltextauszug unter
`vendor/zlib` und wird statisch mitgebaut; dafür wird auch ein C-Compiler benötigt.
Unter Windows nutzt HASH72 CNG. Auf Linux/macOS benötigt der Build OpenSSL 3
einschließlich Entwicklungsheadern (`libssl-dev` beziehungsweise `openssl@3`).
Die Referenztests benötigen zusätzlich PyCryptodome 3.23.0, Pillow 11.3.0 und
NumPy 2.5.3, bereits Bestandteil der privaten App-Entwicklungsumgebung.
Diese Pakete sind keine C++-Laufzeitabhängigkeiten.
Für eine spätere Qt-Anwendung muss der Kern mit derselben kompatiblen Toolchain
wie das verwendete Qt-SDK gebaut werden; die heutige Bibliothek ist keine
zugesicherte MSVC-Binärschnittstelle.

## Prüfungen

CTest prüft binäre Grenzen, ungültige Längen/Anzahlen, alle abgeschnittenen
Präfixe eines Formatvektors, 64-Bit-IDs und den Umgang mit opaken Datensätzen.
`reference_parity.py` lässt den vorhandenen Python-Schreiber vollständige
Datenbanken erzeugen und vergleicht den C++-Index mit dem bisherigen Parser.
Die EXE läuft dabei mit einem PATH ohne Python; Eingabedateien werden per Hash
auf Unverändertheit geprüft. Ein solcher Vergleich ersetzt keine Hardware-Abnahme.

## Übernahmeplan

| Bereich | Referenz | Stand |
| --- | --- | --- |
| Binärer Header und Containerindex | `itunesdb_parser`, `itunesdb_shared` | Erster Teil implementiert |
| Track-/Playlistmetadaten, unbekannte Felder erhalten | `mhit_parser`, `mhyp_parser`, `mhod_parser` | Lesen/Bearbeiten, Text-/URL-/Kapitelcodecs, MHIPs und erster MP3-/Root-Playlist-Erzeuger implementiert; weitere Spezialblobs, Medienprofile und Konvertierungen offen |
| Datenbank-Neuaufbau | Container- und Datensatzschreiber | Listenkomposition und MP3-/Root-Playlist-Erzeuger für Einzel- und Sammelaufträge mit IDs, Album/Künstler, Hauptindizes und Live-Smart-Listen implementiert; weitere Profile, neue Container, Gerätekategorien und Aktivierung offen |
| Referenzintegrität | Track-/Playlist-/Album-/Künstlerfelder und Hierarchie | Begrenzte, abbrechbare Diagnose und kollisionsfreie ID-Vergabe für MP3-Aufträge implementiert; fachliche Reparaturen, Indexinhalte und Geräte-Schreibfreigabe bleiben getrennte Aufgaben |
| Bibliotheksindizes | `mhod52_writer` | Alle neun Sortierkategorien, Unicode-Schlüssel und Sprungtabellen implementiert; primäre Master-Indizes aus Datenbank-Snapshots neu aufbauen möglich; weitere Datensatz-/Geräteabhängigkeiten offen |
| Gerätezeit und Preferences | `device_time` | Konvertierung und 159 Gerätezeitzonen implementiert; Zeitdaten reichen von 1903 bis 2041 und decken den iPod-u32-Bereich ab |
| Smart-Playlist-Regeln, Auswertung und Geräteformat | `mhod_spl_writer`, `spl_evaluator`, Playlistdienste | Regeln, Auswahl, flache/gruppierte Mitgliedschaften mit Kopien in 2/3/5 und atomare abhängige Live-Updates implementiert; weitere Geräteintegration offen |
| Komprimierte und SQLite-Gerätedatenbanken | `parser`, `sqlitedb_writer` | iTunesCDB-Hüllen mit zlib implementiert; SQLite-Gerätedatenbanken und Geräteintegration offen |
| Coverdatenbanken und Geräteformate | `artworkdb_*`, `device/artwork*` | ArtworkDB-Metadaten und acht ITHMB-Rastercodecs implementiert; globale/Nano-7G-Formatdefinitionen generiert; Bilddatei-Decoder, Skalierung/JPEG, automatische Geräteprofil-Auswahl und sicherer Datei-Schreibweg offen |
| HASH58, HASH72, HASHAB | `itunesdb_writer/hash*`, `device/checksum` | HASH58/HASH72 und HASHv0 im Speicher implementiert; HASHAB und Geräteintegration offen |
| Erkennung, Fähigkeiten, USB, Auswerfen | `device/*` | Offen |
| Pfadgrenzen, Geräteidentität, Sperren, Dauerhaftigkeit | `path_safety`, `write_guard`, `durability`, `write_readiness` | Offen; vor jedem Schreibweg nötig |
| Sync-Planung, Übertragung, Abbruch und Wiederherstellung | `sync/*`, Anwendungsdienste | Offen |
| Qt/C++-Oberfläche und Host-Mediathek | `gui`, Hostdienste | Lesende Qt-Widgets-Vorschau und vorhandener PC-Index angebunden; neue Host-Import-/Podcastdienste, Player und Geräte-Schreibaktionen noch offen |

Das maschinenlesbare Inventar `migration-inventory.json` enthält Pfade, Hashes,
Zeilenzahlen und direkte Qt-Importe der Python-Referenz. Es erfasst auch
Hostdienste und ist keine Liste bereits portierter Funktionen. Reproduzieren:

```powershell
.venv\Scripts\python.exe scripts/inventory_cpp_migration.py
```

Das erfasste Inventar umfasst 218 Module und 86.478 Zeilen einschließlich
Hostdiensten; acht Module importieren Qt direkt. Das ist eine Bestandsaufnahme,
keine Schätzung, wie viele Zeilen tatsächlich nach C++ übertragen werden müssen.

## Architektur für die folgenden Module

- Der Kern verarbeitet Datenmodelle und unveränderliche Eingangssnapshots.
  Qt-Widgets, Dialoge und globale Oberflächenzustände gehören in den Adapter.
- Lesen, Planen, Konvertieren und Schreiben laufen als abbrechbare Aufträge
  außerhalb des GUI-Threads. Fortschrittsmeldungen enthalten strukturierte Werte;
  die Oberfläche zeichnet sie und entscheidet über Bestätigungen.
- Pro Gerät gibt es einen serialisierten Schreibweg mit überprüfter Identität.
  Eine abgelehnte oder veraltete Vorschau autorisiert keine Übertragung.
- Datenbank-Schreiber erhalten unbekannte Felder und Ressourcen. Neue Datenbanken
  werden vollständig geprüft und dauerhaft geschrieben, bevor sie aktiviert werden.
- Lese- und Schreibmodule werden einzeln gegen Referenzvektoren, bestehende
  Parser/Schreiber und deren Fehlerfälle geprüft. Erst danach wird ihr Aufrufer
  umgestellt. GUI- und Kernmigration müssen nicht gleichzeitig abgeschlossen sein.

## Lokaler Prüfnachweis vom 29. Oktober 2026

Windows x64, Clang 20.1.2 über Zig 0.15.2, optimierter CMake-Release-Build.
CTest bestanden: gültige Container, 104 abgeschnittene Präfixe, ungültige Header,
Längen und Zähler, falsche Kindtypen, 64-Bit-ID und opake Datensätze.
Referenzabgleich bestanden: Mac-/Windows-Plattformkennung und 0/1/31/2.048 Titel,
Datensatzreihenfolge und Eintragszahlen; vier beschädigte Dateien und eine fehlende
Datei zurückgewiesen. Unicode-Pfad und unveränderte Eingabedateien bestätigt.
Die ausgeführte EXE benötigte keinen Python-Pfad. Der vollständige Parser und
Schreiber sind weiter offen; es wurde kein Hardware-Sync ausgeführt.

Die GitHub-CI-Datei definiert zusätzlich Windows-, Linux- und macOS-Builds. Diese
Jobs sind lokal vorbereitet und wurden nicht auf GitHub ausgeführt.

### Metadaten-Erweiterung

Release-Build und CTest bestanden. Der Metadatenabgleich prüft vier vollständige
Python-Referenzdatenbanken mit 0/1/31/2.048 Titeln, Album-/Künstlerdaten,
normalen Playlists, Playlistordnern, Podcastlisten und opaken Smart-Playlist-Blobs.
Alle vorhandenen rohen Headerfelder werden direkt mit den Python-Felddefinitionen
und den Dateibytes verglichen. Die Texte werden mit den bisherigen Parserergebnissen
abgeglichen. Zusätzlich: 354 Unicode-/Fehlervektoren, ältere Trackheader,
eingebettete NUL-Zeichen, nachlaufende Rohbytes und übergroße Metadatenlängen.
Eingabedateien bleiben nachweislich unverändert; kein Hardwarezugriff.

`scripts/generate_cpp_fields.py --check` verhindert unbemerkte Abweichungen der
eingecheckten Feldtabellen von der Python-Referenz. Die private Buildroutine
führt diese Prüfung vor dem Kompilieren aus. Der normale CMake-Build und die
fertige Bibliothek benötigen zur Laufzeit keinen Python-Interpreter.

### Gerätezeit, Smart-Playlist-Format und HASH58: 30. Oktober 2026

Release-Build und drei native CTest-Suiten bestanden. Der Referenzabgleich umfasst
164.066 Zeitfälle über 159 Gerätezeitzonen sowie 434 Smart-Playlist-Fälle.
Enthalten sind historische TZif-/POSIX-Grenzen, lokale Sommerzeitlücken,
mehrdeutige Ortszeiten, ältere Preferences, relative Datumsregeln, Unicode,
verschachtelte Gruppen, unbekannte Bytes und abgeschnittene Eingaben.
HASH58 stimmt in 825 Fällen einschließlich vollständiger Datenbanken mit bis zu
2.048 Titeln bytegenau mit dem bisherigen Schreiber überein. Auch veränderte
Daten, ausgeschlossene Felder, andere Signaturverfahren und ungültige Eingaben
werden geprüft. Die abgeleiteten HASH58-Schlüssel sind formatbedingt nicht
eindeutig; eine gültige Signatur ersetzt deshalb keine Geräteidentitätsprüfung.

Die bestehende Index- und Metadatenprüfung wurde nach der Erweiterung erneut
ausgeführt und bestanden. Die Diagnoseprogramme laufen ohne Python im PATH.
Die Desktopanwendung verwendet weiterhin den Python-Kern; kein Gerät wurde verändert.

Die private Buildroutine und die vorbereitete CI prüfen auch HASH58-Konstanten
und Zeitzonenfingerprints gegen ihre Quellen. Für die Zeitzonengenerierung ist
`tzdata==2026.4` ein Entwicklungswerkzeug. Die fertige Bibliothek enthält die
Tabellen selbst und benötigt weder dieses Paket noch System-Zeitzonendateien.
Eine Aktualisierung der gebündelten Daten erfordert Regeneration und Referenztests.

### Text- und Kapitelcodecs: 30. Oktober 2026

Release-Build und vier native CTest-Suiten bestanden. Zusätzlich stimmen 638
Text-/URL-Fälle und 296 Kapitelfälle mit den Python-Schreibern und -Lesern überein.
Geprüft sind alle bekannten Texttypen, lange Unicode-Texte, fehlerhafte UTF-8-Eingaben,
leere Metadaten, bis zu 500 neu angelegte Kapitel, 16-Bit-Titellängen,
Kapiteländerungen und das SQLite-Blobformat. Unbekannte Atomtypen einschließlich
nicht druckbarer FourCC-Bytes, erweiterte MHOD-Header, unbekannte Felder,
beschädigte UTF-16-Titel und Trailer überstehen das erneute Kodieren bytegenau.

Die C++-Leser prüfen jeden Atomzugriff gegen seinen direkten Elternbereich;
deklarierte Längen dürfen nicht in ein folgendes Kapitel hineinreichen.
Abgeschnittene Eingaben sowie Größen-, Knoten- und Verschachtelungsgrenzen sind
auch in der nativen Testsuite abgedeckt. Der Python-Parser ist bei manchen
beschädigten Eingaben toleranter; C++ weist diese Fälle ausdrücklich zurück.

Alle bisherigen Referenzabgleiche wurden erneut ausgeführt. Leser und
Textschreiber verwenden dieselbe aus der Referenz erzeugte Typklassifikation.
Die vorbereitete GitHub-CI führt jetzt auch sämtliche fünf Referenzprogramme
aus; ihre Windows-/Linux-/macOS-Jobs wurden noch nicht auf GitHub ausgeführt.
Es gibt weiterhin keinen C++-Schreibzugriff auf ein Gerät und keinen GUI-Wechsel.

### Datensätze und Datenbankentwürfe: 1. November 2026

Der zuvor blockierte Abschluss-Build der Text-/Kapitelcodecs wurde nachgeholt
und bestanden. Der erweiterte Release-Build besteht fünf native CTest-Suiten.
Der neue Referenzvergleich umfasst 952 Datensatzfälle und 59 Fälle für neu
erzeugte Playlist-Einträge. Dabei werden 141 unterschiedliche rohe Headerfelder
gegen die Python-Felddefinitionen und Binärbytes geprüft, einschließlich älterer
Trackheader, Gruppierungszeilen für Podcasts, normaler und intelligenter Playlists,
Album-/Künstlerdatensätzen, Überläufen und unbekannten Daten.

63 zusätzliche Fälle vergleichen vollständige Datenbankentwürfe mit aus der
Python-Referenz erzeugten Datenbanken (0/1/31/2.048 Titel, Mac-/Windows-Kennung).
Eine unabhängige Rekonstruktion liefert die Vergleichsbytes; der bisherige Python-
Parser prüft den rekonstruierten Stream ebenfalls. Geprüft sind unveränderte und
identische Ersetzungen, mehrere Änderungen in beliebiger Eingabereihenfolge,
Wachstum/Schrumpfung, unbekannte Datensätze sowie ungültige Ziele, doppelte Ziele,
leere/falsche Datensatztypen und Eingabe-/Ausgabegrößenlimits.

Die native Suite prüft zusätzlich, dass abgelehnte Feldänderungen ihre Eingabe
nicht ändern, die ursprüngliche Datenbank unverändert bleibt und eine veränderte
Datenbank ihre alte HASH58-Signatur nicht mehr besteht. Aktuelle Grenzen:
16 MiB pro bearbeitetem Datensatz, 100.000 Knoten inklusive MHODs/MHIPs,
standardmäßig 512 MiB für Eingabe und Ausgabe des Datenbank-Neuaufbaus.
Die vorbereitete CI umfasst jetzt sieben Referenzprogramme; GitHub-Jobs und
Hardware-Abnahme wurden nicht ausgeführt. Die Desktopanwendung bleibt unverändert.

### Bibliotheksindizes und Unicode: 1. November 2026

Der Release-Build besteht sechs native CTest-Suiten. 1.112.064 Unicode-Codepunkte
wurden einzeln gegen die Python-Referenz abgeglichen; die Ergebnisse werden pro
4.096 Codepunkten über einen Binärframe mit Hashvergleich geprüft. Hinzu kommen
3.298 Unicode-Prüffälle einschließlich dieser Blockvergleiche, kombinierende
Zeichen, Hangul, Artikel, Casefolding, ungültige UTF-8-Sequenzen und Eingabegrenzen.
72 Indexfälle prüfen alle neun Kategorien und Geräteoptionen, stabile Gleichstände
sowie bytegleiche MHOD-52-/MHOD-53-Ausgabe. 23 Master-Playlist-Fälle prüfen den
Neuaufbau mit Erhaltung unbekannter Daten und das Zurückweisen unsicherer Templates.
Zwölf vollständige Datenbankfälle bis 2.048 Titel prüfen zusätzlich die Anbindung
an geparste Metadaten, alle Sortierfelder, primäre Master-Mitgliedschaft und
unveränderte übrige Datensätze. Die Programme laufen ohne Python im EXE-PATH.

Die Datenbankfunktion baut ausschließlich die primären Master-Indizes neu auf.
Sie finalisiert keine Smart-Playlists, Artwork-/Albumidentitäten, weiteren Geräte-
Datensätze oder Signaturen. Das Ergebnis bleibt ein Entwurf; ein C++-Schreibweg
zum Gerät und die neue Oberfläche fehlen weiterhin. Vorab gesetzte Abbruch-Tokens
und unveränderte Eingaben bei Abbruch werden in den nativen Tests geprüft;
langlaufende Vorbereitung, Sortierung und Gruppierung prüfen den Token kooperativ.

Grenzen der Indexberechnung: 100.000 Tracks, 64 KiB je Ausgangstext, 64 MiB
verarbeitete Textbytes und 8.388.608 Codepunkte in den gemeinsam vorgehaltenen
Schlüsseln. Die Unicode-Tabellen benötigen keine Runtime-Bibliothek und werden
im privaten Build sowie in der vorbereiteten CI gegen CPython 3.12 geprüft.
Python verwendet hier [Unicode 15.0.0](https://docs.python.org/3.12/library/unicodedata.html).
Die Lizenzhinweise stehen unter `resources/licenses/unicode.txt` und `python.txt`.
Die CI umfasst jetzt acht Referenzprogramme; GitHub-Jobs wurden nicht ausgeführt.

Lokale Laufzeitmessung des optimierten Release-Builds: 10.000 Titel, neun
Sortierkategorien, drei Durchläufe, Median 37,566 ms C++ gegenüber 721,554 ms
im bisherigen Python-Schreiber (CPython 3.12.14), bei bytegleicher Ausgabe.
Das entspricht für diesen Rechenschritt etwa Faktor 19,2. Gemessen wird nur
der Indexaufbau, ohne Prozessstart, Eingabeparsing und Ausgabe-Serialisierung.
Das ist keine Messung der GUI oder eines Hardware-Syncs. Das reproduzierbare
Programm ist `cpp/tests/benchmark_library_indices.py`; sein optionaler JSON-
Messbericht gehört zu den ignorierten Buildartefakten.

### Gefundener Fehler im bisherigen Python-Schreiber

Ein erweiterter Referenzfall hat einen fehlerhaften Albumzähler aufgedeckt:
`write_mhla` gruppiert Alben nach vollständiger Identität einschließlich Serienname,
zählte aber die Einträge einer älteren `(Album, Künstler)`-Nachschlagetabelle.
Bei gleichen Album-/Künstlernamen mit unterschiedlichen Serien entstanden mehr
MHIA-Zeilen als im Header angegeben. Der Zähler verwendet jetzt die tatsächlich
geschriebenen Gruppen. Fünf Regressionstests bestehen; vier davon scheiterten
nachweislich vor der Korrektur. Die installierte App wurde nicht neu paketiert.

### Smart-Playlist-Auswertung: 1. November 2026

Der Release-Build besteht sieben native CTest-Suiten. 664 zusätzliche Fälle
vergleichen Regeln, Limits, verschachtelte Gruppen und vollständige Datenbank-
Snapshots bis 2.048 Titel mit der Python-Referenz. Alle acht bisherigen
Referenzprogramme wurden nach den gemeinsamen Unicode-/Metadatenänderungen
erneut ausgeführt und bestanden. Die vorbereitete CI umfasst neun Referenzprogramme;
GitHub-Jobs und Hardware-Abnahme wurden nicht ausgeführt.

Die native Auswertung prüft zusätzlich volle u64-Werte, relative Datumsgrenzen
bis zu extremen vorzeichenbehafteten Zeitabständen und Produkten, stabile
Sortierung, Systemzufall, Abbruch und Ressourcenlimits. Pro Auftrag gelten
100.000 Tracks, 100.000 Regelknoten, Tiefe 32, 64 KiB je Tracktext und getrennte
Budgets von 64 MiB Text und 8.388.608 gefalteten Codepunkten für kompilierte
Regeln und Textcache. Standardmäßig sind 20 Millionen Regelbesuche erlaubt.

Zufallsauswahl verwendet ohne vorgegebenen Seed Systementropie. Ein expliziter
Seed erlaubt reproduzierbare Diagnosen in derselben Implementierung; die Reihenfolge
ist weder mit Pythons Zufallsgenerator noch zwischen Standardbibliotheken zugesichert.
Die Hostoption „längste zuerst“ wird separat vor dem Limit angewandt; sie erfindet
keinen nativen Geräte-Sortierwert. Die Auswertung berechnet eine Auswahl aus einem
Snapshot. Einfrieren bei deaktiviertem Live-Update und Aktualisierung abhängiger
Playlists übernimmt die im späteren Abschnitt beschriebene Batch-Auftragssteuerung.

Die Datenbankadapter verwenden die tatsächliche Gerätepfadangabe für lokale
Ortsmasken; bei fehlender/unlesbarer Angabe bleibt der Wert unverfügbar. Artwork-
Kennung `2` bedeutet „kein Cover“ und wird nicht als wahr interpretiert.
Die reine Auswertung liefert Track-IDs; ihre Umsetzung in MHIP-Mitgliedschaften
beschreibt der folgende Abschnitt. Signaturabschluss und Geräteaktivierung fehlen.
Die Desktopanwendung verwendet weiterhin Python.

Beim Referenzabgleich wurde auch ein Rundungsfehler im bisherigen Python-Kern
behoben: Ein Minutenlimit konnte nur 59 statt 60 einsekündige Titel aufnehmen.
Auswertung und lokale Option „längste zuerst“ rechnen jetzt in ganzen Einheiten.
Vier neue Regressionstests und 55 weitere Smart-Playlist-/Albumtests bestehen.
Diese Quelltextkorrektur wurde noch nicht in die installierte App paketiert.

Die Python-Paketgrenzen `application` und `sync` laden öffentliche Dienste jetzt
bei deren erster Verwendung. Reine Playlist-Berechnungen importieren dadurch weder
Qt-Controller noch Fotofunktionen. Die bisherigen öffentlichen Namen, direkte
Submodulimporte und Editor-Typinformationen bleiben erhalten. Die 664 Vergleichsfälle
laufen auch mit `python -S`, ohne installierte GUI-/Bild-/Audiopakete. Der vorhandene
Desktop-Paketierer berücksichtigt bereits sämtliche konkreten Module als Hidden Imports.
Ein neuer Desktop-Build und eine Messung der GUI-Reaktionszeit wurden nicht ausgeführt.

Der vollständige isolierte Python-App-Testlauf besteht ebenfalls: 514 Tests und
14 Untertests erfolgreich, zwei Tests übersprungen. Dazu gehören die bisherigen
GUI-, Import-, Download-, Installer- und Updateprüfungen sowie drei neue Prüfungen
für paketfreie Playlist-Berechnung und kompatible öffentliche Exporte. Die Tests
nutzen temporäre Installationsziele außerhalb des Quellordners und echte lokale
HTTP-Testserver. Ruff ist für den gesamten Python-Quelltext und die neuen Tests
fehlerfrei. Installierte Anwendung und echte Geräte wurden nicht verändert.

### Smart-Playlist-Mitgliedschaften: 1. November 2026

`smart_materialization.hpp` ergänzt die Umsetzung einer berechneten Auswahl in
MHIP-Einträge und den Entwurf einer aktualisierten Datenbank. Vorhandene Einträge
behalten Header, IDs, Zeitstempel, unbekannte Metadaten und Trailer. Nur ihre
Positionswerte ändern sich; fehlende Positionen werden ergänzt. Neue Einträge
verwenden die tatsächliche persistente Track-ID. Optionale Eintrags-IDs und
Zeitstempel bleiben wie beim bisherigen Schreiber ungesetzt, statt Identitäten
zu erfinden. Eine Änderung der Playlist-Mitgliedschaft löscht keine Mediendatei
und keinen MHIT-Trackdatensatz.

Der Auftrag aktualisiert genau eine primäre intelligente Playlist und ihre
passenden flachen Kopien in Datensätzen 3/5. Doppelte IDs innerhalb eines
Datensatzes, widersprüchliche Einstellungen/Regeln, gruppierte Podcastzeilen,
Gerätekategorien, Master-/Ordnerlisten, unpassende Track-Identitäten und mehrdeutige
Positionen brechen den gesamten Entwurf ab. Regeln und Einstellungen bleiben
bytegenau erhalten. Nicht automatisch aktualisierte Listen bleiben standardmäßig
unverändert; eine Neuberechnung erfordert ausdrücklich `explicit_refresh`.

Die Änderungsvorschau enthält hinzugefügte/entfernte Track-IDs, eine Änderung der
Reihenfolge sowie die Zahl geänderter Playlist-Datensätze. Alle Berechnungen
verwenden unveränderliche Eingangssnapshots und unterstützen Abbruch. Der Entwurf
behält vorhandene Signaturbytes als Quelldatum; eine geänderte Datenbank ist damit
noch nicht finalisiert oder für das Gerät freigegeben. Die Batch-Erweiterung unten
ergänzt abhängige Live-Playlists. Gruppierte Podcast-Materialisierung,
Signaturabschluss im Geräteauftrag und Geräteaktivierung sind
weiterhin offen.

Der Release-Build und alle acht nativen CTest-Suiten bestehen. Das zehnte
Referenzprogramm prüft 121 zusätzliche Fälle: 73 eigenständige Playlist-Ergebnisse,
zwölf vollständige Datenbankentwürfe bis 2.048 Titel und 36 Zurückweisungen
ungültiger Eingaben. Die Ergebnisbytes stimmen mit einer unabhängigen Rekonstruktion
aus echten Python-Schreibern überein; der bisherige Parser prüft die resultierenden
Playlist-/Datenbankstreams zusätzlich. Enthalten sind Mac-/Windows-Kennung, ältere
Header, opake Zusatzdaten, eingefrorene Listen und passende Kopien in 2/3/5.
`--reference-only` prüft ausschließlich diese Referenzvektoren und meldet
ausdrücklich `cpp_checked: false`; es ersetzt keinen C++-Testlauf.

Die vorübergehende Nutzungsgrenze der automatischen Freigabeprüfung war beim
abschließenden Compileraufruf aufgehoben. Der private Build und die ergänzten
nativen Prüfungen wurden danach erfolgreich ausgeführt. Alle neun bisherigen
Referenzprogramme wurden mit den erweiterten Diagnoseprogrammen erneut ausgeführt
und bestanden. Die native Suite prüft zusätzlich den Erhalt unterschiedlicher
Zusatzdaten je Spiegelkopie, die explizite Aktualisierung eingefrorener Listen,
unbekannte eingefrorene Regeln und die Ungültigkeit der alten HASH58-Signatur nach
einer Änderung. Die vorbereitete CI umfasst zehn Referenzprogramme; GitHub-Jobs
und Hardware-Sync wurden nicht ausgeführt. Installierte Anwendung und echte
Geräte bleiben unverändert.

### Abhängige Playlists, HASH72 und iTunesCDB: 1. November 2026

Elf native CTest-Suiten bestehen. Der neue Batchvergleich gleicht 96 vollständige
Datenbankaufträge gegen die tatsächliche Python-Auftragssteuerung ab, einschließlich
unterschiedlicher physischer Playlistreihenfolge, negativer Verweise, statischer
Abhängigkeiten, expliziter Aktualisierung und Kreisbezügen. Die native Suite prüft
zusätzlich eine Kette mit 1.025 Playlists ohne rekursiven Graphdurchlauf. Berichte
und Mitgliedschaften werden gemeinsam als ein Entwurf veröffentlicht; ein Fehler
liefert keinen Teilentwurf. Grenzen: 4.096 Smart Playlists, 100.000 Regelknoten und
Abhängigkeitskanten, 64 MiB Smart-Dokumente, 512 MiB vorgemerkte Ersatzbytes und
standardmäßig 20 Millionen tatsächlich besuchte Regelknoten pro Auftrag.

632 HASH72-Fälle vergleichen die native Windows-CNG-Berechnung mit hashlib und
PyCryptodome, darunter vollständige Datenbanken bis 2.048 Titel, HashInfo-Trailer,
geänderte Chiffreblöcke, Formatgrenzen und unabhängige Prüfdaten. Ein Formatvergleich
beweist keine Geräteidentität: Die UUID gehört nicht zur historischen Signatur.
Die APIs verlangen vorhandenes Material ausdrücklich. Rückgewinnung prüft beide
AES-Blöcke, statt den kopierten Klartextrest mit sich selbst zu vergleichen.
Der Python-Kern wurde entsprechend korrigiert. Ebenso setzt er die Kennung jetzt
erst nach erfolgreicher Berechnung; ein fehlendes HashInfo verändert keine
Eingabebytes. Sechs Regressionstests bestehen, fünf scheiterten vor der Korrektur.

128 zusätzliche CDB-Fälle prüfen echte Python-Datenbanken mit 0/1/31/2.048 Titeln
und alle Kompressionsstufen 0..9. Python zlib dekomprimiert unabhängig die vom C++-
Kern erzeugten Streams; der bisherige Parser prüft deren Inhalt. Zlib-Versionen
müssen keine identischen komprimierten Bytes erzeugen. Dekomprimierte Inhalte und
übrige Headerbytes stimmen überein. Fehlerfälle prüfen abgebrochene Streams,
Adler-Prüfsummen, verkettete/nachlaufende Streams und Ein-/Ausgabegrenzen.
Ein dekomprimierter Snapshot normalisiert Kennungen/Länge und besitzt dadurch
keine gültige alte Gerätesignatur. Die native Suite prüft die Reihenfolge:
komprimieren, anschließend die tatsächlichen komprimierten Bytes signieren.

Die zlib-Quelle stammt aus dem offiziellen Archiv, dessen SHA-256 vor dem
Extrahieren einer festen Dateiliste geprüft wird. Jeder Build prüft das lokale
Manifest ohne Netzwerkzugriff. Vollständige Lizenzhinweise bleiben erhalten:
[zlib 1.3.2](https://zlib.net/), [Windows CNG](https://learn.microsoft.com/en-us/windows/win32/api/bcrypt/nf-bcrypt-bcryptencrypt),
[OpenSSL EVP](https://docs.openssl.org/3.0/man3/EVP_EncryptInit/).
Die vorbereitete CI umfasst 13 Referenzprogramme; GitHub-Jobs und reale Geräte-
Schreibzugriffe wurden nicht ausgeführt. Die installierte Python-Anwendung wurde
nicht ersetzt. ArtworkDB, SQLite, HASHAB, sicherer Geräte-Schreibweg, Hostdienste
und die Qt/C++-Oberfläche sind weiterhin offen.

Abschließender lokaler Stand: Release-Build und alle elf nativen Suiten bestanden,
alle 13 Referenzprogramme mit dem erweiterten Kern erneut bestanden. Der vollständige
isolierte Python-App-Testlauf besteht mit 520 Tests und 14 Untertests, zwei Tests
sind übersprungen. Ruff ist für den gesamten Python-Quelltext und die neuen
Referenz-/Regressionstests fehlerfrei. Generatoren und vendorte zlib-Dateien stimmen
mit ihren geprüften Eingaben überein. Die Linux-/macOS-OpenSSL-Anbindung ist in der
CI vorbereitet, wurde auf diesem Windows-Rechner jedoch nicht ausgeführt.

### Podcast-Gruppierung und gemeinsame Playlist-Materialisierung: 2. November 2026

Die zwölfte native CTest-Suite besteht. 297 neue Referenzfälle umfassen 116
kanonische Gruppenfolgen, 97 Unicode-Trim-Fälle, 46 bestehende Playlist-Änderungen,
16 vollständige Datenbankentwürfe, drei abhängige Podcast-Smart-Playlist-Aufträge
und 19 abgelehnte Eingaben. Frische Gruppen stimmen bytegenau mit dem bisherigen
Python-Schreiber überein. Eine unabhängige Rekonstruktion prüft die Änderung
bestehender MHIPs unter Erhaltung erweiterter Header, unbekannter Metadaten,
Trailer und persistenter IDs; der bisherige Parser prüft die resultierenden Streams.

Albumtexte bilden exakte, unveränderte Gruppenschlüssel. Nur neue Anzeigetitel
verwenden Unicode-15-Whitespace-Trim und gegebenenfalls „Unknown“, entsprechend
der Referenz. Vorhandene Gruppen werden über die tatsächlichen Albumwerte ihrer
Quellmitglieder zugeordnet, nicht über gekürzte oder normalisierte Titel. Dadurch
bleiben unterschiedliche leere/Whitespace-Alben mit demselben Anzeigetitel getrennt.
Bestehende Gruppen-Anzeigetitel werden bei reinen Mitgliedschaftsänderungen erhalten;
eine explizite Metadaten-/Albumumbenennung ist ein anderer Auftrag.

Gruppen-MHIPs erhalten Flag 256 und Track-ID 0; Episoden verweisen auf ihre
Elterngruppe. Ihre Positions-MHODs enthalten die eigene MHIP-ID, keinen Zeilenindex.
Neue IDs berücksichtigen bereits vorhandene und reservierte IDs. Bei mehreren
abhängigen Listen teilen sich die Aufträge einen Identitätskontext. Ein Überlauf
wird zurückgewiesen. Alte leere Gruppen ohne aus Mitgliedern ableitbare Identität
werden als entfernt ausgewiesen; es wird keine Zuordnung zu neuen Folgen erraten.
Gemischte/verwaiste Elternbezüge, doppelte IDs und uneindeutige Albumgruppen führen
zu Fehlern. Die Vorschau enthält neben Track-Änderungen auch Gruppen-Änderungen.

Die Datenbankadapter kennzeichnen opake oder doppelte Album-Metadaten als
unverfügbar. Unbeteiligte Tracks mit solchen Daten verhindern keine Aktualisierung.
Bei ausgewählten oder bereits enthaltenen Episoden werden sie ausdrücklich
zurückgewiesen. Die native Suite prüft diesen Unterschied mit tatsächlich
verändertem MHOD-Encoding in einem Datenbankstream. Dateien und MHIT-Datensätze
werden durch eine Änderung der Gruppenmitgliedschaft nicht gelöscht.

Ressourcenlimits: 100.000 Quelltracks, 64 KiB je Albumtext, 64 MiB berücksichtigte
Albumtexte, eine Million reservierte Quellverweise sowie 16 MiB/100.000 Knoten pro
Playlist-Dokument. Byte-/Knotenlimits gelten auch während des Ergebnisaufbaus;
Abbruch liefert keinen Teilentwurf. Die Unicode-Whitespace-Tabelle ist Bestandteil
des Generators und Manifests und wird bei jedem privaten Build geprüft.

`scripts/check_cpp_reference.py` startet alle 14 Referenzprogramme standardmäßig
mit zwei parallelen Prozessen. Ein Referenzmodus ohne tatsächliche C++-Ausführung
gilt dabei nicht als bestanden. Der Bericht enthält die Fingerprints beider
Diagnoseprogramme; während des Prüflaufs veränderte Binärdateien lassen den
Gesamtlauf fehlschlagen. Temporäre Prüfdateien und optionale JSON-Berichte liegen
im Buildverzeichnis und gehören nicht zum Desktop-Paket.

Die zwischenzeitliche Nutzungsgrenze der automatischen Freigabeprüfung war beim
erneuten regulären Compileraufruf aufgehoben. Release-Build und native Tests
konnten danach ausgeführt werden. Die installierte Anwendung bleibt auf ihrem
bisherigen Python-Kern; Geräte-Schreibweg und neue Qt/C++-Oberfläche sind noch offen.
Die vorbereitete CI umfasst 14 Referenzprogramme und wurde nicht auf GitHub ausgeführt.

Abschließender lokaler Prüfnachweis: Release-Build und alle zwölf nativen Suiten
bestanden. Alle 14 Referenzprogramme liefen danach erfolgreich gegen unveränderte
Binärdateien; der neue Podcast-Vergleich umfasst 297 Fälle. Die native Suite deckt
zusätzlich abgeschnittene Gruppentitel und tatsächlich opake Album-MHODs ab.
Ruff sowie die Generator-/Quellenprüfungen sind fehlerfrei. Kein Hardware-Sync und
kein neues installiertes Desktoppaket wurden erzeugt.

### ArtworkDB-Metadaten: 2. November 2026

Die API unter `include/deintunes/ipod/artwork_database.hpp` trennt die Cover-
Datenbank ausdrücklich von den gleichnamigen MHII-Künstlerdatensätzen der
iTunesDB. `read_artwork_database` erzeugt einen eigenen Snapshot,
`write_artwork_database` kodiert ihn ohne Datei-/Gerätezugriff. `artwork_catalog`
liefert typisierte Bild- und Formatverweise und validiert vorhandene Dokumente
ohne eine zusätzliche vollständige Datenbankkopie. `make_artwork_database`
erstellt neue Datenbanken für bereits vorhandene kodierte Bilddaten; es ist
kein Ersatz für verlustfreies Bearbeiten vorhandener Dokumente.

Die dreizehnte CTest-Suite prüft unter anderem direkte Eltern-/Kindgrenzen,
64-Bit-Titelverweise, opake Fotoalbumdaten, Unicode, doppelte Bild-IDs,
unbekannte String-Encodings, fehlende Dateinamen, Größenlimits und Abbruch.
117 Referenzfälle vergleichen echte Ausgaben des bisherigen Python-Schreibers
und seiner gemeinsamen Metadatenleser: 0/1/31/2.048 Bilder, alle drei bekannten
Bildcontainer-Typen, Headererweiterungen, unbekannte Datensätze/Objekte,
nachlaufende Bytes, Textpadding und fehlerhafte Größen-/Zählerangaben.
Frisch erzeugte Standarddatenbanken stimmen bytegenau überein.

Grenzen gelten beim Lesen und Ergebnisaufbau: 512 MiB insgesamt, 100.000 Knoten,
Tiefe 16 und 64 KiB UTF-8-Eingabetext beziehungsweise bis zu 128 KiB kodierter
bekannter String. Unbekannte Encodings bleiben opak; sie werden nicht als
Dateipfad interpretiert. Doppelte Bild-IDs oder mehrdeutige Dateinamen lassen
die Katalogbildung fehlschlagen, statt vorhandene Einträge zu überschreiben.
Fotoalbumlisten werden vollständig erhalten, aber noch nicht fachlich bearbeitet.

Das fünfzehnte Referenzprogramm ist im gemeinsamen Prüflauf und in der
vorbereiteten CI enthalten. Pillow 11.3.0 und NumPy 2.5.3 werden ausschließlich
vom bisherigen Python-Referenzschreiber benötigt; die C++-Programme laufen
weiter ohne Python, Pillow, NumPy oder Qt. Die Pixelkonvertierung, Prüfung
tatsächlich vorhandener ITHMB-Dateien und deren sicherer Schreibweg sind offen.

Abschließender lokaler Prüfnachweis: Release-Build und alle 13 nativen Suiten
bestanden; alle 15 Referenzprogramme liefen danach erfolgreich gegen unveränderte
Diagnoseprogramme. Der ArtworkDB-Vergleich umfasst 117 Fälle. Ruff ist für den
Python-Quelltext und alle C++-Referenzprogramme fehlerfrei. Die installierte App,
Benutzerdaten und Hardware wurden durch diese Arbeiten nicht verändert.

### ITHMB-Rastercodecs: 2. November 2026

`include/deintunes/ipod/ithmb_codec.hpp` verarbeitet vorbereitete, dicht gepackte
RGB888-Raster ohne Python, Qt, Pillow oder NumPy. Acht Formatvarianten lassen
sich tatsächlich kodieren und dekodieren: RGB565 LE/BE/BE-90°, RGB555 LE/BE,
REC_RGB555_LE, UYVY und I420. Die JPEG-Definition bleibt als bekanntes Format
sichtbar, ist aber ausdrücklich als nicht unterstützter Rastercodec ausgewiesen.
Unbekannte Formate werden nicht durch einen RGB565-Fallback ersetzt.

Das Layout enthält sichtbare Maße, gespeicherte Zeilenbreite nach der Rotation
und optionales Endpadding. Format und sichtbare Maße sind beim Konstruktor
Pflichtangaben; ein uninitialisiertes Standardlayout lässt sich nicht erzeugen.
Die Decoder erwarten genau einen vollständigen Frame;
sie raten keine Maße, beschneiden keine überzähligen Bytes und führen keine
empirischen TV-/Foto-Layoutkorrekturen aus. `ithmb_frame_bytes` liefert einen
geprüften, nicht kopierten Bytebereich innerhalb eines vorhandenen Dateipuffers.
Der Puffer muss so lange leben wie dieser Bereich. Es wird keine Datei geöffnet.
Bildgrößen sind auf 16.777.216 sichtbare und gespeicherte Pixel sowie maximal
65.535 Pixel je Dimension begrenzt. Ungerade UYVY-Breiten und ungerade/nicht dicht
gepackte I420-Raster werden abgelehnt; der Aufrufer bereitet Bildmaße ausdrücklich vor.

Die Frame-Erzeugung erfolgt ohne zusätzliche bildgroße Zwischenkanal-Arrays;
Zeilen- und Endpadding werden initialisiert. Konvertierung ist zeilenweise
abbrechbar. YUV hält die Reihenfolge der float32-Operationen der NumPy-Referenz
ein, einschließlich Clamping, Chroma-Mittelung und Abschneiden statt Runden.
Die Übersetzung dieses Moduls deaktiviert Fast-Math und FMA-Kontraktion, damit
Compiler keine abweichenden Werte an Ganzzahlgrenzen erzeugen.

Der neue Generator `scripts/generate_cpp_ithmb_formats.py` übernimmt 45 globale
Definitionen und vier Nano-7G-Coverdefinitionen unmittelbar aus der beibehaltenen
Python-Quelldatei, ohne GUI oder Bildbibliotheken zu importieren. Ein Fingerprint
schützt vor unbeabsichtigtem Auseinanderlaufen. Der private Build und die
vorbereitete CI prüfen die generierte Datei; das Quelltextpaket enthält den Generator.
Für Nano-7G-Verweise werden bekannte Overrides ausdrücklich gewählt, übrige
IDs kommen weiterhin aus der globalen Registry. Geräteerkennung folgt später.

Die vierzehnte native Suite prüft bekannte Farbvektoren, sämtliche 65.536
16-Bit-Pixelwerte für fünf Packformate, rechteckige Rotation, Padding, Profile,
Überläufe, Abbruch und das Zusammenspiel mit einer echten serialisierten
ArtworkDB. Zwei tatsächlich kodierte Nano-Frames teilen sich dabei einen
Dateipuffer; der zweite wird über seinen gespeicherten MHNI-Offset aufgelöst.

689 Referenzfälle umfassen die beiden Formatprofile, 325 Kodierungen,
335 Dekodierungen und 27 abgelehnte Eingaben. Standardformate werden mit dem
bisherigen tatsächlichen Python-Schreiber verglichen. Dichte Farbtests prüfen
alle Rot-/Blauwerte bei sieben Grünwerten für beide YUV-Codecs; separate
Decoderprüfungen decken alle 65.536 U/V-Paare bei fünf Helligkeiten ab.
Pixelvergleiche verwenden keine Toleranz.

Bei den zwei gedrehten Definitionen 1013/1020 zeigt die bisherige automatische
Geometriesuche abweichende Ergebnisse. Die neuen kodierten Bytes stimmen mit dem
bisherigen Schreiber überein; der C++-Decoder entfernt explizites Zeilenpadding
vor der Rückrotation und liefert die vollständige sichtbare Fläche. Die
Referenzprüfung bestätigt das über den bisherigen Pixeldecoder mit ausdrücklich
zugeschnittener Geometrie, statt den Fehler der automatischen Suche zu übernehmen.
Der installierte Python-Decoder wurde nicht verändert.

Abschließender lokaler Prüfnachweis: Release-Build und alle 14 nativen Suiten
bestanden. Alle 16 Referenzprogramme liefen anschließend erfolgreich gegen
unveränderte Binärdateien; darunter 689 neue ITHMB-Fälle. Ruff ist für den
Python-Quelltext, die Referenzprogramme und geänderten Hilfsskripte fehlerfrei.
Die neue Registry-Prüfung ist im Build enthalten. Die Linux-/macOS-/MSVC-CI
ist vorbereitet und wurde hier nicht ausgeführt. Kein Geräte-Schreibzugriff
und kein Austausch der installierten Desktopanwendung fanden statt.

JPEG/PNG-Dateien einlesen, skalieren und JPEG ausgeben, unbekannte bestehende
Geometrien auflösen sowie ITHMB-Dateien dauerhaft schreiben/aktivieren bleiben
offen. Die vorhandene Desktopanwendung verwendet weiterhin den Python-Kern.

### Lesende Desktop-Anbindung: 2. November 2026

`deintunes_desktop_services` mit der API unter
`include/deintunes/desktop/library.hpp` ist die erste Desktop-Integration des
C++-Kerns. Sie besitzt noch kein Fenster und verwaltet noch keine lokale
PC-Mediathek. Stattdessen verarbeitet sie tatsächlich geladene iTunesDB-/
iTunesCDB-Dateien als unveränderliche Gerätemodelle. Der ursprüngliche
Datenbank-Snapshot bleibt erhalten; Datumsspalten behalten ausdrücklich ihre
rohen Mac-Zeiteinheiten für die spätere UI-Konvertierung.

Ein `LibraryReader` besitzt einen Worker, höchstens einen wartenden Auftrag und
eine ausstehende Statusmeldung. Öffnen oder Abfragen liefert sofort ein Ticket.
Neuere Aufträge brechen ältere ab und verhindern deren Veröffentlichung.
Die Oberfläche nimmt Meldungen auf ihrem eigenen Thread entgegen; der Worker
ruft keine UI-Funktion auf. Ein fehlgeschlagener Auftrag liefert einen Fehler,
keine erfundene leere Bibliothek. Der Aufrufer kann den zuletzt erfolgreich
geladenen Snapshot behalten. Beim Beenden wird der Worker gestoppt und verbunden.

Der File-Reader akzeptiert reguläre Dateien, liest in 64-KiB-Blöcken und prüft
Länge sowie Zeitstempel auf typische Änderungen während des Einlesens. Er
schreibt oder sperrt kein Gerät und bestätigt keine Geräteidentität. Limits:
standardmäßig 64 MiB Datenbankbytes, 100.000 Tracks, 128 MiB konservatives
Text-/Suchschlüsselbudget und höchstens 1.000 ausgegebene Zeilen je Seite.
Diese Leseprüfung ist keine Freigabe für einen späteren Sync.

Titel, Künstler, Album und Genre werden einmal extrahiert und per Unicode-
Casefold für Suche und Sortierung vorbereitet. Fehlende, doppelte oder opake
Texte bleiben unverfügbar. Filter und Sortierung arbeiten auf dem Snapshot;
Seiten enthalten Quellzeilenindizes statt Kopien aller Tracks. Abfragen öffnen
die ursprüngliche Datei nicht erneut. Die primären Playlists kommen aus
Datensatz 2, während die eigenständigen Kopien 3/5 in der Datenbank erhalten bleiben.

Index- und Metadatenparser akzeptieren nun optional `std::stop_token` und prüfen
Abbruch auch zwischen Datensätzen, Metadatenobjekten und Playlist-Einträgen.
Die CDB-Hülle reicht das Token beim Indexieren weiter. Ein einzelnes Datei-
Read oder die Dekodierung eines einzelnen Textobjekts ist damit keine
unterbrechbare Betriebssystemoperation. Diese Arbeit bleibt auf dem Worker;
beim Schließen wartet dessen Besitzer auf das Ende der gerade laufenden Operation.

Die fünfzehnte native Suite prüft unter anderem Unicode-Suche, stabile
Sortierung, Seiten, Kategorien, 64-Bit-IDs, CDB-Lesen, Grenzwerte, schnelle
Auftragswechsel, Fehler, Abbruch, Lebensdauer und Schließen des Workers.
Eine tatsächlich erzeugte Datei mit Unicode-Pfad wird gelesen; nach dem
Entfernen der Quelle lässt sich ihr vorhandener Snapshot weiter abfragen.
305 neue Referenzfälle vergleichen reale Python-Schreiber-/Parserausgaben mit
0/1/31/2.048 Tracks, primären Playlists, beiden Hüllenformaten und gecachten
Abfragen. Fehlerhafte neue Quellen ersetzen den vorherigen Snapshot nicht.

Abschließender lokaler Prüfnachweis: Release-Build und alle 15 nativen Suiten
bestanden. Alle 17 Referenzprogramme liefen anschließend erfolgreich gegen
unveränderte Binärdateien. Ruff ist für den Python-Quelltext, Referenzprogramme
und geänderten Hilfsskripte fehlerfrei. Die CI ist vorbereitet, wurde hier aber
nicht auf GitHub ausgeführt. Die installierte Python-Anwendung und reale
Geräte wurden nicht verändert. Das erste startbare Qt/C++-Fenster ist jetzt
der nächste Meilenstein; siehe [Desktop-Plan](DESKTOP-PLAN.md).

### Startbare Qt/C++-Datenbankansicht: 2. November 2026

`build-Qt-Release/app/DeinTunes.exe` ist eine tatsächlich gebaute, eigenständig
startbare Qt-Widgets-Anwendung. `../Start-DeinTunes-CPP.vbs` startet sie ohne
Terminal. Sie lädt echte iTunesDB-/iTunesCDB-Dateien über den nativen Dateidialog
oder ein optionales Dateipfadargument. Der Standardstarter der bisherigen App
wurde nicht umgestellt.

```powershell
.venv\Scripts\python.exe -m pip install --only-binary=:all: -r cpp/requirements-build.txt -r cpp/requirements-desktop.txt
.venv\Scripts\python.exe scripts/setup_cpp_qt.py --download
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build_cpp_desktop.ps1 -Deploy
```

Das SDK verwendet Qt 6.11.3 und dessen MinGW-13.1.0-Compiler. Offizielle Quellen,
Archivgrößen und feste SHA-1-/SHA-256-Prüfsummen sind in `qt-sdk-manifest.json`
festgehalten. Quellen: [Qt-Paket](https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt6_6113/qt6_6113_mingw/),
[MinGW-Paket](https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/tools_mingw1310/).
Es gibt keine Systeminstallation oder dauerhafte PATH-Änderung. Der ignorierte
Entwicklungs-Cache gehört nicht in das Anwendungs- oder Quelltextpaket.
`setup_cpp_qt.py` ohne `--download` prüft nur die bereits vorhandenen SDK-Pfade.
Der normale Clang-Kernbuild bleibt unabhängig von Qt und verwendet ein anderes
Buildverzeichnis. Ein beliebiger kompatibler Qt-Build kann alternativ über
`-DDEINTUNES_BUILD_DESKTOP=ON` in CMake eingeschaltet werden.

Die Ansicht besitzt virtuelle Tabellen-/Baummodelle, echte Suche und Sortierung,
die sechs Medienkategorien sowie gespeicherte Playlists rechts. Ganze gefilterte
Zeilenindizes werden außerhalb des UI-Threads erzeugt und als unveränderliche
Auswahl übergeben. Dadurch werden auch mehr als 1.000 Titel vollständig
scrollbar, ohne Widgets je Titel oder neue Sortierung bei jedem Scrollen.
Playlist-Mitgliedschaften erhalten Reihenfolge und Wiederholungen; fehlende
referenzierte Titel führen zu einem Fehler statt still entfernt zu werden.
Das bisherige API für begrenzte Seitenabfragen bleibt erhalten.

Menüs, Kontextmenü und Dialoge verwenden den nativen Qt-/Windows-Stil ohne
globale Stylesheets. Ansicht enthält Hell/Dunkel/System und Deutsch/Englisch;
Hilfe enthält Projekt-/iOpenPod-/Lizenzhinweise. Die Qt-Basisübersetzung für
Deutsch wird mitgeführt. Sprache und Darstellung sind in dieser Vorschau noch
Sitzungseinstellungen. Es gibt keine wirkungslosen Sync-, Lösch- oder Player-
Bedienelemente. PC-Mediathek, Podcast-Abos, Wiedergabe, Coverdarstellung und
sicheres Geräteschreiben bleiben weitere Arbeitspakete.

Die Fensterprüfung testet Modellinvarianten, tatsächliche Dateiausgabe/-eingabe,
4.096 virtuelle Zeilen, Unicode-Suche, Kategorien, Playlist-Reihenfolge, lange
Laufzeiten, Theme-/Sprachwechsel, Fehler und veraltete Aufträge. Unter Windows
wurden Dateidialog, geladene Prüfdatenbank, Podcastfilter, Hellmodus und natives
Rechtsklickmenü zusätzlich mit dem Computer-Use-Skill geprüft. Die dafür erzeugte
Datei enthält ausschließlich nicht persönliche Protokoll-Prüfdaten und wird
nicht in der Anwendung vorgegeben oder in ihre Binärverteilung kopiert.

Der GCC-Build machte eine konservative Array-Bounds-Diagnose bei der früheren
Vector-Vergrößerung von HASHv0 sichtbar. Der Encoder legt jetzt einmal den
vollständigen, geprüften Ausgabepuffer an und kopiert feste Bereiche. Die
Kodierung bleibt bytegleich und besteht sämtliche HASH72-Referenzfälle.

Lokaler Abschlussstand: Qt/MinGW-Release-Build mit allen 16 CTest-Suiten bestanden,
Clang-Kernbuild mit allen 15 Suiten bestanden; alle 17 Referenzprogramme liefen
mit beiden Compilern erfolgreich gegen unveränderte Diagnoseprogramme.
Ein zusätzlicher Start der bereitgestellten EXE mit `--version` funktioniert
mit einem PATH ausschließlich aus Windows System32, ohne Python- oder SDK-Pfade.
Das Laufzeitpaket enthält nur die benötigten Qt-/Compilerbibliotheken, Übersetzung
und Lizenzhinweise. Es enthält keinen Compiler, kein SDK und keinen Python-
Interpreter. Beide vorbereiteten GitHub-CI-Abläufe wurden hier nicht auf GitHub
ausgeführt. Die bisherige installierte Anwendung und reale Geräte wurden nicht
verändert.

Sicherheitsanforderungen für spätere Schreibmodule: pro Gerät manuelle Verwaltung
als Standard; konkrete Vorschau und Bestätigung vor nichtmanuellem Sync;
ausdrückliche Zustimmung zu Löschungen; keine automatische Entfernung nach
Hörstatus; Abbruch und Fehler dürfen keine unvollständige Datenbank aktivieren.
Unbekannte Felder und getrennte Playlist-Datensätze müssen erhalten bleiben.
Hardwarefreigabe erst nach Format-, Roundtrip-, Fehlerfall- und Gerätetests.

### Lesender PC-Mediathekindex: 2. November 2026

**Datei → PC-Mediathekindex öffnen…** liest einen vorhandenen
`data/library/media-index.sqlite3` der bisherigen DeinTunes-Anwendung. Alternativ:
`DeinTunes.exe --pc-index "C:\Pfad\media-index.sqlite3"`. Ein gleichzeitig
angegebenes iPod-Dateipfadargument wird abgewiesen; beide Quellen können danach
über Datei geöffnet werden. PC-Kategorien stehen links, die separat geöffnete
iPod-Datenbank rechts. Der Wechsel nutzt die vorhandenen unveränderlichen
Datenstände. PC-Musik startet als Titelliste. Beide Quellen verwenden dieselben
Tabellen, Suchschlüssel, Sortierung, Abstände und Spracheinstellungen.

Der SQLite-Adapter gehört zur Qt-Schicht; die Kernbibliothek benötigt weiterhin
weder Qt noch SQLite. Einlesen und Abfragen laufen auf demselben begrenzten
Worker. SQL-Verbindungen entstehen und enden dort. SQLite wird explizit nur
lesend mit kurzem Sperrtimeout geöffnet. Der bestehende Scan-Snapshot bestimmt
die Mitgliedschaft; nicht referenzierte ältere Cache-Einträge werden nicht
geladen. Mehrere gespeicherte Sammlungen werden ausgewählt und niemals still
gemischt. Ein parametrisiertes `json_each`-Join nutzt den vorhandenen Pfadindex,
ohne Metadaten sämtlicher alter Scans einzulesen. Quelle und WAL bleiben dabei
bytegleich. Schema, JSON, Pfadzuordnung, IDs, Zeiten und Speicherbudgets werden
geprüft; Fehler erhalten die vorherige Ansicht.

Der Index zeigt den letzten abgeschlossenen Scan, keine erneute Prüfung der
Dateien. Ein dort gespeicherter Pfad kann inzwischen fehlen. Das ist keine
Freigabe für Geräte-Schreiboperationen. Neue Importe und Tag-Scans, der volle
RSS-Katalog mit Abos/Downloads, lokale Playlistdefinitionen und der Player sind
noch nicht angebunden. Die PC-Playlist-Kategorie zeigt deshalb keinen erfundenen
Nullbestand. Die installierte Anwendung bleibt die vollständigere Arbeitsversion.

`host_index_parity.py` erzeugt mit dem echten Python-`MediaIndex` und `PCTrack`
laufende WAL-Datenbanken und vergleicht die C++-Ausgabe. Geprüft werden Unicode-
Pfade, alle Medienkategorien, Datumswerte, mehrere Sammlungen und unveränderte
Quell-/WAL-Bytes. Die native Host-Suite ergänzt Abbruch, Sperren, beschädigte
Datensätze und Budgets; die Fensterprüfung testet getrennte PC-/iPod-Modelle,
Kategorien, Sprachwechsel und Fehlererhalt. Der Desktop-Build führt diesen
Kompatibilitätsvergleich automatisch aus. Die Bereitstellung enthält Qt Sql und
ausschließlich den benötigten SQLite-Treiber, keine anderen SQL-Clienttreiber.

Aktuell bestanden: 17 Qt/native CTest-Suiten sowie 15 Suiten im unabhängigen
Clang-Kernbuild; der Python/C++-PC-Indexvergleich besteht alle drei Fälle.
Alle 17 bestehenden Format-/Verhaltensreferenzprogramme bestehen gegen die
unveränderten aktuellen Clang-Binärdateien. `check_cpp_desktop_runtime.py` prüft
die bereitgestellte Anwendung und den SQLite-Treiber mit einem PATH ausschließlich
aus Windows System32. Dafür wird die native Host-Prüf-EXE kurz in das App-Verzeichnis
kopiert und anschließend entfernt; sie gehört nicht zum Laufzeitpaket. Der
Bereitstellungsbuild führt diese Prüfung automatisch aus. Eine
erneute Windows-Sichtprüfung dieser Erweiterung konnte wegen verweigertem
Desktopzugriff des Computer-Use-Werkzeugs (`GetCursorPos`, Fehler 5) nicht
abgeschlossen werden. Die vorherige Sichtprüfung betrifft die iPod-Datenbankansicht.

### Struktureller Listenaufbau: 2. November 2026

`rebuild_database_lists` in `database_rebuild.hpp` ergänzt den bisherigen
Datensatzaustausch. Jede Änderung nennt den exakten Quelloffset eines vorhandenen
bekannten Dataset-Containers und dessen vollständige neue Datensatzfolge.
Ein Eintrag verweist auf einen unveränderten Datensatz derselben Quellliste oder
enthält einen neuen vollständig kodierten MHIT-/MHYP-/MHIA-/MHII-Datensatz.
Die Listen der Typen 1/6/10, 2/3/5, 4 und 8 können so befüllt, geleert oder
umgeordnet werden. Dataset-Container selbst werden nicht neu erzeugt oder entfernt.

Die Komposition erhält die ursprüngliche Dataset-Reihenfolge, reservierte und
erweiterte Container-/Listenheader, unveränderte vollständige Datensätze und
unbekannte Dataset-Inhalte bytegenau. Nur die notwendigen Zähler und Längen
werden angepasst. Quellverweise in fremde Listen, doppelte Verweise, doppelte
Dataset-Aufträge, innere Bytepositionen und falsch typisierte oder beschädigte
neue Datensätze werden zurückgewiesen. Bereits vor der Indexallokation gelten
Budgets für Quell-Datasets und -Datensätze. Der Ergebnisumfang wird vor dem
Ausgabepuffer berechnet; auch eine große Quelle darf in ein kleineres
Ausgabebudget schrumpfen. Unveränderte Daten werden in abbrechbaren Blöcken
kopiert. Ganze Quelldatensätze brauchen keine zusätzlichen editierbaren Kopien.

Das Ergebnis meldet pro bearbeiteter Liste Quell-/Ergebnisanzahl, neue Datensätze
und strukturell entfernte Quelloffsets. Diese Angaben sind keine Löschfreigabe:
Vollständige neue Datensatzbytes gelten strukturell als Einfügung, selbst wenn
sie einen entfernten Datensatz fachlich ersetzen. Der spätere Sync-Plan muss
Identitäten und Abhängigkeiten gesondert abgleichen und Bestätigungen an genau
diesen Quell-/Zielstand binden. Die vorhandenen Geräte-Schreibpfade werden nicht
auf die neue Funktion umgestellt. Sie arbeitet nur im Speicher, bereinigt keine
Referenzen automatisch und behauptet keine gültige Signatur eines geänderten
Entwurfs. Master-Playlists, Album-/Künstler-/Artwork-Abhängigkeiten, neue
Dataset-Container, Kompression und Signierung sind weiterhin gesonderte Schritte.

`database_rebuild_parity.py` vergleicht 352 Fälle bytegenau mit einer unabhängigen
Zusammensetzung aus echten Python-Datensätzen. Der bisherige Python-Parser liest
alle gültigen Ergebnisse erneut. Abgedeckt sind Mac-/Windows-Kennungen,
0/1/13/513 Titel, neue Titel und Playlists, Änderungen in 2/3/5, Album-/Künstler-
Datensätze, vorher leere Listen, Unicode, feste Zufallspermutationen, Entfernungs-
meldungen, Größenbudgets und ungültige Quellverweise. Die native Suite prüft
zusätzlich erweiterte Header, unbekannte Daten, Quellunveränderlichkeit, Abbruch
und die ungültig gewordene alte HASH58-Signatur. Die Fälle bestehen mit Clang
und MinGW. Der Kernbuild besteht 16 Suiten, der Qt-/MinGW-Build 18 Suiten
einschließlich unveränderter PC-/Geräteansichten. Die neue Referenzprüfung ist
im gemeinsamen Referenzrunner und in der vorbereiteten plattformübergreifenden
Kern-CI aufgenommen; die CI wurde hier nicht auf GitHub ausgeführt.

### IDs und Referenzen: 2. November 2026

`inspect_database_references` aus `database_references.hpp` prüft einen bereits
geparsten unveränderlichen Datenstand. Doppelte/fehlende Track- und persistente
IDs, widersprüchliche belegte ID-Aliase und nicht auflösbare Album-, Künstler-
oder Album-Beispieltitelverweise werden gemeldet. Playlist-Identitäten sind
innerhalb eines Dataset-Typs eindeutig; Kopien in 2/3/5 werden weder vereinigt
noch auf identische Mitglieder festgelegt. Normale Playlists dürfen Titel
wiederholen. Die primäre Master-Playlist muss jeden vorhandenen Titel genau
einmal enthalten. Nichtzero persistente MHIP-Trackverweise werden gegen den
tatsächlich referenzierten Track geprüft; ungesetzte optionale Verweise bleiben
ungesetzt. Globale oder gerätespezifische ID-Vergabekonventionen sind damit
nicht pauschal abgenommen.

Podcast-Gruppen werden von echten Trackeinträgen unterschieden. Gruppenheader,
lokale MHIP-Identitäten, Gruppenverweise und unbekannte Gruppierungsflags werden
geprüft. Playlist-Eltern müssen existieren und Ordner sein; zyklische Elternketten
werden iterativ erkannt. Die native Prüfung enthält eine rückwärts angeordnete
Kette mit 10.000 Ordnern. Sie benötigt weder Rekursion noch wiederholtes
Durchlaufen aller Vorfahren. Feldpositionen stammen zur Übersetzungszeit aus den
generierten Felddeskriptoren, nicht aus nochmals abgeschriebenen Zahlen.

Der Bericht enthält stabile Fehlercodes, Quelldatensatz, 64-Bit-ID und gegebenenfalls
den zugehörigen Gegenoffset. Dataset-/Datensatz-/Eintragsbudgets werden vor dem
Aufbau der Zuordnungstabellen geprüft. Ein zu kleines Meldebudget liefert
`complete=false`; ein Teilbericht kann niemals `references_consistent()` ergeben.
Abbruch liefert den vorhandenen Cancelled-Fehlercode. Unbekannte Dataset-Typen
werden als ungeprüft aufgeführt und unverändert belassen. Nichtleere Tracklisten
in den bisher als Stubs behandelten Datensätzen 6/10 werden ausdrücklich gemeldet.

Dies ist eine Prüfung der genannten Identitäten und Verweise, kein allgemeines
„Datenbank gültig“ oder „schreibbereit“. Smart-Regelabhängigkeiten prüft weiterhin
der separate Smart-Refresh-Baustein. Artwork, physische Medienpfade, Sortierindex-
inhalte, Signaturen, Gerätefähigkeiten, Löschbestätigungen und Commit-Schutz sind
weitere Prüfungen. Die Funktion weist keine neuen IDs zu, ändert keinen Inhalt
und beseitigt keine Fehler stillschweigend. Die Kombination mit dem Listenaufbau
wird unter anderem mit einem entfernten, weiterhin in Playlists referenzierten
Track geprüft. Der Bericht meldet den verbliebenen Verweis.

`database_references_parity.py` prüft 446 Fälle gegen echte vom Python-Writer
erzeugte Datenbanken und gezielte Beschädigungen. Der bisherige Parser liest
deren Container unabhängig ein. Enthalten sind Mac-/Windows-Kennung,
Datenbankversionen 0x19/0x4F, leere und befüllte Bibliotheken, große persistente
IDs, erlaubte Titelwiederholungen, getrennte Kopien, Podcastgruppen, falsche
Verweise, IDs und Master-Zähler sowie abgeschnittene Fehlerberichte. Diese Fälle
bestehen mit Clang und MinGW; 17 Clang-Kernsuiten und 19 Qt-/MinGW-Suiten sind
grün. Die neue Referenzprüfung ist im gemeinsamen Runner und der vorbereiteten
Kern-CI enthalten; die CI wurde hier nicht auf GitHub ausgeführt. Es gab keine
Gerätezugriffe oder Änderungen an der installierten Anwendung.

### Neuer Musiktitel mit Playlist: 3. November 2026

`prepare_music_addition` aus `music_addition.hpp` verbindet die bisherigen
Formatmodule zu einem echten Erzeugungsablauf. Für die Datenbankversionen
0x19, 0x2d und 0x4f entstehen neue MP3-MHITs mit 328/504/624 Byte großen Headern.
Der Aufrufer übergibt tatsächliche Mediendaten und einen ausdrücklich gesetzten
Zeitpunkt/Gerätezeitkontext. Diese Funktion liest, kopiert oder transkodiert
keine Audiodatei und ersetzt keinen Medien-Probe-Dienst. Der erste Profilumfang
umfasst Titel, Künstler, Album/Album-Künstler, Genre, Größe, Laufzeit, Bitrate,
Abtastrate, VBR sowie einfache Titel-/Disc-/Jahresangaben. Cover, Kapitel,
Gapless-Daten, andere Medienformate und deren Einstellungen folgen gesondert.

Ein pro Auftrag verwendeter `DeviceIdentityAllocator` erhält alle vorhandenen
Identitäten. Neue 32-Bit-Record-IDs liegen oberhalb der aktuellen Track-/Album-/
Künstler-/Komponisten-IDs. Bei Erschöpfung wird abgebrochen, nicht umgebrochen
oder eine alte ID umnummeriert. Persistente 64-Bit-IDs kommen standardmäßig
aus Windows CNG beziehungsweise OpenSSL RAND. Null und Kollisionen mit bekannten
Track-, Playlist-, Album-/Künstler-SQL-, Eintrags- und Datenbankidentitäten werden
höchstens 128 Mal erneut gezogen. Eine injizierte ID-Quelle unterliegt denselben
Prüfungen; sie ermöglicht deterministische tatsächliche Entwürfe und Referenztests.

Einfache Alben und Künstler werden anhand eindeutiger exakter Metadaten
wiederverwendet oder neu angelegt. Abweichende Groß-/Kleinschreibung wird nicht
heuristisch zusammengeführt. Podcast-/Serien-/Compilation-Alben werden nicht
als normale Musikalben wiederverwendet. Mehrdeutige oder benötigte opake Texte
brechen die Vorbereitung ab. Neue MHIA-/MHII-Zeilen erhalten echte SQL-IDs und
gegebenenfalls den repräsentativen Trackverweis. Alte Trackdatensätze bleiben
bytegleich. Medienpfade müssen im unterstützten kanonischen Music/F00..F99-
Bereich liegen, einfache sichere MP3-Dateinamen haben und dürfen auch bei
Groß-/Kleinschreibungsvarianten noch nicht referenziert sein. Eine physische
Gerätepfadprüfung vor dem Schreiben ist weiterhin erforderlich.

Der primäre Master und vorhandene vollständige flache Dataset-3-Master erhalten
den neuen Track samt persistentem Verweis und neu aufgebauten Bibliotheksindizes.
Teil-/Gruppen-Master werden nicht geraten. Alte Indexvorlagen werden gegen die
alte Titelzahl validiert; deren neue Zeilen gegen die neue Mitgliedschaft aufgebaut.
Header, Reservierungen und Trailer bleiben dabei erhalten. Optional wird eine
neue normale Root-Playlist in Dataset 2 erzeugt, die diesen neuen Titel enthält.
Andere normale Listen bleiben unverändert. Der vorhandene Smart-Refresh wertet
anschließend berechtigte Live-Listen aus; eingefrorene Listen bleiben eingefroren.
Die tatsächlichen Smart-Änderungen gehören zum Ergebnis, damit sie im späteren
Sync-Plan berücksichtigt werden können.

`MusicAdditionDraft` besitzt einen unveränderlichen vollständigen Datenstand,
die vergebenen IDs und den erneuten Referenzbericht. Firmware-Kategorien aus
Dataset 5 werden ausdrücklich als noch zu finalisierende Playlist-IDs gemeldet.
Unbekannte Datasets bleiben erhalten und im Referenzbericht ungeprüft sichtbar.
Das Ergebnis ist deshalb keine vollständige Gerätefreigabe: Kategorie-/Geräte-
Finalisierung, Dateistaging, Signierung/Kompression, Gerätebindung, Vorschau/
Bestätigung und geschützter Commit fehlen weiterhin. Der ursprüngliche
Einzeltitel-Ablauf ist inzwischen ein Wrapper des unten beschriebenen
Sammelauftrags; auch einzelne Titel durchlaufen dieselben Prüfungen.

Die sieben kanonischen Formatvorlagen in `generated_authoring.hpp` werden mit
`generate_cpp_authoring.py` aus den beibehaltenen Python-Schreibern erzeugt und
bei beiden lokalen Builds geprüft. Identitäten und Zeiten sind darin ungesetzt;
der C++-Erzeuger setzt echte Werte und erstellt Metadaten/Einträge tatsächlich.
Das sind Formatdefaults, keine Beispielmediathek und keine Python-Laufzeitfunktion.
Ein Referenzfehler zeigte, dass der generische Python-Feldschreiber beim Leeren
einzelner IDs auch ausgelassene Formatflags zurücksetzte. Die Generierung löscht
jetzt ausschließlich die bezeichneten Identitätsfelder und erhält MP3-/Playback-
Defaults. Native Tests prüfen diese Flags zusätzlich ausdrücklich.

Die ursprüngliche Prüfung verglich 144 vollständige Entwürfe bytegenau mit
unabhängiger Python-Zusammensetzung aus Originalschreibern und Sortierindizes.
Enthalten sind Mac-/Windows-Kennung, drei Versionen, leere und bestehende
Bibliotheken, zweiter Titel, Wiederverwendung, Unicode, Live-/Frozen-Smart-Listen,
ID-Kollisionen und ungültige Eingaben. Der native Test ergänzt OS-RNG, ID-
Erschöpfung, unveränderte Quellen, ungültige alte Signaturen, Mehrdeutigkeit und
Abbruch während der ID-Erzeugung. 18 Clang-Kernsuiten und 20 Qt-/MinGW-Suiten
sowie die 144 neuen Referenzfälle mit beiden Compilern bestehen. Alle
20 gemeinsamen Referenzprogramme sind auf dem finalen Clang-Stand grün;
die Diagnoseprogramme stimmen weiterhin mit den im Prüfbericht festgehaltenen
Binär-Hashes überein. CI und
Quelltextpaketierung berücksichtigen Generator, Vorlagen und neue Prüfungen;
ein neues Release oder ein Hardware-Schreibtest wurde nicht durchgeführt.

### Gemeinsamer MP3-Import: 3. November 2026

`prepare_music_batch_addition` nimmt einen `std::span<const NewMp3Track>` und
bereitet alle Titel in einem gemeinsamen Auftrag vor. Bestehende Pfade sowie
benötigte Album-/Künstleridentitäten werden einmal indiziert. Neue Titel teilen
passende neu erzeugte Album-/Künstlerdatensätze; der erste Titel eines neuen
Albums bleibt dessen repräsentativer Track. IDs und Einträge folgen der
Eingabereihenfolge. Optional entsteht eine neue normale Root-Playlist mit allen
neuen Titeln in genau dieser Reihenfolge. Bestehende normale Listen werden
dadurch nicht umgeschrieben oder ersetzt.

Die vollständige Mitgliedschaft wird zunächst zusammengestellt, danach werden
die Indizes je Hauptplaylist neu aufgebaut und die Listen gemeinsam komponiert.
Anschließend läuft ein abhängiger Smart-Refresh über den vollständigen neuen
Bestand. Es gibt keine vollständige Datenbankkomposition pro Eingabedatei.
`prepare_music_addition` verwendet denselben Ablauf mit einem Titel und erhält
seine bisherige Schnittstelle und Vergabereihenfolge.

Der Auftrag akzeptiert 1 bis 10.000 Eingaben, höchstens 100.000 resultierende
Tracks und insgesamt 64 MiB UTF-8-Eingabetext. Die bestehenden strengeren
Record-/Datenbank- und einzelnen Textbudgets gelten zusätzlich. Eingabefehler
oder doppelte Zielpfade, auch bei Groß-/Kleinschreibungsvarianten, brechen vor
der ID-Vergabe ab. Fehler und kooperativer Abbruch geben keinen Teilentwurf
zurück und verändern die Quelle nicht. Nicht benötigte Album-Künstlerfelder
bleiben unangetastet; für eine tatsächlich benötigte Identität werden
mehrdeutige Daten weiterhin zurückgewiesen.

`MusicBatchAdditionDraft` enthält den unveränderlichen Gesamtdatenstand, ein
Manifest der neuen Track-/Album-/Künstler-IDs in Eingabereihenfolge, die neue
Playlist-ID, tatsächliche Smart-Änderungen und den erneuten Referenzbericht.
Firmware-Kategorien bleiben ausdrücklich als zu finalisieren ausgewiesen.
Die Methode prüft oder kopiert keine physischen Audiodateien und ist keine
Geräte-Schreibfreigabe. Medienprüfung, weitere Formate, Geräteprofil,
Dateistaging, Signatur/Kompression, Bestätigung und geschützter Commit bleiben
die nächsten Kernschritte. Die bisherige Python-Oberfläche verwendet diesen
C++-Ablauf noch nicht.

Die erweiterte Referenzprüfung umfasst 253 Fälle mit vollständigem Bytevergleich
beziehungsweise erwarteter Zurückweisung. Dazu gehören Sammelaufträge,
Wiederverwendung über mehrere Aufträge, wechselnde Interpreten auf demselben
Album, leere/Unicode-Identitäten, umgekehrte Eingabereihenfolge, Live-/Frozen-
Smart-Listen, drei Datenbankversionen und ein Auftrag mit 256 neuen Titeln.
Der native Test vergleicht außerdem 128 gemeinsam vorbereitete Titel mit
128 Einzelaufrufen bei derselben ID-Quelle: Die vollständigen Datenbanken sind
bytegleich. Die Zeitmessung ist diagnostisch und keine instabile CI-Grenze.
Ein lokaler Clang-Release-Lauf benötigte rund 8 ms gemeinsam gegenüber 257 ms
einzeln; dies misst nur die Datenbankvorbereitung im Speicher, keine Downloads,
Dateiübertragung oder Reaktionszeit der bestehenden Oberfläche.

18 Clang-Kernsuiten und 20 Qt-/MinGW-Suiten bestehen auf diesem Stand;
die 253 Referenzfälle laufen mit beiden Compilern erfolgreich. Der CI-Schritt
verwendet dieselbe erweiterte Prüfung. Es wurde kein neues Release gepackt und
kein physischer Geräte-Schreibtest ausgeführt.

## Lizenz

MIT, Michael Förtsch; siehe `../LICENSE`. Die Formatübernahme basiert auf dem
beibehaltenen MIT-lizenzierten iOpenPod-Quelltext. Dessen vollständige Hinweise
stehen in `../native/LICENSE-iOpenPod` und `../THIRD_PARTY.md` und bleiben erhalten.
Die mitgeführten Zeitzonendaten haben eigene Hinweise unter
`resources/licenses/tzdata.txt`; diese gehören ebenfalls zu einer Verteilung.
Für die abgeleiteten Unicode-Tabellen werden außerdem die Unicode- und Python-
Lizenzhinweise unter `resources/licenses` mitgeführt.

Toolchain-Dokumentation: [Zig-Python-Distribution](https://pypi.org/project/ziglang/0.15.2/)
und [CMake-Compilerauswahl](https://cmake.org/cmake/help/latest/variable/CMAKE_LANG_COMPILER.html).
