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
Kern**. Der Erzeuger deckt Musik, Podcasts und Hörbücher als MP3/M4A/M4B ein-
schließlich der Gerätekategorien ab; Medienprüfung, Dateistaging und der
geschützte Geräte-Schreibweg folgen. Weitere Medienprofile (Video, Fotos),
weitere Library-/Artwork-Abhängigkeiten, HASHAB, Bilddatei-Decoder/Skalierung/
JPEG, ITHMB-Dateiverwaltung und SQLite-Gerätedatenbanken sind noch zu übertragen.
Eine erfolgreich indexierte Datei ist daher kein Nachweis, dass ihr Inhalt oder
ihre Gerätesignatur vollständig gültig ist.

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

### Start der Qt-Anwendung

Nur der Deploy-Ordner ist startbar: `cpp/build-Qt-Release/app/DeinTunes.exe` mit
den kopierten Qt-Bibliotheken, `qt.conf`, `platforms/`, `sqldrivers/`, `tls/`,
`imageformats/` und `styles/`. Der Starter `Start-DeinTunes-CPP.vbs` zeigt genau
dorthin. Das Build-Verzeichnis `cpp/build-Qt-Release/` enthält dagegen nur die
MinGW-Laufzeit; `deintunes-desktop.exe` dort findet Qt nur, solange das SDK im
`PATH` liegt — für einen Doppelklick ist es nicht gedacht.

Startprüfung ohne SDK im `PATH` (setzt intern auf `%SystemRoot%\System32` und
prüft zusätzlich den gebündelten SQLite-Treiber, den Netzabruf und das
TLS-Backend):

```powershell
.venv\Scripts\python.exe scripts/check_cpp_desktop_runtime.py --build-dir cpp/build-Qt-Release
```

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
| Coverdatenbanken und Geräteformate | `artworkdb_*`, `device/artwork*` | ArtworkDB-Metadaten, acht ITHMB-Rastercodecs, Shard-Planung/-Schreiben, neuer Cover-Entwurf samt `artwork_id_ref` und das Schreiben von Shards plus ArtworkDB über `commit_transfer` implementiert; globale/Nano-7G-Formatdefinitionen generiert; Dekodieren und Skalieren übernimmt der Qt-Adapter. Automatische Geräteprofil-Auswahl und ein eigener Bilddatei-Decoder im Kern bleiben offen |
| HASH58, HASH72, HASHAB | `itunesdb_writer/hash*`, `device/checksum` | HASH58/HASH72 und HASHv0 im Speicher implementiert; HASHAB und Geräteintegration offen |
| Erkennung, Fähigkeiten, USB, Auswerfen | `device/*` | Modellnummer- und Cover-Format-Tabellen aus SysInfo erkannt (generiert, bytegleich geprüft); USB-/VPD-Erkennung und die übrigen Fähigkeitsfelder offen; sicheres Auswerfen ist in `eject_device` implementiert |
| Pfadgrenzen, Geräteidentität, Sperren, Dauerhaftigkeit | `path_safety`, `write_guard`, `durability`, `write_readiness` | Pfadprüfung, Geräteidentität, exklusive Sperre und atomarer Ersatz mit Sicherung/Rücksetzen sind in `device_write` implementiert; fsync/Dauerhaftigkeit und die vollständige Schreibbereitschaftsprüfung bleiben offen |
| Sync-Planung, Übertragung, Abbruch und Wiederherstellung | `sync/*`, Anwendungsdienste | Offen |
| Qt/C++-Oberfläche und Host-Mediathek | `gui`, Hostdienste | Lesende Qt-Widgets-Vorschau, vorhandener PC-Index, Cover-Vorschau und der manuelle Geräte-Schreibweg (Ziehen, Bestätigung, Fortschritt, Abbruch) sind angebunden; der PC-Index lässt sich jetzt auch **schreiben** (Ordnerimport, Python-kompatibel). Der Menüeinstieg dafür, Podcastdienste, Player und Playlisteditor bleiben offen |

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
RSS-Katalog mit Abos/Downloads und lokale Playlist-Dateien sind inzwischen
angebunden (siehe unten); ein Player im Fenster fehlt noch. Die
PC-Playlist-Kategorie zeigt deshalb keinen erfundenen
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

### Musik, Podcasts und Hörbücher: 4. November 2026

`prepare_media_batch_addition` aus `media_addition.hpp` erweitert den bisherigen
MP3-Autor um drei Medienarten. Ein `NewMediaTrack` trägt neben den gemeinsamen
Titeldaten die Art (Musik 0x01, Podcast 0x04, Hörbuch 0x08), das Dateiformat
(MP3/M4A/M4B), eine Lesezeichenposition und die Podcast-/Hörbuch-MHODs:

- MHIT-Felder: `media_type`, `skip_when_shuffling`, `remember_position`,
  `use_podcast_now_playing_flag`, `filetype`, `mp3_flag`, `audio_format_flag`
  (0xFFFF für MP3/M4A, 0x0001 für M4B), `bookmark_time` und die
  Sortierkennzeichen.
- MHODs in der Reihenfolge des bisherigen Schreibers: Dateityp (6), Kategorie (9),
  Beschreibung (14), Untertitel (18), Sendung (19), Episodennummer (20), Netzwerk
  (21), Schlüsselwörter (24), Sortiersendung (31), Sendungssprache (25),
  Gruppierung (13) sowie die Podcast-URLs (15/16) im UTF-8-Format ohne
  Unterkopf. Musik- und Hörbuchdatensätze dürfen keine Podcast-URLs tragen.
- Jede vorhandene Master-Playlist in Datensatz 2 und 3 wird wie bisher
  fortgeschrieben. Zusätzlich werden alle gewöhnlichen Podcast-Playlists
  (Kennzeichenbit 0, kein Master, keine Kategorie) mit ihrer vollständigen
  aktuellen Episodenauswahl neu gruppiert; Gruppenkopf und Kindepisoden erhalten
  kollisionsfreie IDs. Datensatz 2/5 bleiben flach.
- Die eingebauten Kategorien in Datensatz 5 (Musik 4, Hörbücher 5) erhalten die
  neuen Titel in Gerätereihenfolge. Podcasts gehören nicht in eine
  Datensatz-5-Kategorie; sie werden über Datensatz 3 geführt. Die Zuordnung ist
  über `MediaAdditionOptions` einstellbar.
- `prepare_music_batch_addition` bleibt als dünner Adapter erhalten und liefert
  weiterhin bytegleiche Ergebnisse: Es meldet die Kategorien nur als offen und
  gruppiert keine Podcast-Listen.

Abgesichert ist der Stand durch die neue CTest-Suite
`music-podcast-and-audiobook-authoring` (Arten, Flags, MHOD-Texte, Kategorien,
Gruppenaufbau, Formatfelder, Ablehnungen, Abbruch) und durch
`media_addition_parity.py`: Für die Datenbankversionen 0x19/0x2d/0x4f werden
Musik-, Podcast- und Hörbuchdatensätze vollständig bytegenau mit `write_mhit()`
verglichen; Kategorie- und Gruppenmitgliedschaften prüft zusätzlich der
unabhängige Python-Parser. 21 Fälle bestehen, darunter MP3, M4A und M4B sowie
sieben erwartete Ablehnungen. Es werden weiterhin keine Dateien gelesen, kopiert
oder auf ein Gerät geschrieben und nichts signiert.

### Medienprüfung, Platzbudget und Staging: 4. November 2026

`media_transfer.hpp` liest die tatsächlichen Mediendateien und bereitet die
Übertragung vor, ohne ein Gerät zu verändern:

- **MP3**: ID3v2-Kopf wird übersprungen, MPEG-1/2/2.5-Frames werden einzeln
  geprüft. Dauer, Abtastrate, mittlere Bitrate und VBR (abweichende Frame-
  Bitraten oder Xing/Info-Kopf) stammen aus den echten Rahmen. Abgeschnittene
  Dateien, Dateien ohne vollständigen Frame, unpassende Abtastraten und
  unplausible Bitraten werden zurückgewiesen.
- **M4A/M4B**: `ftyp`/`moov`/`mvhd`/`trak`/`mdia` (nur der `soun`-Tonspur) mit
  `mdhd`-Zeitskala, Dauer und `mp4a`/`alac`-Abtastrate. Die Dateiendung und die
  `M4B`-Marke entscheiden über das Format; ein fehlender Tonspur-Kopf ist ein
  Fehler, keine Vermutung.
- Kein externes Werkzeug, kein Netzwerk, keine Gerätezugriffe. Größenlimit
  2 GiB, zusätzlich begrenzt durch das 32-Bit-Größenfeld der iTunesDB.

`plan_transfer` prüft für jeden Eingang die reale Datei, vergibt einen
kollisionsfreien Gerätepfad (`:iPod_Control:Music:F00..F99:NAME.ext`,
Round-Robin wie im bisherigen Sync) und rechnet die Summe gegen den freien
Speicher des Zielvolumens abzüglich Reserve. Bereits in der Datenbank
referenzierte Pfade werden nicht wiederverwendet. Fehlender Gerätewurzelpfad,
fehlendes `iPod_Control`, zu viele Dateien, fehlender Titel, Überschreiten des
Byte-Budgets und zu wenig freier Speicher brechen ab, bevor irgendetwas kopiert
wird.

`stage_transfer` kopiert die geplanten Dateien in ein leeres Staging-Verzeichnis
und prüft jede Größe erneut. Ein Fehler oder kooperativer Abbruch entfernt alle
Teilkopien und das selbst angelegte Verzeichnis wieder; auf dem Gerät wird
nichts angelegt. Der Commit der Dateien und der Datenbank bleibt dem geschützten
Geräte-Schreibweg vorbehalten.

Abgesichert durch die CTest-Suite `media-probe-space-and-staging` mit echten,
erzeugten MP3-/MP4-Dateien: Frame- und Box-Parsing, ID3-Offset, Format- und
Dauerwerte, sieben Ablehnungsfälle, Kollisionsvermeidung, freier Speicher,
Staging-Größen und Aufräumen bei Abbruch.

### Geschützter Schreibvorgang: 4. November 2026

`device_write.hpp` schreibt erstmals auf ein Gerät — aber nur nach vollständiger
Prüfung:

- **Geräteprüfung** (`inspect_device`): `iPod_Control`, `SysInfo`
  (`FirewireGuid`, `pszSerialNumber`, `ModelNumStr`) und der Datenbankkopf
  (Version, Plattform, Kompressionskennzeichen, Signaturverfahren). Rein lesend.
- **Sperre** (`DeviceLock`): ein exklusiv angelegtes Verzeichnis
  `iPod_Control/.deintunes-writer-lock`. Ein zweiter Schreiber wird abgewiesen;
  eine nach einem Absturz zurückbleibende Sperre muss bewusst entfernt werden.
- **Reihenfolge**: Entwurf parsen → bei iTunesCDB komprimieren → signieren
  (HASH58) → Signatur prüfen → komprimierte Hülle erneut dekodieren und parsen →
  Nutzdateien schreiben → eine Sicherung der alten Datenbank behalten →
  temporäre Datei schreiben, zurücklesen und vergleichen → atomar ersetzen.
- **Rücksetzen**: Bei Fehler oder Abbruch werden neue Nutzdateien entfernt, die
  vorherige Datenbank aus der Sicherung wiederhergestellt und temporäre Dateien
  gelöscht. Vorhandene Gerätedateien werden nie überschrieben; Gerätepfade
  werden segmentweise geprüft (kein `..`, keine Trenner, nur
  `iPod_Control/Music/Fnn/NAME`).
- **Bewusste Grenze**: HASH72- und HASHAB-Geräte werden abgewiesen, weil ihre
  Signatur die USB-Geräte-UUID beziehungsweise den HASHAB-Schlüssel braucht.
  Der erste Schreibweg deckt iPod Classic, Video und Nano 3G/4G ab.

### Oberfläche: Ziehen, Fortschritt, Bestätigung — 4. November 2026

`TransferController` (`desktop/transfer.*`) führt einen vollständigen manuellen
Vorgang auf einem eigenen Thread aus: Gerät prüfen, echte Dateien prüfen,
Platzbudget und Gerätepfade planen, in ein temporäres Staging kopieren,
Datenbank erzeugen, signiert schreiben. Die Oberfläche pollt nur den Fortschritt
und blockiert nie; `Esc` bricht ab.

Im C++-Fenster lassen sich MP3-/M4A-/M4B-Dateien auf **Musik**, **Podcasts** oder
**Hörbücher** der geöffneten Gerätedatenbank ziehen. Vor dem Schreiben erscheint
eine Bestätigung mit Dateizahl, Größe, Ziel und dem Hinweis auf die
Datenbanksicherung (Standard: Abbrechen). Danach zeigt die Statusleiste den
Fortschritt; nach Erfolg wird die Gerätedatenbank neu eingelesen, bei einem
Fehler erscheint die konkrete Meldung.

Abgesichert durch `device-lock-commit-and-rollback` (Sperre, HASH58-Signatur,
Sicherung, atomarer Ersatz, Abbruch, Überschreibschutz, HASH72-Ablehnung,
komprimierte Hülle) und `transfer-controller-end-to-end` (echte MP3-Datei,
simuliertes Gerät, vollständiger Lauf bis zur signierten Datenbank).

### Metadaten aus Dateien: 4. November 2026

`read_media_tags` liest die tatsächlichen Tags und ersetzt den bisherigen
Dateinamen-Titel:

- **MP3**: ID3v2.2/2.3/2.4 einschließlich Unsynchronisation, erweitertem Kopf und
  den vier Textkodierungen (Latin-1, UTF-16 mit BOM, UTF-16BE, UTF-8). Gelesen
  werden Titel, Künstler, Album, Album-Künstler, Genre, Komponist, Kommentar,
  Gruppierung, Track-/Disc-Paar, Jahr sowie die Podcast-Felder Kategorie (TCAT),
  Feed-URL (WFED), Podcast-Kennzeichen (PCST) und die TXXX-Beschreibungen
  `SHOW`/`TVSHOW`, `DESCRIPTION`, `EPISODE_ID`, `NETWORK`, `SORT_SHOW`.
- **M4A/M4B**: `moov/udta/meta/ilst` mit `©nam`, `©ART`, `aART`, `©alb`, `©gen`,
  `©wrt`, `©cmt`, `©grp`, `©day`, `trkn`, `disk`, `desc`, `catg`, `purl`,
  `tvsh`, `tven`, `tvnn`, `keyw`, `pcst` und `stik` (2 = Hörbuch, 21 = Podcast).
- Unbekannte Frames/Atome werden ignoriert, beschädigte Strukturen abgewiesen.
  Eine Datei ohne Tag ist kein Fehler: der Aufrufer entscheidet über Ersatz.

`plan_transfer` übernimmt die Tag-Werte nur in Felder, die der Aufrufer leer
gelassen hat; explizite Angaben bleiben maßgeblich. Bleibt der Titel leer, wird
zuletzt der Dateiname ohne Endung verwendet. Ohne eigenen Wert entsteht die
Gerätebeschreibung aus dem Format (`MPEG audio file` beziehungsweise
`AAC audio file`).

Abgesichert durch die CTest-Suite `media-tag-extraction` (ID3v2.4 mit
Nicht-ASCII, Track-/Disc-Paare, Podcast-Felder, MP4 `ilst`, Hörbuch-/Podcast-
Kennung, fehlende und beschädigte Tags) und durch `media_tags_parity.py`: zwei
von **mutagen** geschriebene Dateien (ID3v2.4 UTF-8 und ID3v2.3 UTF-16) werden
Feld für Feld mit dem nativen Leser verglichen. Die MP4-Seite wird durch den
nativen Atom-Test abgedeckt, weil ohne echtes M4A keine unabhängige
Referenzdatei erzeugt werden kann.

### Kapitel aus Mediendateien: 4. November 2026

`read_media_tags` liest jetzt auch die eingebettete Kapitelzeitleiste:

- **MP4/M4B**: Nero-Kapitel in `moov/udta/chpl`, Version 0 (8-Bit-Zähler) und
  Version 1 (32-Bit-Zähler). Startpositionen sind 100-ns-Einheiten, Titel sind
  UTF-8 mit Längenbyte.
- **MP3**: ID3v2-`CHAP`-Rahmen. Die Element-ID steht NUL-terminiert am Anfang,
  danach Start, Ende und die beiden Byte-Offsets; der Titel kommt aus dem ersten
  Text-Unterrahmens.
- Normalisierung wie in der bisherigen Python-Referenz: aufsteigend sortiert,
  höchstens 500 Einträge, Start ≤ 0xFFFFFFFE, Titel getrimmt, NUL-frei und ohne
  Steuerzeichen. Eine einzige unplausible Marke verwirft die ganze Zeitleiste,
  statt eine geratene Liste auf das Gerät zu schreiben. Dateien ohne Kapitel
  bleiben gültig.

`plan_transfer` übernimmt die Kapitel nur, wenn der Aufrufer keine eigenen
angibt. `prepare_media_batch_addition` validiert sie erneut (Anzahl,
Reihenfolge, Textbudget) und schreibt sie als MHOD 17 an das Ende der
Metadatenliste, bytegleich zum bisherigen Kapitel-Schreiber. Leere Kapitel
erzeugen kein MHOD.

Abgesichert durch `media-tag-extraction` (MP3-CHAP, MP4-`chpl`, absteigende
Reihenfolge wird verworfen), `music-podcast-and-audiobook-authoring`
(MHOD-17-Rundlauf über `read_chapter_data`, Ablehnung von absteigenden und von
mehr als 500 Kapiteln) und `media_tags_parity.py` mit drei mutagen-Dateien,
darunter zwei Kapitel an derselben Startposition.

### Cover-Art-Shards planen und schreiben: 4. November 2026

`artwork_addition` schließt die Lücke zwischen den vorhandenen ITHMB-Rastercodecs
und der ArtworkDB-Metadatenebene. Beide Funktionen liefern ausschließlich einen
Entwurf im Speicher; keine Datei wird geöffnet, ersetzt oder gelöscht.

- `plan_artwork_shards` wählt je Format die niedrigste `.ithmb`-Datei, die die
  erhaltenen Bytes plus alle neuen Nutzdaten fasst (Budget 32.000.000 Byte).
  Reichen die Additionen für eine Datei nicht, greift der Rückfall „ein Bild
  passt" und der Schreiber rotiert später. Ein einzelnes Bild über dem Budget
  wird abgelehnt statt abgeschnitten.
- `existing` (alle vorhandenen Thumbnails) erweitert nur die bekannten
  Shard-Indizes; `preserved` (gruppiert nach Asset, doppelte Schlüssel zählen
  einmal) entscheidet, welche Bytes noch gegen eine Datei zählen — dieselbe
  Trennung wie in der Referenz.
- `write_artwork_shards` schreibt die Nutzdaten in der Aufruferreihenfolge in
  **neue** Dateien `F{format}.ithmb` ab Index `writable_start_index + 1`,
  rotiert beim Überschreiten des Budgets, überspringt geschützte Dateinamen und
  liefert Dateiname plus Offset je Bild. Vorhandene Shards bleiben unverändert,
  damit erhaltene Verweise ihre Offsets behalten. Abbruch erzeugt keinen
  Teilentwurf.

Abgesichert durch `artwork-shard-planning-and-writing` (Dateinamen,
Budgetgrenzen, Deduplizierung, Rotation, geschützte Namen, Abbruch) und
`artwork_shard_parity.py` mit 60 Zufallsfällen gegen
`_select_ithmb_rewrite_plan`. Bilddateien laden, skalieren und JPEG kodieren
sowie das Schreiben auf das Gerät bleiben eigene Aufgaben.

### Cover Art und Bewertung aus Dateien: 4. November 2026

`read_media_tags` liefert jetzt zusätzlich das eingebettete Bild und die
Bewertung, ohne die Datei zu verändern oder zu konvertieren:

- **ID3v2**: `APIC` (v2.3/2.4) und `PIC` (v2.2) — MIME-Typ, Bildtyp, Beschreibung
  (ein oder zwei NUL-Bytes je Kodierung) und die rohen Bildbytes. Das erste Bild
  gewinnt, spätere Rahmen ersetzen es nicht. `POPM`/`POP` liefern den rohen
  Bewertungsbyte samt 32-Bit-Zähler.
- **MP4**: `covr` mit Datentyp 14 (PNG) oder 13 (JPEG) und `tvsn` als
  ganzzahlige Staffelnummer.

Bildbytes werden weder skaliert noch neu kodiert; die Ableitung der
Geräteformate bleibt dem Aufrufer überlassen. Dateien ohne Bild liefern einen
leeren Bereich, keine geratenen Platzhalter.

Abgesichert durch `media-tag-extraction` (APIC, zweites Bild wird ignoriert,
POPM, `covr`, `tvsn`, leere Datei) und `media_tags_parity.py`, das APIC-Bytes und
POPM-Werte gegen mutagen vergleicht.

### Cover-Vorschau in der Oberfläche: 4. November 2026

Die Desktop-Anwendung zeigt jetzt das Cover des ausgewählten Titels an:

- `read_artwork_preview` liest `iPod_Control/Artwork/ArtworkDB`, löst die
  `artwork_id_ref` des Titels auf eine MHII auf, nimmt das erste Thumbnail mit
  nativem Codec, liest den Rahmen aus der `.ithmb`-Datei und dekodiert ihn zu
  RGB888. Nichts wird geschrieben, skaliert oder neu kodiert.
- Unbekannte Formate, fehlende Shards und defekte ArtworkDB führen zu einer
  leeren Vorschau statt zu einer geratenen Ersatzgrafik. Abbruch schlägt
  weiterhin durch.
- `LibraryTrack` führt dafür die optionale `artwork_id`; das Fenster lädt das
  Bild erst bei der Auswahl und merkt sich das letzte Paar aus Gerät und
  Bild-ID, damit Blättern in der Liste nicht erneut die Datenbank liest.

Abgesichert durch `artwork-preview-decoding` (Rundlauf über
`encode_ithmb_pixels`, RGB565-Toleranz, unbekannte ID, fehlende und defekte
ArtworkDB) und `qt-viewer-state-and-models`.

### Gerätemodelle und Cover-Formate: 4. November 2026

`inspect_device` bestimmt jetzt auch das Gerätemodell:

- `canonical_model_number` normalisiert die SysInfo-`ModelNumStr` wie die
  Referenz: `xA623` → `MA623`, `P9804` → `M9804`, sonst Großbuchstaben und
  höchstens fünf Zeichen. Unbekannte Formen werden nicht geraten.
- `device_model` sucht exakt, dann mit ersetztem `M`, dann über die ersten vier
  Zeichen in Tabellenreihenfolge. `DeviceInfo::model` bleibt leer, wenn nichts
  passt.
- `device_cover_art_formats(family, generation)` liefert die
  Cover-Format-IDs einer Generation; eine Family-Abfrage ohne Generation
  antwortet nur, wenn alle Generationen dieselben Formate haben.

Die Tabellen (210 Modellzeilen, 24 Fähigkeitseinträge, 46 Format-IDs) sind aus
den beibehaltenen Python-Modulen **generiert**:
`scripts/generate_cpp_device_table.py` schreibt
`cpp/src/generated_device_models.hpp`. Die Reihenfolge der Modelltabelle bleibt
bewusst erhalten, weil der Präfix-Rückfall den ersten Treffer nimmt.

`read_device_model` liest ausschließlich `iPod_Control/Device/SysInfo` und
liefert die Modellzeile; die Desktop-Oberfläche nutzt das für den Fenstertitel
und cached das Ergebnis je Geräteordner, ohne die Datenbank erneut zu öffnen.

Abgesichert durch `device-model-and-artwork-formats`, `device_models_parity.py`
(alle 210 Modelle, sechs Sonderformen, alle 24 Generationen, Family-Abfragen
gegen `capabilities`) und `device-lock-commit-and-rollback` (SysInfo-Modell,
fehlende Datei). USB-/VPD-Erkennung und die übrigen Fähigkeitsfelder bleiben
offen; sicheres Auswerfen ist inzwischen implementiert (siehe unten).

### Cover Art schreiben (Entwurf): 4. November 2026

`prepare_cover_art` erzeugt aus fertig dekodierten RGB-Frames einen
Schreibentwurf, den `commit_transfer` anschließend sicher auf das Gerät bringt:

- Jeder Zielrahmen muss exakt die sichtbare Größe seines ithmb-Formats haben.
  Skalieren und JPEG/PNG-Dekodieren bleiben Aufgabe des Bildladers (Qt), damit
  der Kern keine geratene Resampling-Qualität erfindet.
- Unbekannte Formate, Formate ohne nativen Codec, doppelte Ziele und falsche
  Rahmengrößen werden abgelehnt.
- Neue Cover landen in **neuen** Shard-Dateien; vorhandene Shards sind geschützt
  und behalten Dateiname und Offset, damit bestehende Verweise gültig bleiben.
- Die ArtworkDB wird aus dem vorhandenen Katalog neu gebaut: bestehende Bilder,
  Dateiformate und unbekannte Kopfbytes bleiben erhalten, die neue MHII bekommt
  die nächste freie Bild-ID und die persistente Track-ID.

Der Verweis vom Titel auf sein Cover steht ebenfalls: `NewMediaTrack` führt
`artwork_id`/`artwork_size`, und der Author schreibt `artwork_count`,
`artwork_size`, `has_artwork` und `artwork_id_ref` — nur wenn eine Bild-ID
gesetzt ist und der MHIT-Kopf lang genug ist (0x2d/0x4f). Ein 0x19-Kopf wird
abgelehnt, statt den Verweis stillschweigend zu verlieren.

Damit ist die Runde geschlossen: `TransferEntry` trägt das eingebettete Bild
(beim Planen aus den Tags gelesen), der Desktop-Adapter `make_cover_targets`
dekodiert es einmal und skaliert es auf die exakten Maße der Geräteformate,
`next_artwork_image_id` vergibt die Bild-ID vor dem Authoring, und
`commit_transfer` schreibt Medien → Shards → ArtworkDB → iTunesDB in einem
atomaren Lauf. Ist das Gerätemodell unbekannt oder das Bild unlesbar, wird ohne
Cover übertragen und der Status nennt den Grund.

Abgesichert durch `cover-art-authoring-draft` (Kodierung, Shard-Schutz,
ID-Vergabe, Katalog-Zusammenführung, Ablehnungen),
`music-podcast-and-audiobook-authoring` (Artwork-Felder, Ablehnung bei kurzem
Kopf) und `transfer-controller-end-to-end` (BMP-Cover über den ganzen Weg bis
zum `artwork_id_ref` in der signierten Datenbank).

### PC-Index schreiben und Ordner importieren: 4. November 2026

Bisher konnte die Anwendung den PC-Mediathekindex nur **lesen**. Jetzt gibt es
den ersten Schreiber:

- `import_media_folder` scannt einen Ordner (optional rekursiv), prüft jede
  MP3/M4A/M4B/MP4/M4V über `probe_media_file`, liest die Tags und schreibt je
  Titel eine Zeile plus **eine** Snapshot-Zeile — alles in einer Transaktion.
  Abbruch oder ein Fehler rollt den gesamten Import zurück. Die angefragten
  `media_types` (`{"music"}` oder `{"music", "video"}`) steuern sowohl den Scan
  als auch den Sammlungsschlüssel.
- Schema und Schlüssel sind **kompatibel** zum beibehaltenen Python-`MediaIndex`:
  gleiche Tabellen (`tracks`, `snapshots`, inklusive `last_played`/`unchecked`),
  gleicher Zeilen-Schlüssel (`normcase(absolute)`), gleicher Cache-Stempel
  (`v1:<mtime>:<size>`) und derselbe Sammlungsschlüssel
  (SHA-256 über `json.dumps(settings, sort_keys=True)`). Der Schlüssel nutzt
  bewusst den **rohen** Ordnerstring; nur der Dedupe-Schlüssel wird normcast.
- Die Metadaten-Zeile entspricht `PCTrack.asdict()`: Titel/Künstler/Album,
  Track-/Disc-Paare, Dauer, Bitrate, Abtastrate, VBR, Bewertung (POPM 0–255 →
  0–100), `art_hash` (MD5 der Cover-Bytes), Podcast-/Hörbuch-Kennung, Kapitel
  (`{"startpos", "title"}`) und Untertitel. Unbekanntes bleibt `null`, nichts
  wird geraten.
- Video: MP4/M4V werden über den Movie-Header (`mvhd`) auf ihre Dauer geprüft;
  das MP4-`stik`-Tag liefert die Art (`movie`, `tv_show`, `music_video`) und
  damit die Kategorie (`movies`, `tv_shows`, `videos`). Für diese nativen
  Container ist weder Codec-Dekodierung noch `ffprobe` nötig. `art_hash` bleibt
  bei Videos bewusst `null`, weil die Referenz dort kein Cover hasht.
- Grenzen: nur Audio und MP4/M4V (andere Video-Container und Fotos bleiben dem
  separaten Foto-Datenbankpfad `photos.py` vorbehalten), und bereits vorhandene
  Zeilen werden aktualisiert, nie gelöscht.
- **Datei → Ordner importieren…** startet denselben Dienst im Hintergrund
  (der Worker fasst keine Widgets an), zeigt den Fortschritt in der
  Statusleiste, bricht mit `Esc` ab und öffnet danach die neue Sammlung. Der
  Zielordner folgt derselben Regel wie beim Öffnen: `PODSYNC_NATIVE_DATA_DIR`
  oder `~/iOpenPod/library`.

Abgesichert durch `host-folder-import` (Scan, Kategorien, Upsert,
Abbruch ohne Seiteneffekt) und `host_import_parity.py`: Der C++-Import schreibt
einen Index, den Python mit `MediaIndex.restore()` findet, dessen Sammlungs-
schlüssel dem von `configuration_key()` entspricht und dessen Zeilen sich
verlustfrei als `PCTrack` laden lassen.

Dazu kommt die Wartung des Index, die dem Referenz-`MediaIndex` entspricht:
`set_index_checked` (Spalte `unchecked`), `invalidate_index_entries` (Stempel
leeren, damit der nächste Scan neu liest) und `record_index_play` (`plays+1`
und Zeitstempel). `remove_index_entries` entfernt Zeilen ausdrücklich — die
Referenz scannt stattdessen neu — und räumt dabei die Pfadlisten der Snapshots
auf, damit die Ansicht keine fehlenden Zeilen mehr referenziert. Im Fenster
steht das als **Bearbeiten → Aus dem PC-Index entfernen…** (nur PC-Titel; die
Dateien bleiben unverändert, die Ansicht wird neu geladen).
`host_import_parity.py` prüft die Wartung gegen `MediaIndex`: Play-Zähler,
`unchecked`, gelöschter Stempel (`get()` findet nichts mehr) und die entfernte
Zeile.

### Lokale Playlist-Dateien bearbeiten: 5. November 2026

`edit_m3u` ändert die Mitgliedschaft einer M3U/M3U8-Datei, ohne das anzutasten,
was ein anderer Player geschrieben hat:

- Kommentare, `#EXTINF:`-/`#EXTGRP:`-/`#EXTVLCOPT:`-Gruppen, Stream-Einträge
  und Einträge, deren Dateien nicht mehr existieren, bleiben erhalten; nur die
  ausdrücklich entfernten Zeilen (samt ihrer Gruppen-Tags) fallen weg.
- Kodierung (UTF-8, UTF-8 mit BOM, latin-1 als Rückfall) und Zeilenende-Stil
  (`\r\n` oder `\n`) bleiben unverändert. Neue Einträge werden in der
  Kodierung der Zieldatei geschrieben; passt ein Name nicht in latin-1, wird
  abgelehnt statt Mojibake zu schreiben.
- Pfadauflösung wie in der Referenz: Anführungszeichen, `file://`-URIs,
  Prozent-Escapes, relative Einträge gegen den Playlist-Ordner und
  HTTP(S)-Einträge, die keine lokalen Dateien sind.
- `parse_playlist` liest zusätzlich PLS (`FileN=`, aufsteigend) und XSPF
  (`<trackList><track><location>`, Namensräume, CDATA, Entities) in der
  Reihenfolge der Referenz; `resolve_existing_playlist_path` liefert den ersten
  existierenden Kandidaten (Quote, Escapes, `file://`, UNC).
- Geschrieben wird nur, wenn sich der Text wirklich ändert — und dann über eine
  temporäre Datei in derselben Ordnerebene, mit erneuter Prüfung der
  Originalbytes und atomarem Ersetzen. Eine zwischenzeitlich geänderte Datei
  wird gemeldet statt überschrieben.

Abgesichert durch `local-playlist-files` (Tags, Kommentare, Streams, fehlende
Einträge, BOM, Zeilenenden, Ablehnungen; PLS/XSPF und Existenz-Auflösung) und
`playlist_file_parity.py`: fünf M3U-Vorlagen (CRLF, relativ, BOM,
`file://`-URI mit Anführungszeichen, latin-1) ergeben bytegleiche Dateien und
dieselbe Eintragsliste, eine PLS- und eine XSPF-Vorlage dieselbe Reihenfolge wie
`parse_playlist`, und fünf Einträge (einfach, gequotet, `file://`-URI, Stream,
fehlend) dieselbe Auflösung wie `resolve_existing_playlist_path`.

Im Fenster steht das als **Bearbeiten → Zu Playlist hinzufügen…** (Auswahl aus
dem PC-Index; eine neue Datei beginnt mit `#EXTM3U`) und **Aus Playlist
entfernen…**. Beide Aktionen sind nur bei PC-Titeln mit lokalem Pfad aktiv; die
Geräteansicht bietet sie nicht an, weil ihre Titel keinen lokalen Pfad haben.

### Wiedergabe-Journal: 5. November 2026

`PlaybackStore` und `PlaybackJournal` halten den Hörfortschritt lokal fest,
getrennt vom PC-Index (`<Bibliothek>/playback.sqlite3`, WAL):

- Schema, Zeilenschlüssel (`normcase(absolute)`), Upsert und Zähler entsprechen
  `playback_store.py`: `position`, `duration`, `listened`, `plays` und
  `last_played`; abgeschlossene Wiedergaben zählen `plays+1` und setzen den
  Zeitstempel, spätere Zeitstempel gewinnen.
- Das Journal übernimmt die Heuristik aus `local_playback.py`: nur
  Vorwärtsfortschritt, den die Uhr erklärt, zählt als Hörzeit (Seek und
  Stillstand nicht), gespeichert wird höchstens alle 10 Sekunden, `finish()`
  räumt den Checkpoint auf und wertet ab der halben Dauer (höchstens 30 s) als
  vollständig gehört.
- Die Uhr ist injizierbar, damit die Tests ohne echte Zeit laufen.

Abgesichert durch `local-playback-journal` (Checkpoint, Schlüssel, Resume,
Hörzeit, Abschlusszähler, Wiedereröffnen) und `playback_store_parity.py`:
Python- und C++-Store erhalten dieselbe Folge und liefern identische Zeilen,
identisches Schema, WAL und dieselben Zähler.

Im Fenster steht das als Menü **Wiedergabe** (Abspielen, Pause/Fortsetzen,
Stoppen; Doppelklick auf einen PC-Titel spielt ihn ab). Gespielt wird über das
Windows-MCI-Gerät (`LocalPlayer`, winmm), weil das gepinnte Qt-SDK kein
Multimedia-Modul enthält: fehlende Dateien und fremde Formate werden abgelehnt,
ohne ein Gerät offen zu lassen, der Fortschritt geht alle 500 ms ins Journal,
das Dateiende zählt als vollständig gehört und ein Stop merkt sich die Position.

### Podcast-Feeds lesen: 4. November 2026

`parse_podcast_feed` liest RSS 2.0 und Atom direkt, ohne Netzwerk und ohne
externe Bibliothek:

- **Feed**: Titel (Standard „Unknown Podcast"), Autor (`author`, sonst
  `itunes:author`), Beschreibung (`content:encoded` → `summary` →
  `description` → `subtitle`), Sprache, erste `itunes:category` und das
  Cover (`image`/`url`, sonst `itunes:image`). Cover-URLs werden wie in der
  Referenz normalisiert: eine reine Endungs-Query (`.jpg`, `.png`, …) wandert in
  den Pfad, sofern er die Endung nicht schon trägt.
- **Episoden**: nur Einträge mit Audio-Enclosure (`enclosure` oder
  Atom-`link rel="enclosure"` mit `audio`-Typ oder Audio-Endung) werden
  übernommen; andere Einträge (reine Shownotes) fallen weg. Übernommen werden
  GUID (sonst die Audio-URL), Titel (Standard „Untitled Episode"), Beschreibung,
  Enclosure-URL und -Größe, `itunes:duration` (Sekunden, `MM:SS`, `H:MM:SS`),
  `itunes:episode`/`itunes:season` sowie das Datum aus `pubDate`/`published`/
  `updated` als Unix-Sekunden (RFC 2822 mit `GMT`/`UTC` und ISO 8601).
- **Bewusste Grenze**: Beschreibungen werden zu Text reduziert; HTML-Markup aus
  Feeds wird nicht durchgereicht, weil der Geräteschreiber Text erwartet.

Abgesichert durch `podcast-feed-parsing` (Durations-, Cover- und
Enclosure-Regeln, RSS und Atom, Nicht-Audio wird verworfen) und
`podcast_feed_parity.py`: derselbe XML-Text wird von **feedparser** samt den
beibehaltenen Helfern (`_parse_episode`, `_rss_description`, `_get_artwork_url`,
`_get_itunes_category`, `normalize_artwork_url`) gelesen; Titel, Autor,
Beschreibung, Cover, Kategorie, Sprache und jede Episode müssen übereinstimmen.

### Podcast-Abos auf dem Gerät: 4. November 2026

Abos liegen wie in der Referenz **auf dem iPod**, nicht auf dem PC:
`iPod_Control/iOpenPodPodcasts/subscriptions.json` mit
`{"version": 1, "feeds": [...]}`.

- `load_subscriptions` liefert bei fehlender Datei eine leere Liste und
  **verweigert** eine beschädigte Datei, statt sie zu überschreiben.
- `save_subscriptions` schreibt über eine temporäre Datei und benennt sie um
  (mit Rückfall, weil manche Dateisysteme ein vorhandenes Ziel nicht ersetzen).
- Gespeichert wird nur der Zustand, den der Feed nicht wiederherstellen kann:
  Episoden mit Status `downloaded`/`downloading`/`on_ipod`, bekannter
  Abspielhistorie oder manueller Gehört-Markierung. Alle anderen kommen beim
  nächsten Aktualisieren aus dem Feed. Beschreibung, Dateigröße und
  Episode-/Staffelnummern werden bewusst nicht dupliziert.
- `upsert_feed`/`remove_feed` arbeiten über die Feed-URL;
  `merge_fetched_feed` erhält den lokalen Zustand je GUID, behält aus dem Feed
  verschwundene Episoden, solange sie lokalen Zustand tragen, und übernimmt nur
  **nicht-leere** Metadaten des frisch geladenen Feeds.

Abgesichert durch `podcast-subscriptions` (Rundlauf, gespeicherte Teilmenge,
Upsert/Entfernen, Merge-Regeln, kaputte Datei bleibt unverändert) und
`podcast_store_parity.py` in **beide Richtungen**: Python schreibt das Dokument,
der native Leser liefert dieselben Felder; das native Dokument lädt über
`PodcastFeed.from_dict` und `to_dict()` erzeugt exakt dasselbe Dokument zurück.

### Podcast-Aktualisierung über das Netz: 4. November 2026

`fetch_feed` holt den Feed und aktualisiert das Abo; Vorbild ist
`feed_parser._fetch_feed_bytes`/`fetch_feed`.

- Der Abruf schickt `User-Agent: iOpenPod (Podcast Manager)`, einen
  RSS/Atom-`Accept` und **`Accept-Encoding: identity`**, folgt sicheren
  Weiterleitungen (maximal 10) und bricht nach 20 s ab.
- Gelesen werden die **Rohbytes**, nicht die von der Bibliothek bereits
  entpackten: viele Podcast-CDNs behaupten `gzip` und liefern klares XML.
  `decode_feed_bytes` entpackt daher selbst — gzip (auch mehrere
  aneinandergehängte Member) und deflate (zlib-Header) — und gibt bei
  ungültigen oder irreführenden Headern die Rohbytes zurück.
- Abgelehnt wird nur, was gar nicht parst **und** keine Episode liefert
  (die Referenzregel `bozo and not entries`). Ein leerer Body ist kein Fehler,
  ein Feed ohne Einträge ebenfalls nicht; beim Erstabruf ohne Titel steht der
  Platzhalter `Unknown Podcast`.
- `podcast-feed-retrieval` prüft Decoder, Ablehnungsregeln und den Merge beim
  Aktualisieren (Status, Downloadpfad, Track-ID und Abspielhistorie bleiben,
  aus dem Feed verschwundene Episoden mit lokalem Zustand ebenfalls,
  Slot-/Füll-/Lösch-Einstellungen überleben den Refresh).
  `podcast_fetch_parity.py` vergleicht zusätzlich gegen die Referenz: 12
  Decoder-Fälle, 5 Ablehnungsfälle und 10 HTTP-Fälle gegen einen lokalen
  Server, der genau die Fehlvarianten ausliefert (gzip angekündigt, Klartext
  gesendet; leere Antwort; 404; Weiterleitung; abgeschnittenes XML).

Zwei bewusste Abweichungen, beide nur Sicherheitsnetze: Antworten über 64 MiB
werden abgebrochen (upstream unbegrenzt), und der Zeitablauf gilt als
Transfer-Timeout statt als Verbindungs-/Lese-Timeout.

Damit der Abruf auch im ausgelieferten Programm geprüft werden kann, kennt
`DeinTunes.exe` die Diagnose `--fetch-feed <url>`: sie holt den Feed und gibt
eine JSON-Zusammenfassung aus, ohne ein Fenster zu öffnen. Die
Deployment-Prüfung (`check_cpp_desktop_runtime.py`) startet dafür einen lokalen
Server, ruft den Feed aus dem installierten `app`-Ordner mit einem auf
`System32` reduzierten `PATH` ab und prüft zusätzlich, dass ein TLS-Backend
(`qschannelbackend.dll`) mitgeliefert wird — Podcast-Feeds sind im Regelfall
HTTPS, deshalb wird `Qt6Network` samt TLS-Plugins jetzt mit deployt.

### Podcast-Folgen herunterladen: 4. November 2026

`download_local_episode` lädt eine Folge auf den PC und setzt abgebrochene
Übertragungen fort; Vorbild ist `resumable_download.py` samt `_safe_filename`
und `_ext_from_content_type` aus `downloader.py`.

- Zwischendateien liegen neben dem Ziel:
  `.podsync-<id>.part` und `.podsync-<id>.json` mit dem Prüfwert der
  Repräsentation. Die ID ist `sha256(guid + "\n" + audio_url)` auf 32 Zeichen,
  damit zwei Folgen sich nie dieselbe Zwischendatei teilen. Verknüpfungen an
  diesen Pfaden werden abgelehnt.
- Fortgesetzt wird **nur** bei derselben Repräsentation: `Range` zusammen mit
  `If-Range`, und ein `206` muss exakt den angeforderten Bereich und
  `Content-Range` passend zur Gesamtgröße liefern. Ändert sich ETag bzw.
  Last-Modified oder antwortet der Server mit `416`, wird genau einmal ohne
  Bereich neu geladen — zwei Versionen einer Folge werden nie aneinandergehängt.
- Der Prüfwert wird **vor** dem Schreiben der Nutzdaten veröffentlicht und die
  Datei dabei zuerst gekürzt, damit niemals alte Bytes mit einem neuen ETag
  zusammenstehen. Nach dem Flush wird die Datei synchronisiert und umbenannt,
  die Zwischendatei verschwindet zuletzt mit dem Manifest.
- Abgelehnt werden komprimierte Antworten (`Content-Encoding` ≠ `identity`,
  sonst wären Bereiche nicht sicher), Serverfehler und unvollständige
  Übertragungen; ein Abbruch lässt `.part` und Manifest stehen, damit der
  nächste Lauf fortsetzen kann.
- Ist die Zieldatei schon vorhanden und nicht leer, wird sie ohne erneute
  Übertragung übernommen; eine leere Datei wird neu gefüllt.
- Dateiname: GUID auf Wortzeichen reduziert (Unicode wie in Python), Endung aus
  der URL, sonst aus dem `Content-Type`; sehr lange GUIDs werden gehasht.
  Abweichend von der Referenz nur in den Meldungen für Serverfehler (dort
  `Unerwartete Downloadantwort: 404` statt des `requests`-Textes) und bei
  Zeitüberschreitungen.

`podcast-episode-downloads` prüft Namen, Fortsetzen (exakter `Range`-Kopf),
geänderte Repräsentation, `416`, alle Ablehnungen und den Abbruch gegen einen
lokalen Server, der diese Fälle gezielt auslöst. `podcast_download_parity.py`
vergleicht 24 Namensfälle mit `_safe_filename`/`_ext_from_content_type` und 9
Übertragungsfälle mit der Referenz — inklusive **verschränktem** Ablauf: eine
vom C++-Client abgebrochene Übertragung wird von Python aus dessen `.part` und
Manifest fertiggestellt, es gibt also keine privaten Zwischenformate.

### Podcast-Katalog im Fenster: 4. November 2026

Das Fenster hat ein Podcast-Bereich (`Podcast-Abos`) als andockbares Fenster
plus ein Menü `Podcasts`. Beides erscheint, sobald eine **Gerätedatenbank**
geöffnet ist; bei einem PC-Index bleibt es aus, weil Abos auf dem iPod liegen.

- Die Liste zeigt Sendung, Autor, Folgenzahl und die gespeicherten
  Ablage-Einstellungen; darunter die Folgen mit Datum, Dauer und Status
  (`nicht geladen`, `wird geladen`, `geladen`, `auf dem iPod`).
- `Abo hinzufügen…` fragt die Feed-Adresse ab, lädt den Feed, verschmilzt ihn
  mit einem schon gespeicherten Abo gleicher Adresse und schreibt die Datei auf
  das Gerät. `Aktualisieren` macht dasselbe für das gewählte Abo,
  `Folge herunterladen…` lädt in den Podcast-Ordner (`PODSYNC_NATIVE_DATA_DIR/data/podcasts`
  bzw. `~/iOpenPod/podcasts`) und speichert Pfad, Größe und Status,
  `Abo entfernen` löscht den Eintrag auf dem Gerät und lässt geladene Folgen
  liegen.
- Netz- und Dateiarbeit laufen in einem Worker-Thread
  (`PodcastCatalog`), das Fenster pollt nur Fortschritt und Ergebnis —
  inklusive Prozentanzeige beim Download, Abbruch über `Esc` und einer
  Fehlermeldung statt einer stillen Ausnahme. Eine beschädigte
  `subscriptions.json` wird gemeldet und **nicht** überschrieben.
- `podcast-catalog-end-to-end` prüft gegen einen lokalen Server und einen echten
  Geräteordner: Abonnieren, Aktualisieren, Herunterladen (Bytes verglichen),
  Entfernen, gespeicherte Teilmenge und die Ablehnung einer kaputten Datei.
  `qt-viewer-state-and-models` prüft zusätzlich, dass der Bereich ohne Gerät
  leer und untätig bleibt und sich bei einem Gerät mit gespeicherten Abos
  füllt (Sendungen, Folgen, Status, Datei unverändert).

Geladene Folgen reiht „Folge auf das Gerät übertragen…" (`sendPodcastToDevice`)
in den normalen Schreibpfad ein: der Dialog nennt Folge und Sendung, danach
laufen Staging, Signatur, Sicherung und atomarer Ersatz über denselben
`TransferController` wie ein Datei-Import.

Die Ablage-Regeln lassen sich inzwischen auch im Fenster bearbeiten und
anwenden. „Ablage-Einstellungen…" ändert je Sendung Folgenzahl, Füllmodus
(neueste/nächste ungehörte), „nach dem Hören entfernen", die Altersgrenze
(sofort bis nie) und die Entfernungs-Methode (löschen/ersetzen); gespeichert
wird über `PodcastCatalog::update_settings` in `subscriptions.json`, unbekannte
Werte werden ignoriert statt übernommen. „Ablage anwenden…" plant mit
`plan_podcast_slots` (17 Fälle gegen `build_podcast_managed_plan` geprüft),
zeigt Entfernen/Übertragen/Überspringen in einem Bestätigungsdialog und
entfernt die betroffenen Tracks anschließend über denselben
`prepare_media_removal`/`commit_removal`-Pfad wie „Titel vom iPod entfernen…";
bereits heruntergeladene Wunschfolgen laufen danach durch den normalen
Schreibpfad, noch nicht geladene bleiben unangetastet.

### Podcast-Abgleich mit dem Gerät: 4. November 2026

Nach jedem Laden einer Gerätedatenbank gleicht der Podcast-Bereich die Abos mit
dem ab, was wirklich auf dem iPod liegt; Vorbild ist `PodcastTrackMatcher` aus
`podcasts/podcast_sync.py`.

- `read_device_podcast_tracks` liest je Titel `track_id`, `media_type`,
  `play_count_1` und `last_played` (Mac- in Unix-Sekunden umgerechnet) sowie die
  MHOD-Texte 1/3/15 aus der Datenbank — die Enclosure-URL ist als UTF-8-MHOD
  kodiert, nicht als Standardtext.
- `reconcile_feed` indexiert nur Titel mit dem Podcast-Flag `0x04` und ordnet
  eine Folge zuerst über die Enclosure-URL zu, sonst über
  (Folgentitel, Sendungstitel) in Kleinschreibung; bei doppelten Schlüsseln
  gewinnt der letzte Eintrag.
- Ein Treffer setzt `status = on_ipod` samt `ipod_db_track_id` und übernimmt die
  Wiedergabe: `play_count` wächst nur, `last_played` nur vorwärts, eine negative
  Gehört-Markierung schützt den gespeicherten Stand, wird aber von einem neuen
  Abspiel auf dem Gerät aufgehoben.
- Ohne Treffer verschwindet ein veralteter Link, ein laufender Download bleibt
  unangetastet, ein Pfad ohne Datei wird gelöscht und der Status fällt auf
  `downloaded` bzw. `not_downloaded` zurück. Geändert wird nur gespeichert, wenn
  sich wirklich etwas geändert hat.
- `Folge auf den iPod übertragen…` schickt die gewählte, heruntergeladene Folge
  mit den Metadaten des Feeds (Titel, Sendung, Enclosure-URL, Episode-GUID) über
  den geschützten Schreibpfad auf das Gerät; nach dem Neuladen übernimmt der
  Abgleich Status und Track-Nummer. Bewusst noch nicht umgesetzt: das Einlesen
  der *Play Counts*-Datei, weshalb `recent_play_count` aus der Datenbank immer 0
  ist.

`podcast-device-reconciliation` prüft Zuordnung, Wiedergabe-Übernahme,
veraltete Links und die Spalten einer echten Datenbank-Fixture;
`podcast-catalog-end-to-end` und `qt-viewer-state-and-models` decken den Weg
durch Katalog und Fenster ab (inklusive Aufräumen eines Pfads, dessen Datei
fehlt). `podcast_sync_parity.py` vergleicht 15 Fälle Feld für Feld mit dem
retained `PodcastTrackMatcher`.

### Podcast-Ablage-Regeln: 4. November 2026

`plan_podcast_slots` entscheidet je Abo, welche Folgen auf dem Gerät bleiben und
welche weichen müssen; Vorbild ist `build_podcast_managed_plan` samt
`_plan_newest_mode`, `_plan_next_mode`, `_pick_candidates` und
`_should_clear_episode`. Es ist eine reine Rechnung: nichts wird geladen,
geschrieben oder gelöscht.

- `fill_mode = newest` bildet die Differenz zwischen den neuesten
  `episode_slots` Folgen und dem Gerätebestand. Was in den Top-N bleibt, bleibt
  liegen; nur was herausfällt, wird entfernt, und die Lücke wird mit den
  neuesten noch fehlenden Folgen gefüllt.
- `fill_mode = next` räumt zuerst nach den Regeln auf und füllt dann auf:
  `clear_when_listened` entfernt Gehörtes (Play-Count oder Override),
  `clear_older_than` alles, was älter als die Schwelle ist — gemessen am
  Zeitpunkt, zu dem der Titel auf das Gerät kam (`immediate`, `1_day`, `3_days`,
  `1_week`, `2_weeks`, `1_month`, `2_months`, `3_months`; `never` und unbekannte
  Werte löschen nie nach Alter). Kandidaten sind Folgen mit Downloadadresse,
  die nicht auf dem Gerät liegen und nicht als gehört gelten; sortiert nach
  Veröffentlichung, in `next` ab der neuesten bereits vorhandenen Folge.
- `clear_method = replace` entfernt nur mit Ersatz (und trimmt ein übervolles
  Gerät trotzdem auf die Slotzahl), `remove` entfernt unbedingt.
- Zum Schluss kappt ein Trim die Gesamtzahl auf `episode_slots` und entfernt
  dafür die am längsten auf dem Gerät liegenden Titel; die Bytes beider Seiten
  werden mitgezählt.

`podcast-slot-planning` prüft beide Modi, Gehört- und Altersregeln, die
Override-Ausnahme, den Ersatz-Zwang, den Überlauf-Trim und mehrere Abos.
`podcast_plan_parity.py` vergleicht 17 Fälle (einschließlich doppelter GUIDs,
fehlender Downloadadresse, `episode_slots = 0` und leerer Abos) inklusive
Reihenfolge und Byte-Summen mit der Referenz; auf der Python-Seite ist nur der
PC-Track-Bauer durch einen Platzhalter ersetzt, damit keine Audiodatei gelesen
werden muss.

Das *Anwenden* des Plans fehlt noch: das Entfernen von Titeln aus der
Gerätedatenbank ist im C++-Kern nicht portiert, deshalb bleibt es bei der
geprüften Entscheidung.

### Play Counts lesen und einrechnen: 4. November 2026

Der iPod schreibt die iTunesDB nicht selbst fort: er legt
`iPod_Control/iTunes/Play Counts` mit den Deltas seit der letzten
Synchronisierung an. `parse_play_counts`/`read_play_counts` und
`merge_play_counts` bilden `itunesdb_parser/playcounts.py` nach (libgpod
`playcounts_read()`).

- Kopf `mhdp` mit `header_length`, `entry_length`, `entry_count`; ein Eintrag
  trägt Play-Count, `last_played` (Mac-Zeit), Bookmark, Bewertung, unbekanntes
  Feld, Skip-Count und `last_skipped`. Kürzere Einträge liefern nur die Felder,
  die ihre Länge hergibt; `entry_length 0` liest nicht über den Puffer hinaus.
- Bewertung `0` bedeutet „keine Eingabe" und wird zu `-1` (unverändert) — eine
  auf dem PC gesetzte Bewertung wird also nie versehentlich gelöscht.
- Abgelehnt werden zu kleine Dateien, falsche Magic, abgeschnittene Dateien
  (weniger Bytes als Kopf und Einträge ankündigen) und ein Kopf unter 16 Byte;
  `read_play_counts` liefert dann nichts statt einer Ausnahme. Die Größe ist
  begrenzt, damit eine defekte Datei nicht den Speicher füllt.
- Die Einrechnung ist additiv: `play_count_1` und der Kompatibilitätszähler
  `play_count_2` wachsen um das Delta, `recent_playcount` hält das Delta dieser
  Sitzung, Skips ebenso, eine geänderte Bewertung legt den alten Wert als
  `app_rating` ab, der Bookmark des Geräts gewinnt, und Zeitstempel gehen nur
  vorwärts. Reihen jenseits der Datei verlieren nur ihre Sitzungsdeltas.
- Einträge gelten 1:1 in der Reihenfolge der `mhlt`-Zeilen, nicht über Track-IDs;
  weichen die Zahlen ab, wird bis zum kleineren Ende eingerechnet.
- Im Fenster werden die Deltas in den Geräte-Abgleich eingerechnet, bevor die
  Abos abgeglichen werden. Die Datei wird dabei **nur gelesen**: das C++
  schreibt die Datenbank an dieser Stelle nicht neu, deshalb bleibt ein zweiter
  Lauf bei denselben Zahlen (der Abgleich nimmt das Maximum, nicht die Summe).

`play-counts-merge` prüft Kopf, kurze Einträge, alle Ablehnungen und die
Regeln der Einrechnung; `playcounts_parity.py` vergleicht 14 Fälle — volle und
kurze Einträge, Bewertung 0, ältere Zeitstempel, mehr Titel als Einträge (und
umgekehrt), leere und defekte Dateien — Feld für Feld mit der Referenz.

### Erste Hardware-Abnahme: 4. November 2026

Geprüft wurde ein **iPod mini 2. Generation** (M9801, SysInfo `iPod Q22B`, Firmware
1.4.1) mit Flash-Mod auf 32 GB, FAT32, `FirewireGuid 0x000A270014174FB6`,
`hashing_scheme 0` (keine Prüfsumme). Bestand: 506 Titel in 50 Shard-Ordnern
(4,6 GB), 884 KB `iTunesDB`, 10 KB `Play Counts`, 124 KB `ArtworkDB`.

Ergebnis, alles **nur lesend** (`cpp/tests/hardware_check_device.py`):

| Prüfung | Ergebnis |
|---|---|
| Kopf und Datensätze | Version 115, 506 Titel, 262 Alben, 5 Playlists, 5 Podcast-Playlists, 2 Smart |
| Titel gegen `load_ipod_library` | 506 = 506, die ersten acht Titel **identisch** |
| Playlist-Titel | 5 = 5, identisch (Master heißt wie das Gerät) |
| Play Counts gegen `parse_playcounts` | 506 Einträge **Feld für Feld identisch**, 1 mit Aktivität (Folge 503) |
| Gerätezeit gegen `read_device_time_context` | beide `database_header`, Offset 7200 s |
| Nicht lesbares Volume (vor dem Mounten) | `Database error 6`, Exitcode 1, kein Absturz |

**Gefundener Fehler, auf dem Gerät gemessen:** Die Datenbank deklariert `UTC+2`,
der Podcast-Pfad rechnete mit UTC — `last_played` lag damit **zwei Stunden** daneben
(3785242475 Mac → 1702390475 Unix statt 1702397675). Behoben durch
`read_device_time`: Geräte-`Preferences` (bekannte Layouts) → sonst der
Datenbank-Offset aus dem Kopf (+0x6C) → sonst UTC, nie geraten. Auf dem Gerät
gegen die Referenz bestätigt und in `podcast-device-reconciliation` mit den
Gerätewerten abgesichert.

Ebenfalls auf dieser Hardware belegt: das Öffnen des Volumes für
SCSI-Pass-Through (was `vpd_windows.py` für die HASH72-UUID braucht) wird ohne
Administratorrechte **verweigert**; die FirewireGuid ist dagegen ohne
Dateisystem und ohne Admin aus der USB-Geräte-ID lesbar.

### Schreibtest auf dem Gerät: 4./5. November 2026

Mit Freigabe wurde ein echter Schreibversuch gemacht
(`cpp/tests/device_write_probe.cpp`, Trockenlauf `--dry-run` schreibt nichts).
Das Gerät blieb **unverändert**: iTunesDB 884 217 B, 506 Dateien, kein neuer
Sicherungseintrag, beide Abbrüche erfolgten vor dem ersten Schreibzugriff.

- Trockenlauf: Gerät als *iPod Mini / 2nd Gen* erkannt, `hashing_scheme 0`,
  Zielort `:iPod_Control:Music:F00:0000.mp3` kollisionsfrei (die 30 Dateien in
  `F00` heißen zufällig, keine Ortsangabe doppelt), Titel und Dauer aus den
  ID3-Tags gelesen, 27 GB frei.
- **Fund 1, behoben:** Der Autor kannte nur die Datenbankversionen 0x19, 0x2d und
  0x4f; das Gerät schreibt **0x73 (115)**. Die Referenz leitet das MHIT-Profil
  allein aus der Größenklasse ab (≤0x12 → 156, ≤0x19 → 328, ≤0x2D → 504, sonst
  624). Nachgemessen: 0x13…0x19, 0x1a…0x2d und 0x2e…0x80 rendern je Klasse
  byte-identisch, `prepare_media_batch_addition` bildet das jetzt ab und lehnt
  nur noch ≤0x12 ab (`media-addition-and-identities` deckt 0x73 und 0x12 ab).
  Dabei kam eine **falsche Paritätserwartung** ans Licht: der Fall „unbekannte
  Version 0x50" war als Ablehnung notiert, obwohl die Referenz ihn schreibt
  (gemessen: `write_mhit` liefert das 624-Byte-Profil). Der Fall vergleicht
  jetzt das vollständige Ergebnis byte-genau; `music_addition_parity` läuft mit
  253 Fällen.
- **Fund 2, behoben:** Die Datenbank dieses Geräts hat **keine Künstlerliste**
  (Dataset 8 fehlt). `rebuild_database_lists` legt jetzt auf Wunsch einen
  Container an: der leere MHSD-8-Kopf kommt byte-gleich aus
  `write_mhsd_type8(write_mhli_empty())` (im Generator als `fresh_mhsd_type8`
  gepinnt und von `--check` bewacht), die Datensätze folgen dahinter,
  `child_count` und Gesamtlänge werden fortgeschrieben, bestehende Datensätze
  bleiben byte-identisch. Beim Anlegen werden die von den Tracks bereits
  referenzierten Künstler-IDs übernommen (ein Eintrag je Name, Doppel-IDs auf
  die erste gefaltet), Tracks ohne Künstlernamen verlieren ihre tote Referenz —
  genau das, was ein Neuschreiben der Referenz erzeugt. Auf dem Gerät geprüft:
  234 Künstler, 234 verschiedene Namen.
- **Fund 3, behoben:** Die Referenzdiagnose zählte `dangling_artist` auch für
  Geräte **ohne** Künstlerliste. Solche IDs sind bedeutungslos; gemeldet wird
  jetzt nur noch, wenn die Liste existiert (analog für Alben).
- **Fund 4, behoben:** Der Master dieses Geräts trägt eine Indexkategorie **36**,
  die weder wir noch der Referenz-Writer kennen, und **keine MHOD 53**. Beim
  Neuaufbau werden unbekannte Kategorien verworfen (die Referenz schreibt nur
  ihre eigenen), reine Permutations-Master ohne Sprungtabellen sind zulässig;
  gemischt halbe Paare bleiben ein Fehler.
- **Fund 5, behoben:** Eine bestehende Podcast-Gruppe enthält Album-Textvarianten
  („necronomipod“ und „Necronomipod“). Die Referenz verlangt ein Album je Gruppe
  (`materialize_podcast_playlist` lehnt gemischte Gruppen ab, der Paritätsfall
  273 prüft das). Der datenbankweite Rebuild setzt deshalb
  `flatten_album_variants`: der Kopf einer gemischten Gruppe entfällt, jedes
  Album erhält seine eigene Gruppe — genau die Form, die ein Neuschreiben der
  Referenz erzeugt. Der reine Materialisierer bleibt streng.

**Erster echter Schreibvorgang am 5. November 2026:** `device-write-probe`
überträgt eine MP3 auf das Gerät (506 → 507 Tracks in zwei Läufen, dazwischen
aus dem Backup zurückgesetzt). Die Python-Referenz liest das Ergebnis
vollständig: 507 Tracks, 263 Alben, 5 Playlists, der neue Titel mit Artist,
Album und Gerätepfad. `cpp/tests/device_diff_check.py` vergleicht die
geschriebene Datenbank mit dem Backup: 499 von 506 Alt-Tracks byte-identisch,
7 gezielt verändert (5 tote Künstlerlinks, 2 doppelte Künstler-IDs), 234
Künstler. Die vorherige Datenbank liegt als `iTunesDB.deintunes-backup` auf dem
Gerät. Die Nachprüfung läuft mit
`python cpp/tests/hardware_check_device.py --executable cpp/build-Release/core-probe.exe
--playcounts-executable cpp/build-Release/playcounts-tests.exe --device D:/iPod_Control`
und bestätigt 507 Tracks, 5 Playlists, 506 identische Play-Counts-Einträge und den
Zeitversatz von 7200 s.

**Play Counts zurückgeschrieben am 5. November 2026:** `commit_play_counts` liest
die Datei selbst — ein veralteter Schnappschuss kann also nie doppelt falten —,
faltet die Deltas über `rewrite_database_records` in die MHIT-Zeilen, sichert die
alte Datenbank, ersetzt sie atomar und löscht danach genau die Dateien, die auch
die Referenz nach einem Commit entfernt: `Play Counts`, `iTunesStats`,
`PlayCounts.plist`, `OTGPlaylistInfo`. Auf dem Gerät: 506 Einträge, 3 Tracks
geändert (1× Wiedergabe mit `play_count_1`/`play_count_2`/`last_played`, 2×
Folgenposition als `bookmark_time`), Datei danach entfernt, 504 von 507 Tracks
byte-identisch, ein zweiter Aufruf schreibt nichts mehr. Die Referenz liest das
Ergebnis: 507 Tracks, Wiedergabezähler und Bookmarks vorhanden. Im Fenster steht
das als „Play Counts übernehmen…" im Dateimenü, mit Vorschau und Bestätigung.

**Titel vom Gerät entfernt am 5. November 2026:** `prepare_media_removal` prüft den
Entwurf gegen den Gerätebestand und nimmt den Titel aus Tracks, Masters, Gruppen-,
Kategorie- und Smart-Listen, Alben und Künstlern, ohne die übrigen Datensätze
anzufassen. `commit_removal` schreibt zuerst die Datenbank (mit Sicherung) und
löscht erst danach die Nutzdatei; scheitert der Austausch, bleibt die alte
Datenbank stehen und keine Datei verschwindet. Auf dem Gerät: der zuvor
hinzugefügte Testtitel verließ die Datenbank (507 → 506 Tracks), die Datei
`:iPod_Control:Music:F00:0000.mp3` wurde gelöscht, alle 506 verbliebenen Tracks
blieben byte-identisch (0 verändert), 14 Playlist-Einträge fielen weg, ein Album
und ein Künstler wurden frei und entfernt (233 Künstlerzeilen wie vor dem
Hinzufügen). `cpp/tests/device_diff_check.py` meldet `ok: true`; die vorherige
Datenbank liegt als `iTunesDB.deintunes-backup` (916 529 B) auf dem Gerät. Im
Fenster steht das als „Titel vom iPod entfernen…" im Dateimenü, nur bei
geöffnetem Gerät und Auswahl aktiv, mit Bestätigungsdialog.

**Auswerfen am 5. November 2026:** `eject_device` prüft den Pfad, bevor irgendeine
Geräte-API läuft: nur die Wurzel eines eigenen Volumes mit `iPod_Control` darf
ausgeworfen werden, ein virtueller iPod (`iPodInfo.json`) wird ohne Betriebssystem
geschlossen und ein Ordner im Host-Volume wird abgelehnt — sonst würde die
Systemplatte getrennt. Danach werden offene Schreibzugriffe geflusht, das Volume
exklusiv gesperrt (kurzer Retry) und dismounted, das Medium über
`IOCTL_STORAGE_EJECT_MEDIA` abgeschaltet und als Rückfallebene das Shell-Verb
„Eject“ aufgerufen; Erfolg ist erst erreicht, wenn der Laufwerksbuchstabe
verschwindet. Im Fenster steht das als „iPod auswerfen…“ im Dateimenü, nur bei
geöffnetem Gerät aktiv, mit Bestätigung und anschließendem Schließen der Ansicht;
`device-write-probe --eject` meldet dasselbe als JSON. Belegt sind die
Ablehnungspfade (leerer Pfad, fehlendes `iPod_Control`, Ordner im Host-Volume,
virtueller iPod) im Unit-Test und über den Probe; der echte Unmount bleibt eine
Sichtprüfung am Gerät. Offen bleibt die Sichtprüfung am Gerät (Künstlermenü,
Titelbildschirm, Folgenposition im Podcast-Menü).

**Geräteprüfung am 5. November 2026:** `check_device_integrity` prüft lesend die
drei Quellen der Referenz (`sync/integrity.py`): Jeder `Location`-Eintrag der
iTunesDB muss eine lesbare Datei benennen (A), jedes `db_track_id` in
`iPod_Control/iTunes/iOpenPod.json` muss noch in der Datenbank stehen (B), und
in `iPod_Control/Music/F##` darf kein Medium liegen, das kein Track referenziert
(C). Die Pfadauflösung folgt `sync/ipod_track_paths.py`: `:iPod_Control:Music:…`,
POSIX-/Windows-Pfade mit `iPod_Control` und `file://`-URIs werden aufgelöst,
Traversal-Segmente, NUL-Bytes und Pfade, die das Gerät verlassen, abgelehnt.
AppleDouble-Reste (`._*`), Nicht-Medien und fremde Musikordner bleiben außen
vor; ein kaputtes `iOpenPod.json` meldet `mapping_rebuild_required` statt etwas
zu schreiben. Die Meldung ist wörtlich die der Referenz („Integrity check
passed — all data is consistent.“ bzw. die gezählte Liste). Im Fenster steht das
als **Datei → Geräteprüfung…**, läuft im Hintergrund mit Abbruch beim Schließen
und zeigt Zusammenfassung plus die ersten zwölf Auffälligkeiten;
`device-integrity-tests --check <root>` meldet dasselbe als JSON.
`device_integrity_parity.py` legt denselben Gerätebaum wie der C++-Test an und
vergleicht Anzahl, Titel, Orphan-Namen, Stale-Einträge und den Meldungstext mit
`integrity.check_integrity`.

**iTunes-Schutz am 5. November 2026:** `protect_from_itunes` schreibt die
schützenden `iTunesPrefs`-Flags der Referenz (`sync/itunes_prefs.py`): manueller
Sync, kein Auto-Start, Setup erledigt, Disk-Use an und einen Sync-History-Block
(Benutzer/Hostname) ab Offset 384. Die Library-Link-ID bleibt erhalten (aus der
Datei, sonst aus `mhbd` 0x48–0x50, sonst Null); unbekannte Bytes, die Dateilänge
und weitere History-Blöcke bleiben unverändert, eine kurze Datei wächst auf
einen Block, eine fehlende oder fremde Datei wird durch den 1232-Byte-`frpd`-
Puffer ersetzt. Geschrieben wird atomar über eine Temp-Datei; ein symbolischer
Link auf `iTunesPrefs` oder `iPod_Control/iTunes` wird abgelehnt. Im Fenster
steht das als **Datei → iTunes-Schutz anwenden…** mit Bestätigung und
Zustandsanzeige; `device-prefs-tests --prefs-dump|--prefs-protect` liefert
dasselbe als JSON. `device_prefs_parity.py` vergleicht die Feldwerte mit
`read_prefs` und die geschriebenen Bytes mit der Rezeptur aus
`protect_from_itunes` (15 Prüfungen, drei Szenarien). Die
`iTunesPrefs.plist`-Totals (`EstimatedDeviceTotals`) bleiben offen.

**Geräteinformationen am 5. November 2026:** `deviceSummary` baut die
Geräteübersicht aus rein lesenden Quellen: Modellzeile aus `SysInfo` und
Modelltabelle (Familie, Generation, Kapazität, Farbe — oder ausdrücklich „nicht
in der Modelltabelle"), Modellnummer, Seriennummer, FireWire-GUID, das
Signaturverfahren (keine/HASH58/HASH72/HASHAB), Datenbankversion samt
Kompressionshinweis, die Speicherbelegung über `std::filesystem::space` und die
Titel-/Playlist-Zahl der geladenen Sammlung. Im Fenster steht das als
**Datei → Geräteinformationen…**, nur bei geöffnetem Gerät aktiv; der Qt-Test
prüft, dass die Ansicht die Identitätsdaten des Fixture-Geräts enthält und für
eine lose Datenbank gesperrt bleibt.

**GUI-Struktur nach der Referenz am 5. November 2026:** Das Fenster hat jetzt die
Bauform aus `DESKTOP-PLAN.md` §2a. Links steht eine **Sidebar**
(`cpp/desktop/sidebar.{hpp,cpp}`) mit den Methoden der Referenz
(`native/src/iopenpod/gui/widgets/sidebar.py`): `selectCategory`,
`setEjectAvailable`, `setVideoVisible`/`setPodcastVisible`/`setPhotoVisible`,
`setTagFixesAvailable`/`setTagFixCount`, `show_save_indicator`,
`updateDeviceInfo`/`clearDeviceInfo` und `resetLibraryCategory`. Die Kategorien
stehen in der Referenzreihenfolge Gerät, Musik, Videos, Podcasts, Fotos als
prüfbare `QPushButton` `sidebarCategory0…4`; Klick wählt über einen
`std::function<void(int)>`-Callback (kein `Q_OBJECT`, kein moc). Auswurf-,
Tag-Fix- und Speicherzustand sind `QLabel` `sidebarEject`/`sidebarTagFixes`/
`sidebarSave`, der Geräteblock `sidebarDeviceName`/`sidebarDeviceDetail`/
`sidebarDeviceSummary`; Auswurfverfügbarkeit und Tag-Fix-Zähler liegen in den
dynamischen Properties `available`/`count`, sodass `retranslate(bool)` alle Texte
aus dem gespeicherten Zustand neu baut. Deutsch und Englisch sind wie in der
Referenz doppelt (Katalogtexte aus `assets/translations.json`, z. B.
„Kein Gerät verbunden“/„No device connected“, „Auswerfen“/„Eject“,
„{v0} Titel · {v1} Stunden“/„{v0} tracks · {v1} hours“). Abweichungen sind im
Code an der Referenzstelle vermerkt: der Auswurf bleibt eine Zustandszeile (der
Auswurf selbst steht im Dateimenü), der Tag-Fix-Zähler steht als Klammerzusatz
statt als Badge, und die technische Detailkarte ist noch nicht portiert.

Rechts steht `centralStack` (`QStackedWidget`) mit sechs Seiten in fester
Reihenfolge: `pageDevice` (Gerät, enthält die vorhandene Tabelle, den Suchfilter,
beide Quellenbäume, die Covervorschau und das Podcast-Dock), `pageLibrary`
(Bibliothek, zeigt das vorhandene `TrackModel`), `pagePodcasts` (Podcast-Abos,
verweist auf das Dock der Geräteansicht) sowie `pageSync`, `pagePhotos` und
`pageSettings`, die als nicht portierte Funktionen sichtbar, aber deaktiviert
sind (Property `available=false`, Erläuterungstext ausgegraut). Die Kategorie
„Fotos“ bleibt nach dem Laden eines Geräts sichtbar und deaktiviert, weil der
Foto-Schreibweg fehlt. Nach einem Neuaufbau — Sprachwechsel oder erneutes
Einlesen — werden Seite und Kategorie wiederhergestellt: die Seite geklemmt auf
`count()-1` wie in `app.py:1216`, die Kategorie über `selectCategory` ohne
erneutes Auslösen (`restore_page`/`restore_category`). Der Geräteblock wird aus
dem geladenen Datenstand gefüllt (Master-Playlist-Titel, sonst „Unk iPod“
gemäß `app.py:1456`, Modell aus `SysInfo`, Titelzahl, Albumzahl, Spielzeit) und
beim Schließen geleert.

Der neue Test `sidebar-tests` (`sidebar-structure-and-state`) prüft Objektnamen,
Kategorie-Sichtbarkeiten und -Rückfall, den Callback samt `force_emit`, die
Zustandszeilen, den Geräteblock und beide Sprachen; `qt-window-tests` prüft
zusätzlich Seitenreihenfolge, Seitenumschaltung über die Sidebar, die
Klemmung unzulässiger Seiten, die Deaktiviert-Zustände und den Zustandserhalt
nach Sprachwechsel und erneutem Einlesen. Stand: 30/30 Kern-Tests, 44/44
Qt-Tests, die Parity-Skripte des Desktoppfads unverändert grün.

**iTunesPrefs.plist-Totals am 5. November 2026:** `device_prefs`/`prefs_plist`
lesen und schreiben die `EstimatedDeviceTotals` der Gerätedatei. `DeviceTotals`
spiegelt die Referenz-Dataclass (`itunes_prefs.py:65-102`, inklusive
`used_bytes` und `music_pct`), `parse_device_totals`/`read_device_totals` liefern
`std::nullopt` für eine fehlende oder fremde Datei statt erfundener Zahlen.
`build_itunes_prefs_plist` erzeugt die Datei **bytegleich zu `plistlib`**
(Header, sortierte Schlüssel, Tab-Einrückung, `<array/>` für leere Arrays,
Base64-Zeilen mit 68 Zeichen auf Ebene 1), ersetzt `EstimatedDeviceTotals`,
bettet das geschützte `frpd`-Abbild als `iPodPrefs` ein und ergänzt die sechzehn
Standard-Arrays; alle anderen Schlüssel einer vorhandenen Plist bleiben
unverändert. `protect_from_itunes` schreibt sie nach der Binärdatei, mit den
Volumenzahlen aus `std::filesystem::space` (`capacity`/`available` wie
`shutil.disk_usage`). Eine Plist, die kein XML-Property-List ist, wird
abgelehnt statt überschrieben — die Referenz würde sie über `plistlib`
neu serialisieren; der Port kann binäre Plists nicht verlustfrei lesen und
rät deshalb nicht. Das ist die einzige bewusste Abweichung und im Code vermerkt.

Im Fenster füllt **Datei → iTunes-Schutz anwenden…** die Totals aus dem
geladenen Datenstand: Zählung und ganze Sekunden je Kategorie nach
`_media_totals` (`database_commit.py:215-237`: Podcast, Hörbuch, Serie,
Musikvideo, Video, sonst Musik). Byte-Zeilen bleiben leer, solange die
Geräte-Mediathek keine Dateigrößen kennt; eine unveränderte Kategorie übernimmt
den zuletzt vom Gerät gemeldeten Wert, eine geänderte meldet null — nie eine
erfundene Zahl. Die Geräteübersicht (Datei → Geräteinformationen…) zeigt die vom
Gerät gemeldeten Totals („Gerätetotals: … laut iTunesPrefs.plist belegt: …“)
oder ausdrücklich „keine iTunesPrefs.plist“.

`device-prefs-tests` prüft Dict-Aufbau und Summenzeilen, den Base64-Umbruch, den
Erhalt fremder Schlüssel, die Ablehnung nicht-XML-Plisten und den Schreibweg samt
eingebettetem Abbild; `device_prefs_parity.py` vergleicht jetzt 45 Prüfungen,
darunter die **bytegleiche** Plist-Ausgabe mit `plistlib` für eine neue und eine
vorhandene Datei sowie alle Totals-Felder mit `_parse_plist`. Das Skript läuft
neu auch im Desktop-Buildskript.

**Foto-Writer als Entwurf, 5. November 2026:** `photo_database` schreibt die
`Photos/Photo Database` jetzt **bytegleich zur Referenz** (`sync/photos.py`).
`build_photo_database` erzeugt `mhfd` → `mhsd` 1/2/3: `mhli` mit einem `mhii`
je Foto (MHOD 5 für das Vollbild-`mhni`, MHOD 2 je Thumbnail in aufsteigender
Formatfolge), `mhla` mit `mhba` (Titel-MHOD 1 und `mhia`-Mitglieder) und `mhlf`
mit `mhif` je Format. `photo_full_res_path` und `photo_db_path_string` folgen
`_full_res_rel_path_for_entry`, `_photo_rel_path_to_db_string` und
`_sanitize_photo_basename` (Stamm ohne Endung, Nicht-`[A-Za-z0-9._-]` → `_`,
Schnitt auf 180 Zeichen, Rückfall `photo<id>`).

Der Schreibweg bleibt ein **Entwurf**: die `.ithmb`-Kacheln selbst kann der Port
noch nicht kodieren (kein Bilddecoder im Kern), deshalb wird die Datenbank nicht
auf ein Gerät geschrieben, solange keine Kacheln existieren — dieselbe Haltung
wie beim Cover-Art-Entwurf. Die Kategorie „Fotos“ bleibt sichtbar deaktiviert.

Beim Bau fiel ein **Fehler im vorhandenen Leser** auf: er las MHOD-Texte ab
`+5` statt `+12` (`_parse_mhod_string`, photos.py:897-904) und hätte Albumnamen
echter Gerätedateien falsch gelesen — der eigene Fixture war an denselben
Annahme gebaut. Beides ist korrigiert.

Tests: `photo-database-tests` prüft Header-Felder (`mhfd` 132/unknown2/Datensatz-
zahl/`next_image_id`), das Rücklesen des Geschriebenen, die Pfadform und die
Basenamensregeln. `photo_database_parity.py` (neu, im Desktop-Buildskript)
vergleicht 16 Prüfungen: bytegleiche Ausgabe zum Referenz-Writer für dieselben
Datensätze, das Rücklesen der C++-Bytes mit `photos.read_photo_db` und die
Gleichheit beider Leser in beide Richtungen.

**Sync-Plan als Vorschau, 5. November 2026:** `cpp/desktop/sync_plan.{hpp,cpp}`
baut die Vorschau, die die Referenz vor einem Sync zeigt (`gui/syncReview.py`,
`gui/syncSummary.py`), aus den vorhandenen Bausteinen: `plan_podcast_slots`
entscheidet über die Folgen, `read_device_podcast_tracks` liefert die Größe der
Gerätedateien, die heruntergeladene Datei ihre Byte-Zahl und
`std::filesystem::space` den freien Platz. Die Liste behält die Reihenfolge des
Planers (erst Entfernungen, dann Übertragungen, dann die noch fehlenden
Downloads), zählt Bytes je Richtung und meldet `fits`, wobei Entfernungen ihren
Platz zuerst freigeben. Zusammenfassung und Zeilen gibt es in beiden Sprachen
(„2 entfernen · 3 übertragen · 1 nicht geladen · 12.3 MB benötigt, 40.0 MB
verfügbar“ / „… remove · … transfer · … not downloaded …“), inklusive der
Warnung, wenn der Platz nicht reicht.

Im Fenster ist `pageSync` dadurch eine echte Seite: **Datei → Sync-Plan…**
(`syncPlan`) wechselt auf die Seite, `syncPlanText` zeigt Zusammenfassung und
Zeilen, und der Hinweis darunter sagt ausdrücklich, dass diese Seite nur
vorausschaut und das Anwenden weiter über „Ablage anwenden…“ läuft — ein
vollständiger Sync-Schreiber ist nicht portiert. Der Eintrag ist nur bei
geöffnetem Gerät mit geöffneten Abos aktiv und wird nach Sprachwechsel und nach
jedem Einlesen neu berechnet; `updateDeviceActions()` folgt jetzt auch dem
Öffnen der Abos, damit die Aktion nicht auf einem alten Stand bleibt.

`sync-plan-preview` (`sync-plan-tests`) prüft leeren Plan, heruntergeladene und
fehlende Folge, Byte-Zählung, Platzprüfung mit und ohne Entfernung sowie die
deutschen und englischen Texte; der Qt-Test prüft die Seitenverfügbarkeit bis
`kPageSync`, die Aktion, den Seitenwechsel und den Planinhalt. Stand: 30/30
Kern-Tests, 45/45 Qt-Tests.

**Foto-Kacheln am 5. November 2026:** `cpp/include/deintunes/ipod/photo_thumbs.hpp`
und `src/photo_thumbs.cpp` bilden die Geometrie- und Kodierregeln aus
`sync/photos.py` nach. `photo_fit_dimensions` ist `_fit_dimensions` (Seiten-
verhältnis, `ceil`-Rundung), `photo_thumb_geometry` ist `_fit_photo_to_format`:
Zielraster ist immer die Formatgröße, das Bild wird eingepasst, ungerade
Überhänge werden gerade gemacht, `hpad`/`vpad` sind die Ränder je Seite und die
MHNI-Größe ist die sichtbare Region plus eine Randbreite; die Thumbnail-Rollen
(`photo_thumb`/`photo_list`) schneiden bildfüllend zu, solange `fit_thumbnails`
aus ist. Skalierung und JPEG/PNG-Dekodierung bleiben beim Bildlader.
`encode_photo_thumb` kodiert eine fertige RGB888-Leinwand über die generierte
ithmb-Formattabelle (`encode_ithmb_pixels`) in die Kachel des Formats; unbekannte
Formate, nicht unterstützte Codecs und falsche Eingabegrößen liefern eine leere
Kachel statt geratener Bytes.

Nachweis: `photo-thumb-geometry-and-tiles` prüft Ränder, Crop-to-fill, exakte
Treffer, unbekannte Quellgrößen, die Rahmengröße, die Rückdekodierung (RGB565
bleibt innerhalb von 8 Stufen) und die Ablehnung unbekannter Formate oder
Größen. `photo_thumbs_parity.py` vergleicht **158 Prüfungen**: die Geometrie mit
`_fit_photo_to_format` (fünf Quellgrößen × fünf Formate × beide Modi) und die
Kachelbytes mit `encode_image_for_format` für 1009, 1013, 1066 und 1015 —
**bytegleich**, einschließlich des rotierten BE_90-Formats. Damit fehlt zum
vollständigen Foto-Weg nur noch der Bildlader (JPEG/PNG → RGB und die
LANCZOS-Skalierung); Datenbank-Writer und Kacheln stehen.

**Foto-Schreibweg am 5. November 2026:** `photo_thumbs` schreibt jetzt auch die
Kachel-Dateien. `plan_photo_thumbs(quelle_w, quelle_h, formate, canvas_callback)`
spiegelt `_encode_photo_for_formats` (aufsteigend sortiert, unbekannte Formate
fallen heraus, Thumbnail-Rollen schneiden bildfüllend zu);
`write_photo_thumbs` hängt jede Kachel an `Photos/Thumbs/F<id>_1.ithmb` an — der
Offset ist die aktuelle Dateigröße wie in `photos.py:2373-2416`, geschrieben wird
über eine Temp-Datei mit atomarem Ersatz — und liefert die `PhotoThumbRecord`s
für `build_photo_database`. Der Qt-Lader `desktop/photo_image.{hpp,cpp}` dekodiert
die Bilddatei (`QImage`) und baut die RGB888-Leinwand je Format: bildfüllend für
die Thumbnail-Rollen, sonst mittig eingepasst auf schwarzem Grund. Die Pixel
selbst kommen von Qts Smooth-Skalierer, weil PIL-LANCZOS nicht bytegleich
reproduzierbar ist — dieselbe Haltung wie bei `cover_art.cpp`; Geometrie,
Records und Kacheln bleiben exakt die der Referenz.

`photo-image-to-database` prüft Dekodierung und Ablehnung fremder Dateien, den
schwarzen Rand der Briefkasten-Leinwand, das bildfüllende Zuschneiden und den
kompletten Weg Bild → Kacheln → Shards → `Photo Database` samt Rücklesen.
`photo-thumbs-tests` deckt zusätzlich die Shard-Semantik ab (Offset 0 beim ersten
Foto, Fortsetzung an der Dateigröße beim zweiten, keine Temp-Reste, Record-Werte).
Offen bleiben die Kopie der Vollbilddateien (`Photos/Full Resolution`), die
Verwaltung mehrerer Shards (`F<id>_2.ithmb`) und die Foto-Seite `pagePhotos`.

**Foto-Seite nach der Referenz, 5. November 2026:** `pagePhotos` übernimmt den
Aufbau von `gui/widgets/photoBrowser.py` (`_build_ui`, Zeile 569 ff.): oben ein
Kopf mit **Neues Album…**, darunter der **Drei-Spalten-Splitter** mit den
Größen 240/760/340 — links die **Alben**-Spalte (`photoAlbums`, beginnend mit
„Alle Fotos“, dann die Alben des Geräts), in der Mitte das **Fotoraster**
(`photoGrid`, Icon-Modus, 96 px, Raster 112×128) und rechts der **Betrachter**
(`photoViewerTitle`, `photoViewerPreview`, `photoViewerSummary`) mit den vier
Aktionen der Referenz — Export, Zu Album hinzufügen, Aus Album entfernen, Foto
löschen — die sichtbar **deaktiviert** bleiben, weil der Foto-Schreibweg noch
nicht angeschlossen ist; auch **Neues Album…** ist sichtbar deaktiviert.

Der Leser sammelt dafür jetzt die Thumbnail-Verweise eines Fotos
(`PhotoEntry::thumbs`: `format_id`, `offset`, `size`, Breite/Höhe und
`hpad`/`vpad` aus dem MHNI, Name aus dem MHOD-3-Pfad wie `photos.py:1256-1297`).
`photo_image` dekodiert daraus eine Kachel (`photo_tile_format` bevorzugt die
Rollen `photo_thumb`/`photo_list` wie `_default_tile_format_id`) und schneidet
die MHNI-Ränder ab; fehlende Shards, unbekannte Formate und kurze Frames bleiben
leer, statt eine Ersatzgrafik zu erfinden. Die Kategorie „Fotos“ in der Sidebar
ist genau dann bedienbar, wenn das Gerät eine gültige `Photo Database` besitzt.

Der Qt-Test prüft Alben-Spalte, Raster, den leeren Betrachtertext der Referenz
(„No photo selected“) und die deaktivierten Aktionen. Stand: 31/31 Kern-Tests,
47/47 Qt-Tests.

**Foto-Export am 5. November 2026:** Die erste schreibende Foto-Aktion ist
angeschlossen, in der Reihenfolge und Form der Referenz
(`photoBrowser.py:1787-1810`): **Exportieren…** im Betrachter öffnet den
Speichern-Dialog mit den Referenzfiltern („JPEG-Bild (*.jpg);;PNG-Bild (*.png);;
Alle Dateien (*)“), schlägt `_default_export_filename` vor (Name der Vollbilddatei,
sonst `photo_<id>.jpg`) und schreibt das Bild auf den PC; am Gerät ändert sich
nichts. `photo_export_image` nimmt dafür die Vollbilddatei aus dem MHOD(5)-Block
(`_device_full_res_path`) und fällt auf die größte gespeicherte Kachel zurück.
Der Leser liefert dazu jetzt `PhotoEntry::full_res_path`, und die Aktion ist nur
bei ausgewähltem Foto aktiv (`_update_action_states`). Die übrigen drei Aktionen
+ „Neues Album…“ bleiben sichtbar deaktiviert, bis der Foto-Schreibweg steht.

**Photo-Modell mit bytegleichem Roundtrip, 5. November 2026:** `read_photo_model`
liest die ganze `Photos/Photo Database` in die Strukturen des Writers —
`PhotoRecord` (Bild-ID, Original-/Vollbildgröße, `created_at`, `digitized_at`,
Vollbildpfad, Thumbnails) und `PhotoAlbumRecord` (ID, Name, Typ, Mitglieder,
`playmusic`/`repeat`/`random`/`show_title`, Übergangsrichtung, Folien- und
Übergangsdauer, `song_id`, Vorgängeralbum) — dazu die Formatgrößen aus
Datensatz 3 und `next_image_id`/`unknown2` aus dem `mhfd`-Kopf.
`serialize_photo_model` schreibt das Modell über `build_photo_database` zurück.
Der Paritätstest belegt das Entscheidende: eine von der Referenz geschriebene
Datei wird gelesen, neu geschrieben und ist **bytegleich** (`checks: 19`, drei
neue Prüfungen in `photo_database_parity.py`). Damit ist die Grundlage für die
Album-Aktionen gelegt — eine Bearbeitung kann keine Felder mehr verlieren.

**Album-Logik im Modell, 5. November 2026:** `create_photo_album`,
`add_photo_to_album`, `remove_photo_from_album` und `available_album_targets`
setzen die Regeln aus `photoBrowser.py:1836-1892` auf dem Modell um: Namen werden
getrimmt, leere Namen, der Master-Name „Photo Library“ und Dubletten werden
abgelehnt; ein neues Album bekommt die nächste ID über den vorhandenen (mindestens
100), Typ 2 und keine Mitglieder; Hinzufügen ist idempotent und verlangt ein
bekanntes Foto und Album; Entfernen löscht nur die Zuordnung — Foto und Datei
bleiben. `available_album_targets` bietet nur echte Alben an, in denen das Foto
noch fehlt (Master-Album ausgenommen). `photo-database-tests` deckt alle Zweige
ab. Damit fehlen zum Anschließen der drei Buttons nur noch der geschützte
Schreibweg (Sicherung + atomarer Ersatz) und die Referenzdialoge.

**Album-Aktionen am 5. November 2026:** Der geschützte Foto-Schreibweg steht
(`commit_photo_model`: alte `Photo Database` → `Photo Database.backup`, neue Bytes
über eine Temp-Datei atomar ersetzt, Symlink-Prüfung auf `Photos` und Datei, nur
der Foto-Baum wird berührt), und die drei Album-Aktionen sind nach der Referenz
angeschlossen (`photoBrowser.py:1836-1892`): **Neues Album…** fragt
`QInputDialog.getText("New Album", "Album name:")`, **Zu Album hinzufügen** zeigt
`getItem` über `available_album_targets` und meldet sonst „Keine Alben verfügbar“
(Referenz: „No Available Albums“), **Aus Album entfernen** bestätigt mit „Dieses
Foto aus dem iPod-Album ‚…‘ entfernen? Die Fotodatei bleibt erhalten.“ Jede
Aktion liest das Modell, wendet die Referenzregel an, schreibt zurück und lädt die
Seite neu; die Buttons sind wie in `_update_action_states` nur mit Foto (und bei
„Entfernen“ zusätzlich mit gewähltem Album) aktiv. `photo-database-tests` prüft
den Schreibweg samt Sicherung und Rücklesen; **nur „Foto löschen“ bleibt
deaktiviert**, bis der Löschpfad portiert ist.

**Podcast-Seite: manuelle Feed-Aktualisierung, 5. November 2026:** Die Seite
`pagePodcasts` hatte nur Titel und Hinweis; der Aktualisieren-Knopf existierte
nur im Podcast-Dock (`podcastRefresh`). Neu: `podcastPageRefresh` („Feeds
aktualisieren“ / „Refresh feeds“) auf der Seite, verdrahtet auf denselben Slot
`Window::refreshPodcast` wie der Dock-Knopf. Damit ist ein RSS-Abruf außerhalb
der automatischen Aktualisierung möglich, ohne dass man erst das Dock öffnen
muss. Zusätzlich fällt `refreshPodcast()` jetzt auf die **erste Abo-Zeile**
zurück, wenn im Dock keine Zeile ausgewählt ist — vorher lief der Aufruf von der
Seite aus ins Leere (`row < 0`). Grenze: aktualisiert wird **ein** Abo pro Klick
(der Podcast-Dienst führt einen Lauf zur Zeit); „alle Abos nacheinander“ ist
noch nicht implementiert.

**Konsistenzabgleich mit der Vorlage, 5. November 2026:** Zahlen aus
`podsyncHeader.py`, `window_layout.py`, `podsyncShell.py`, `libraryChrome.py` und
`styles.py` (`Metrics`/`Design`) gegen den Port geprüft und angeglichen: Kopfrand
**16/6/16/6** (vorher 12/2/12/2), Kopffläche **`canvas`** mit
**`border.subtle`** statt hellerer Fläche mit hartem Rand, Marke **11 pt**
(`Metrics.FONT_XL`, Bold) statt +2 pt, Bibliotheksspalte **248 px** mit Rand
**12** und Abstand **8** (`SIDEBAR_OUTER_MARGIN`, `CONTROL_GAP`), Scrollbalken
**8 px** breit mit Mindestgriff **36 px** (`Metrics.SCROLLBAR_W`,
`SCROLLBAR_MIN_H`). Offen und bewusst nicht angefasst: Logo-Pixmap im Kopf,
Menüleiste im Kopf (`setNativeMenuBar(false)`), Gerätespalte als `QScrollArea`
mit Breite `Sidebar + 18` = 306 und transparentem 2-px-Rahmen, sowie
`border.subtle` als eigene Farbe neben `border.default`.

**Style-Schicht (Stufe 7, vorgezogen), 5. November 2026:** Das Fenster hat jetzt
ein Stylesheet mit den Werten aus `gui/styles.py` und `themes/podsync-dark.json`
(Akzent `#73ADFF`, Hintergrund `#1C1D20`, Flächen `#222428`/`#292C31`/`#33373D`,
Rahmen `#454C57`, Text `#F1F2F4`/`#C3C8D0`/`#A0A8B4`): Kopfleiste mit feiner
Trennlinie und Markenschrift, Bibliotheksspalte als eigene Fläche mit
abgerundeten, hover-/aktiv-hervorgehobenen Kategoriezeilen, Ortszeile als
kleine Versalien-Zeile, Eingabefelder und Knöpfe mit 6 px Radius und
Akzentfokus, Tabellen/Gitter mit abwechselnden Zeilen ohne Raster, Kopfzeilen
als Flächenbalken, Menüs/Untermenüs im Theme, schlanke Scrollbalken ohne Pfeile,
Detailspalte `browserTrack` mit linker Trennlinie, Statusleiste abgesetzt. Es
wird ausschließlich über das Stylesheet gefärbt — im C++-Port zeichnet kein
Widget selbst, deshalb gibt es keine Konflikte mit eigenen `paintEvent`-Farben.
Stand: 31/31 Kern-Tests, 47/47 Qt-Tests.

**GUI-Stufe 2 (Spaltenkopf), 5. November 2026:** Der Kopf der Bibliotheksliste
trägt jetzt die Sortierrichtung (`setSortIndicatorShown`) und die
Referenzspaltenbreiten aus `gui/widgets/MBListView.py` — Titel 280, Künstler 190,
Album 190, Dauer 84 px, Spalten `Interactive` statt gestreckt, damit die
Zuordnung lesbar bleibt. Das Sortierfeld der Filterzeile setzt den Pfeil auf die
aktive Spalte, sodass Kopf und Ordnung nie auseinanderlaufen. Stand: 31/31
Kern-Tests, 47/47 Qt-Tests.

**GUI-Stufe 2 (Kontextmenü der Liste), 5. November 2026:** Die Titelliste der
Bibliotheksseite hat jetzt das Kontextmenü der Vorlage
(`gui/widgets/trackContextMenu.py`) mit denselben Aktionen wie die Geräteseite:
Kopieren, Trenner, „Zu Playlist hinzufügen“, „Aus Playlist entfernen“, Trenner,
Wiedergabe. Damit verhalten sich beide Listen gleich, ohne dass eine zweite
Aktionslogik entsteht — es sind dieselben `QAction`-Objekte (`copy_`,
`playlist_add_`, `playlist_remove_`, `playback_play_`), die auch die Menüleiste
nutzt. Stand: 31/31 Kern-Tests, 47/47 Qt-Tests.

**GUI-Stufe 2 (Filterzeile), 5. November 2026:** Die Bibliotheksseite hat jetzt
die Kopfzeile der Vorlage (`gui/widgets/gridHeaderBar.py`): links das **Suchfeld**
`libraryFilter` (Platzhalter „Suchen“/„Search“), rechts das **Sortierfeld**
`librarySort` mit den vier Spalten der Liste (Titel, Künstler, Album, Dauer).
Beide nutzen vorhandene Wege statt neuer Nebenläufigkeit: die Suche schreibt in
das bestehende Filterfeld (`librarySearch`, also Debounce → `submit`), und beide
Felder halten sich gegenseitig synchron; die Sortierung läuft über
`TrackModel::requestSort`, damit Liste und Geräteseite dieselbe Ordnung haben.
Der Qt-Test prüft die Felder, die vier Sortiereinträge und dass eine Eingabe im
Bibliotheks-Suchfeld den Filterweg erreicht. Stand: 31/31 Kern-Tests, 47/47
Qt-Tests.

Detailspalte der Vorlage (`gui/widgets/browserTrack`): ein Splitter mit der
Titelliste links und `browserTrack` rechts (260 px, Splits 760/300) mit
`libraryDetailTitle` (fett), `libraryDetailArtist`, `libraryDetailAlbum`,
`libraryDetailDuration` und `libraryDetailHint`. Die Auswahl in der Liste füllt
die Angaben; ohne Auswahl steht dort „Kein Titel ausgewählt“ mit dem Hinweis
„Wähle einen Titel, um seine Angaben zu sehen.“ — dieselbe Rolle, die
`browserTrack` in der Referenz übernimmt. Stand: 31/31 Kern-Tests, 47/47
Qt-Tests.

**GUI-Stufe 1 — Shell nach der Vorlage, 5. November 2026:** den Aufbau aus `window_layout.py`/`podsyncHeader.py`/`podsyncShell.py`:
eine **48 px hohe Kopfleiste** `podsyncHeader` mit der Marke **„DeinTunes“**
(`headerBrand`), darunter `mainLayout` mit **`podsyncLibrary`** links
(Abschnittskopf „AUF DIESEM PC“/„ON THIS PC“, darunter die Kategorien
`libraryCategory0…4`, dann der Abschnitt „AUF DIESEM IPOD“/„ON THIS IPOD“),
in der Mitte **`contentPane`** mit **`locationBar`** und dem Seitenstapel
`centralStack`, und **rechts die Sidebar** — wie in der Vorlage, die die
Gerätespalte rechts führt. Klick auf eine Bibliothekskategorie schaltet die Seite
und setzt die Ortzeile auf den Kategorienamen.

Der Qt-Test prüft die neue Struktur: Kopfhöhe 48, Marke, beide Abschnittsköpfe,
Kategorien 0…4, Ortzeile und den Kategorienwechsel (`locationBar` = „Music“).
Der Virtualisierungs-Wächter wurde auf < 260 Widgets angepasst (die Shell fügt
eine feste Zahl hinzu; 4.096 Titel dürfen keine Widgets erzeugen).
Stand: 31/31 Kern-Tests, 47/47 Qt-Tests.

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

### Gestaltungsschicht, Menüs im Kopf und Podcast-Kette: 5. November 2026

Die Qt-Shell zieht ihre Maße und Farben jetzt aus einer eigenen Token-Schicht
`desktop/design.hpp`. Sie ist keine neue Wertequelle: `metrics::FONT_*` sowie
`SIDEBAR_WIDTH`/`SCROLLBAR_W`/`SCROLLBAR_MIN_H` spiegeln `Metrics`
(gui/styles.py:376-442), `design::*` spiegelt `Design` (styles.py:498-533) —
`PAGE_MARGIN` 16, `CONTROL_GAP` 8, `CONTROL_RADIUS` 6, `PANEL_RADIUS` 8,
`SIDEBAR_ROW_HEIGHT` 32, `SIDEBAR_ROW_RADIUS` 3, `SIDEBAR_ROW_PADDING` 12,
`SIDEBAR_ICON_SIZE` 18 — und die Farben sind die Werte von
`themes/podsync-dark.json` (canvas `#1C1D20`, background_alt `#222428`,
surface `#292C31`, surface_raised `#33373D`, surface_hover `#454C57`,
border.default `#454C57`, border.subtle `#33373D`, text.primary `#F1F2F4`,
text.secondary `#C3C8D0`, text.tertiary `#A0A8B4`, text.disabled `#7D8794`,
accent `#73ADFF`, accent_light `#9AC3FF`, danger `#FF8993`, success `#65D49A`,
warning `#EFBC69`). Das Anwendungs-Stylesheet entsteht aus diesen Tokens
(`{canvas}`, `{sidebar_row_radius}`, … werden ersetzt), damit keine Regel einen
zweiten Zahlenwert führen kann. Der Fensteraufbau verwendet die Tokens direkt:
Kopfhöhe 48 (podsyncHeader.py:19), Kopfrand 16/6/16/6 (:22), Kopfabstand 12
(:23), Bibliotheksspalte 248 (podsyncShell.py:15) mit Rand 12 und Abstand 8
(:17-19), Ortszeile mit Rand (16, 4, 16, 4) und Mindesthöhe 28
(libraryChrome.py:16, :27).

Angeglichen an die Referenz wurden dabei: Kategoriezeilen mit Radius 3, Padding
`0 12px`, Mindesthöhe 32 und 10 pt (styles.py:925-937 statt des bisherigen
Radius 6), Abschnittsköpfe mit 9 pt DemiBold `text.secondary` und Padding
`0 4px 2px 4px` (styles.py:1039-1056), die Ortszeile mit 9 pt DemiBold
`text.primary` und Unterkante `border.subtle` und alle Rahmen auf
`border.subtle` statt `border.default`. Die rechte Gerätespalte hat nun eine
eigene Fläche, eine linke Naht in `border.subtle` und dieselben Zeilenmaße wie
die Bibliotheksspalte.

**Menüs.** `window.cpp` baut die Menüs jetzt in Reihenfolge und Verschachtelung
von podsyncHeader.py:36-117: Datei mit Neu ▸ (Playlist…, Intelligente
Playlist…) und Podcasts ▸ als Untermenü, danach die vier Mediathekbefehle und
Beenden; Bearbeiten mit Auswahl löschen…, Playlist ▸, Podcast-Reiheneinstellungen
(abhakbar, spiegelt den Abo-Bereich), Lokale Titel für intelligente Playlists ▸
und Einstellungen…; Ansicht mit Bibliotheksübersicht, Auf diesem PC ▸ und
Auf diesem iPod ▸ (je sieben Kategorien), Podcastdarstellung ▸,
Schnell-Buttons in Zeilen, Erscheinungsbild ▸ und Sprache / Language ▸;
Steuerung mit Wiedergabe / Pause und Voriger/Nächster Titel; iPod mit iPod
auswählen…, Neu einlesen, Medien manuell auswählen und übertragen…,
Ausgewählte Playlist übertragen…, Sync-Einstellungen und Vorschau…,
Geräte-Backups…, Verwaltung ▸ (Speicherverwaltung…, Tags normalisieren…,
Fotos…) und Sicher auswerfen; Hilfe mit Protokollordner öffnen und Über
DeinTunes…. Die Gerätebefehle (Geräteinformationen…, Geräteprüfung…,
iTunes-Schutz…, Play Counts übernehmen…, Titel vom iPod entfernen…) sitzen
nicht mehr im Dateimenü, sondern unter Verwaltung, und sind nicht dupliziert.
Nicht portierte Einträge sind sichtbar und dauerhaft deaktiviert. Stand dieses
Schritts waren das Playlist-Editor, Dateien zur Mediathek hinzufügen…, Musikordner
festlegen…, Lokale Mediathek sichern / übernehmen…, Auswahl löschen…, Regeln
bearbeiten…, Playlist löschen…, Lokale Titel für intelligente Playlists,
Podcastdarstellung, Schnell-Buttons in Zeilen, iPod auswählen…, Neu einlesen,
manueller Transfer, Playlist-Übertragung, Geräte-Backups…, Speicherverwaltung…,
Tags normalisieren… sowie Voriger und Nächster Titel. Inzwischen sind Musikordner,
Auswahl löschen, Podcastdarstellung, iPod auswählen, Neu einlesen, manueller
Transfer, Geräte-Backups und Speicherverwaltung portiert (die Abschnitte weiter
unten beschreiben sie). Jedes Menü setzt seine Zustände beim Öffnen neu
(`aboutToShow` → `refreshMenuActions`, podsyncHeader.py:125-126). Die
Beschriftungen stammen wörtlich aus `assets/translations.json` (deutsche Quelle,
englische Übersetzung), die Titel tragen die Zugriffstasten der Referenz.

**Menüleiste im Kopf.** Der erste Versuch, `QMainWindow::menuBar()` in das
Kopf-Layout zu hängen, ist in `window.show()` abgestürzt: Das QMainWindow hält
seine Menüleiste im eigenen Layout und verliert sie beim Umhängen. Der Port baut
deshalb eine eigene `QMenuBar` als normales Widget des Kopfes (Objektname
`headerMenus`, kein nativer Menüweg) und ruft `QMainWindow::menuBar()` nie auf.
Rechts stehen Stretch und Verbindungsanzeige (`headerConnection`, „● VERBUNDEN“/
„● GETRENNT“ beziehungsweise „● CONNECTED“/„● DISCONNECTED“, podsyncHeader.py:
127-132 und :313-317). Die Markenabbildung der Referenz (ipodIllustration) ist
nicht portiert, weil dem Port das Bild fehlt; die Marke steht ohne Symbol.

**Podcasts.** „Alle Feeds aktualisieren“ (Datei → Podcasts, F5) arbeitet die Abos
nacheinander ab: Der Katalog führt genau einen Lauf, nach dessen Abschluss
`pollPodcasts` den nächsten Index startet (`podcast_refresh_next_`); ein
fehlgeschlagener Feed bricht die Kette nicht ab, Abbrechen (Esc) beendet sie.
Die Seite „Podcasts“ ist keine Platzhalterfläche mehr: Sie zeigt Abo- und
Folgenliste (dieselben Modelle wie der Gerätebereich, Objektnamen
`podcastPageFeeds`/`podcastPageEpisodes`), übernimmt die Auswahl in den
Gerätebereich und lädt über „Feeds aktualisieren“ die ganze Kette.

**Gerätespalte.** Die Sidebar liegt in einer `QScrollArea` `podsyncDevicePane`
mit fester Breite Sidebar + 18 = 306, ohne Rahmen und ohne horizontale Leiste
(window_layout.py:72-84); während ein Ziehen über dem Gerät liegt, schaltet die
Eigenschaft `podsyncDropActive` den Rahmen auf `accent` (2 px).

**Abnahme.** Qt-Suite 47/47, Kernsuite 31/31, `qt-window-tests` grün. Der Test
prüft zusätzlich: Menüleiste im Kopf (`headerMenus` liegt im Kopf, kein nativer
Menüweg), Verbindungsanzeige folgt dem Gerät, Neu ▸ mit zwei Einträgen, Podcasts
als Untermenü von Datei, Verwaltung als Untermenü von iPod, beide
Bibliotheks-Untermenüs mit sieben Kategorien, nicht portierte Einträge
deaktiviert, Podcast-Seite mit denselben Abos und Folgen wie der Gerätebereich
und die Gerätespalte mit 306 px. Der Widget-Wächter vergleicht jetzt die
Widgetzahl vor und nach dem Laden von 4.096 Titeln (281 Widgets in beiden
Fällen) statt einer festen Obergrenze; er beweist damit direkt, dass Zeilen
keine Widgets erzeugen.

Noch offen bleiben: Foto löschen und Foto-Import auf das Gerät (vollauflösende
Kopie plus zweiter Shard `F<id>_2.ithmb`), Cover und bearbeitbare Tag-Felder in
der Detailspalte, Alben- und Künstleransichten, Playlist-Editor, Einstellungsseite
und der vollständige Sync-Schreiber. Diese Einträge sind im Fenster sichtbar
deaktiviert.


### Foto löschen: 5. November 2026

Der Löschweg der Fotoansicht ist portiert. `remove_photo(model, image_id)`
(`src/photo_database.cpp`) entfernt den Bilddatensatz und alle
Album-Mitgliedschaften aus dem Modell — mehr nicht; die Referenz macht im
schnellen Pfad dasselbe (photoBrowser.py:287-303). Die Funktion meldet `false`,
wenn das Modell das Bild nicht kennt, und lässt es dann unverändert.

Das Fenster fragt zuerst mit den Referenztexten („Foto löschen“ und „„{v0}“ jetzt
vom iPod löschen?“, photoBrowser.py:1894-1905; Titel ist der gespeicherte
Anzeigename, sonst „Foto <id>“). Danach läuft der bereits vorhandene geschützte
Schreibweg: Modell lesen, Datensatz und Mitgliedschaften entfernen, die
vollauflösende Datei über den im Datensatz gespeicherten relativen Pfad löschen
(eine fehlende Datei ist kein Fehler — `missing_ok=True`) und die Photo Database
mit Sicherung, Temp-Datei und Rename ersetzen. Thumbnail-Shards behalten ihre
Bytes, weil die Referenz sie ebenfalls nicht neu schreibt. Ein Datensatz ohne
eigenen Pfad führt zu keiner erfundenen Datei: dann wird nur die Datenbank
geändert.

Die Aktionszustände folgen `_update_action_states` (photoBrowser.py:1528-1535):
ohne Auswahl sind Exportieren, Zu Album hinzufügen, Aus Album entfernen und Foto
löschen gesperrt, mit Auswahl ist Löschen frei (Aus Album entfernen zusätzlich
nur bei einem echten Album).

Abnahme: Kernsuite 31/31, Qt-Suite 47/47, Foto-Parität 19 Prüfungen (`{"ok": true}`
gegen `photos._write_mhfd`). `photo_database_test.cpp` prüft den neuen Modellfall (Datensatz weg, Mitgliedschaften in Master- und eigenem Album weg, übrige Bilder unverändert, doppeltes Löschen meldet false, das bearbeitete Modell serialisiert weiter). qt_window_test.cpp prüft, dass „Foto löschen“ ohne Auswahl gesperrt ist.

### Fotos importieren: 5. November 2026

Der Importweg auf das Gerät steht. `import_photo_to_device` (`desktop/photo_image.cpp`)
schreibt zu einer Bilddatei die vollauflösende Kopie als JPEG (Qualität 92) über
eine Nachbardatei mit anschließendem Umbenennen und hängt je Geräteformat einen
Thumbnail-Rahmen an das passende Shard an (`photos.py:1529-1546`, `:2341-2372`,
`:2373-2416`). Die Formate kommen aus der Fotodatenbank selbst (Dataset 3,
`format_sizes`); ein Gerät, das keine Formate nennt, wird abgelehnt statt zu
raten. Der Rahmen landet in dem Shard, den die Datenbank für dieses Format
bereits benennt; nur ein Format ohne jeden Shard bekommt `F<id>_1.ithmb`. Damit
wächst auch ein vorhandenes zweites Shard (`F<id>_2.ithmb`) weiter, ohne dass der
Port Dateinamen erfindet. Die Referenz kennt nur `F<fmt>_1.ithmb` und bricht bei
einer nicht darstellbaren Shard-Größe ab; eine solche Grenzprüfung fehlt dem Port
noch, und ein eigener Foto-Sync (Mehrfachauswahl ganzer Ordner, Bild-Hash-Abgleich)
ist nicht portiert — der Port importiert die ausgewählten Dateien einzeln.

`add_photo` (`src/photo_database.cpp`) nimmt den fertigen Datensatz auf und trägt
ihn in jedes Master-Album (Typ 1) ein; eine bereits vergebene Bild-ID wird
abgelehnt, ein Import kann also nie ein vorhandenes Bild überschreiben. Das
Fenster vergibt die nächste freie ID (höchste vorhandene + 1, mindestens 100,
`photos.py:1202`), schreibt alle gewählten Bilder und legt die Fotodatenbank
danach über den geschützten Weg (Sicherung, Temp-Datei, Rename) neu ab. Der
Knopf „Fotos hinzufügen“ sitzt neben „Neues Album…“ und ist nur bei lesbarer
Datenbank mit Formaten frei; Fehler einzelner Bilder werden gesammelt und
gemeldet, ein vollständiger Fehlschlag schreibt die Referenzmeldung
„Fotoänderungen konnten nicht auf dem iPod gespeichert werden“.

Abnahme: Kernsuite 31/31, Qt-Suite 47/47, Foto-Parität 19 Prüfungen.
`photo_image_test.cpp` prüft den echten Import gegen ein temporäres
Geräteverzeichnis: vollauflösender Pfad `Full Resolution/iOpenPod/Urlaub_00100.jpg`,
JPEG in Quellgröße, zwei Rahmen bei zwei Formaten, Offset 0 beim ersten und
Anhängen an das bestehende Shard beim zweiten Import sowie die Ablehnung von
Geräten ohne Formate und von unlesbaren Bildern.
`photo_database_test.cpp` prüft `add_photo` (Master-Album, keine Doppelaufnahme,
Ablehnung doppelter und leerer IDs).


Weiter offen: Cover und bearbeitbare Tag-Felder in der Detailspalte,
Alben-/Künstleransichten, Playlist-Editor, Einstellungsseite und der vollständige
Sync-Schreiber.


### Auswahl löschen, Neu einlesen und manueller Transfer: 5. November 2026

Drei Menüeinträge der Referenz, die bisher nur sichtbar deaktiviert waren, sind
jetzt an vorhandene, geprüfte Wege gebunden.

**„Auswahl löschen…“** (Bearbeiten) folgt `podsyncHeader.py:296-311
delete_selection()`: Die offene Ansicht entscheidet. Ein Gerätetitel geht durch
den bestätigten Löschweg (`removeSelectedTrack`), ein PC-Titel verlässt den
Mediathekindex (`removeFromIndex`); die Mediendateien selbst bleiben liegen. Die
Aktion ist frei, sobald eine Zeile ausgewählt ist und die Ansicht sie löschen
kann (Gerätedatenbank oder PC-Index, nicht während eines laufenden Vorgangs).

**„Neu einlesen“** (iPod) lädt die geöffnete Bibliothek aus ihrer Quelldatei neu
(`podsyncHeader.py:98 window.resyncDevice`): eine Gerätedatenbank erneut über
`openDatabase`, ein PC-Index erneut über `openHostIndex` mit derselben
Sammlungskennung. Es wird nichts auf dem Gerät geschrieben; der Filter, die Seite
und die Kategorie bleiben erhalten, weil der bestehende Ladeweg sie wieder
anwendet.

**„Medien manuell auswählen und übertragen…“** (iPod) öffnet die Dateiauswahl für
`*.mp3`, `*.m4a`, `*.m4b`, fragt das Ziel (Musik, Podcasts, Hörbücher) und startet
den vorhandenen Übertragungsweg (`podsyncHeader.py:100 window.startPCSync`): Die
Übertragung prüft Ziel und Umfang, verlangt eine Bestätigung, sichert die
Datenbank und ist mit `Esc` abbrechbar. Gerätepflichtig, wie in der Referenz
(`refresh_menu_actions`).

Bewusst nicht in diesem Schritt: die Playlistverwaltung der Referenz und die
Einstellungsseite. Die lokalen Playlists der Referenz liegen in
`library/playlists.sqlite3` mit Regel-Payloads, Zyklusprüfung und eigenem
Auswerter (`application/local_playlists.py`) — das ist ein eigenes Arbeitspaket
und keine kleine Menüverdrahtung. Und der Port hat noch keine persistierten
Einstellungen; eine Seite ohne Wirkung wäre eine Attrappe. Beide bleiben sichtbar
deaktiviert.

Abnahme: Qt-Suite 47/47, Kernsuite 31/31. `qt_window_test.cpp` prüft, dass
„Auswahl löschen…“ ohne Auswahl gesperrt ist und mit ausgewähltem PC- bzw.
Gerätetitel frei wird, und dass „Neu einlesen“ sowie der manuelle Transfer erst
mit geöffnetem Gerät freigegeben sind; die dauerhaft unportierten Einträge
(Geräteauswahl, Speicherverwaltung, Geräte-Backups) bleiben gesperrt.


### Einstellungsdatei und Einstellungsseite: 5. November 2026

Der Port hat jetzt eine echte Einstellungsseite und die Datei dahinter.
`desktop/settings_store.hpp/.cpp` liest und schreibt `settings.json` dort, wo die
Referenz sie erwartet (`infrastructure/settings_paths.py:54-95`):
`PODSYNC_NATIVE_DATA_DIR/settings/settings.json`, sonst
`%APPDATA%\iOpenPod\settings.json`; ein `settings_dir`-Eintrag am Standardort
leitet auf ein anderes Verzeichnis um, und beim Speichern in ein eigenes
Verzeichnis bleibt dort eine minimale Umleitungsdatei zurück. Geschrieben wird wie
in `settings_persistence.py:53-66` eingerückt, UTF-8 und atomar über eine
temporäre Datei; eine unlesbare Datei wird gemeldet, aber nicht überschrieben.

Wichtig für den Bestand: Das Dokument bleibt als Ganzes erhalten. Der Port
interpretiert `ui_language` (`de`/`en`), `theme_mode` (`auto`/`light`/`dark`, mit
`auto` als Rückfall und dem alten `theme`-Feld als Migrationsquelle) und `log_dir`;
alle anderen Schlüssel der Referenz stehen unverändert in der Datei und werden
beim Speichern nicht angefasst. Das alte `theme`-Feld wird nicht umgeschrieben —
die Referenz migriert es ebenfalls nur beim Laden.

Die Seite „Einstellungen“ (letzter Platzhalter, jetzt `available=true`) zeigt
Sprache, Erscheinungsbild, Protokollordner und den Pfad der Datei. Jede Änderung
wird sofort gespeichert (Statuszeile nennt die Datei), die Sprache schaltet das
Fenster direkt um, das Erscheinungsbild setzt das Qt-Farbschema. Der Start liest
die Datei (`main.cpp`): Sprache und Farbschema kommen aus `settings.json`, ein
ausdrückliches `--language` auf der Befehlszeile gewinnt weiterhin. „Protokollordner
öffnen“ (Hilfe) nutzt jetzt einen gesetzten `log_dir`, sonst wie bisher
`<Datenordner>/logs`.

Abnahme: Kernsuite 31/31, Qt-Suite **48/48** (neuer Test
`settings-file-roundtrip`: Standardwerte, Umleitung, unbekannte Felder, altes
`theme`-Feld, atomares Speichern, unlesbare Datei bleibt unangetastet). Der
Fenstertest prüft die Seite selbst: Sprache/Schalter vorhanden, Dateipfad
angezeigt, Änderung von Erscheinungsbild und Sprache landet in der Datei
(`theme_mode`, `ui_language`), und alle sechs Seiten melden sich als verfügbar.
Die Einstellungen des Tests bleiben im temporären Verzeichnis.


### Lokale Playlists: 5. November 2026

Die lokalen Playlists liegen jetzt dort, wo die Referenz sie hält:
`desktop/playlist_store.hpp/.cpp` arbeitet auf
`<Bibliotheksordner>/playlists.sqlite3` (Tabelle
`playlists (id INTEGER PRIMARY KEY, payload TEXT NOT NULL)`,
`application/local_playlists.py:29-52`), also neben PC-Index und
Wiedergabe-Journal. Der Payload bleibt Text: Schlüssel, die der Port nicht
auswertet — `smart_playlist_rules`, `local_order`, `source_path`,
`local_paths`, `sort_order` — gehen unverändert durch Lesen und Schreiben. Neue
Playlists bekommen eine ID nach der Referenzregel
`secrets.randbits(61) | (1 << 61)`; die ID steht als Ganzzahl im Payload
(`QJsonValue(qint64)`, `toInteger()`), damit die 61 Bit den JSON-Rundlauf
überstehen — `double` würde sie runden.

Verdrahtet sind „Neu ▸ Playlist…“ (Name abfragen, reguläre Playlist mit leerer
Pfadliste anlegen, `create_regular`) und „Bearbeiten ▸ Playlist ▸ Playlist
löschen…“ (gespeicherte Playlist wählen, Bestätigung, Zeile löschen). „Playlist
löschen…“ ist nur frei, wenn der Store mindestens eine Playlist enthält, und
prüft das beim Öffnen des Menüs neu. „Intelligente Playlist…“, „Regeln
bearbeiten…“ und die Markierungsbefehle bleiben sichtbar deaktiviert: der
Regel-Editor und die Auswertung sind nicht portiert.

Abnahme: Kernsuite 31/31, Qt-Suite **49/49**. Neu sind `playlist-store-tests`
(Schema, Payload-Rundlauf mit unbekannten Schlüsseln, ID-Regel und -Bereich,
Ersetzen einer vorhandenen ID, Löschen genau einer Zeile, Persistenz über
`close`/`open`, Ablehnung von kaputtem JSON und eines nicht geöffneten Stores)
und `cpp/tests/playlist_store_parity.py`: Python (`LocalPlaylistStore`) liest die
vom Port geschriebene Datei — IDs als `int`, Titel, Pfade und `local_order` —,
und der Port liest die von Python geschriebene Playlist samt `source_path`. Der
Fenstertest prüft die Menüzustände: Anlegen ist frei, Löschen erst mit einer
gespeicherten Playlist, der Regel-Editor bleibt gesperrt.


### Musikordner festlegen: 5. November 2026

„Datei ▸ Musikordner festlegen…“ ist verdrahtet. Der gewählte Ordner wird als
Eintrag `{directory, recurse, media_types}` an `media_folders` in `settings.json`
angehängt (`settings_schema.py:214-215`, `infrastructure/media_folders.py`), ein
bereits eingetragener Ordner wird nicht doppelt aufgenommen, und danach läuft der
vorhandene, getestete Ordnerimport in den PC-Index (Fortschritt, Abbruch mit
`Esc`, Öffnen der neuen Sammlung). Der Sammlungsschlüssel entsteht dabei wie in
der Referenz aus Ordner, Rekursion und Medientypen.

Gelesen wird auch der alte Zustand: Eine Datei mit dem einzelnen Feld
`media_folder` (String) liefert einen Eintrag mit den vier Standard-Medientypen,
ohne dass die Datei dafür umgeschrieben wird. Unbekannte Einträge und Felder in
`media_folders` bleiben beim Speichern erhalten.

Bewusst offen: „Dateien zur Mediathek hinzufügen…“ bleibt deaktiviert. Der Port
importiert Ordner; einen Datei-Import in den PC-Index gibt es nicht, und ein
Umweg über temporäre Ordner wäre eine Attrappe.

Abnahme: Qt-Suite 49/49, Kernsuite 31/31. `settings-file-roundtrip` prüft den
Eintrag-Rundlauf (Verzeichnis und Medientypen bleiben) und die Migration des
alten `media_folder`-Feldes; der Fenstertest prüft, dass „Musikordner festlegen…“
angeboten wird.


### Detailspalte der Bibliothek: 5. November 2026

Die Detailspalte der Bibliotheksseite (`#browserTrack`) zeigt jetzt alles, was die
geladene Bibliothek hergibt: Cover, Titel (fett), Künstler, Album, Genre, Jahr,
Dauer, Datei- beziehungsweise Cover-Kennung und den Hinweis für die leere
Auswahl. Leere Werte werden ausgeblendet statt als leere Zeile stehen zu
bleiben — der Port erfindet keinen Platzhalter. Die Dauer steht im Format der
Liste (`m:ss`, ab einer Stunde `h:mm:ss`); das Jahr entsteht aus dem
Gerätezeitstempel des Datensatzes (Sekunden seit 1904, umgerechnet auf den
Unix-Bereich, ungültige oder fehlende Werte bleiben leer).

Das Cover kommt aus derselben Auflösung wie die Vorschau der Geräteseite:
`read_artwork_preview` liest die MHII-Verknüpfung des Titels aus der `ArtworkDB`,
der Zwischenspeicher für das zuletzt geladene (Gerät, Bild)-Paar wird geteilt.
Ein Titel ohne Artwork, ein fehlendes ArtworkDB oder ein unbekanntes Format
blenden das Bild aus; es gibt keine Ersatzgrafik. `updateLibraryDetail` ist eine
eigene Methode, damit ein Sprachwechsel die Detailspalte (auch ihren Leerzustand)
neu beschriftet.

Nicht editierbar: Die Felder sind Anzeige. Die Referenz bearbeitet Datei-Tags
über ihren Track-Editor und schreibt sie in die Mediendatei; einen ID3-/MP4-Tag-
Writer hat der Port nicht. Editierbare Felder ohne Schreibweg wären eine
Attrappe, deshalb bleibt das offen.

Abnahme: Qt-Suite 49/49, Kernsuite 31/31. Der Fenstertest prüft, dass die
Bibliotheksseite dasselbe Modell zeigt, dass die Detailspalte der Auswahl folgt
(Titel), und dass Cover und Genre ohne Daten ausgeblendet sind.


### Alben- und Künstleransicht der Bibliothek: 5. November 2026

Die Bibliotheksseite kann ihre Liste jetzt nach Titel, Album oder Künstler
anzeigen. In der Filterzeile steht dafür ein dritter Schalter (`libraryGroup`,
„Titel / Alben / Künstler“, libraryChrome.py:30-33 nennt Alben und Künstler als
Bibliothekskategorien). Bei „Alben“ und „Künstlern“ erscheint links eine Liste
(`libraryGroups`, Behälter `libraryGroupPane`) mit jedem vorkommenden Namen und
seiner Titelzahl; ein Eintrag filtert die Tabelle. „Titel“ blendet die Liste aus
und zeigt wieder die ganze Sammlung.

Der Filter läuft über einen `QSortFilterProxyModel` auf dem vorhandenen
virtuellen `TrackModel`: Das Quellmodell bleibt die eine Liste der offenen
Sammlung, es entsteht keine Kopie der Titel, und die Detailspalte bildet die
gefilterte Zeile über `mapToSource` auf den Datensatz zurück. Ein neuer
Bibliotheksstand (Modell-Reset nach Öffnen, Suche oder Sortierung) baut die
Gruppenliste neu auf und hebt den Filter auf, damit keine leere Tabelle bleibt.
Gruppennamen sind Daten und werden nicht übersetzt; die Beschriftungen des
Schalters folgen der Sprache.

Nicht portiert: eigene Alben- und Künstlerkategorien in der Seitenleiste der
Referenz (mit Covern und Drilldown). Der Port gruppiert innerhalb der
Bibliotheksseite.

Abnahme: Qt-Suite 49/49, Kernsuite 31/31. Der Fenstertest prüft, dass die
Bibliothekstabelle über den Proxy am `TrackModel` hängt, dass die Gruppenliste im
Titelmodus verborgen ist, im Album- und Künstlermodus Einträge zeigt, ein
gewählter Eintrag die Tabelle filtert und der Rückweg zur Titelliste wieder alle
Zeilen zeigt.


### Shard-Größen-Vorprüfung beim Foto-Import: 5. November 2026

Der Foto-Import prüft jetzt vor dem ersten Schreibzugriff, ob alle Thumbnail-
Rahmen noch in ihre Shards passen. Die MHNI speichert Offset und Größe eines
Rahmens als 32-Bit-Werte; ein Shard, der diese Grenze überschreitet, wäre nicht
mehr adressierbar. `photo_shard_fits(vorhandene Bytes, Rahmen-Bytes)` kapselt die
Regel (`vorhanden + Rahmen <= 0xFFFFFFFF`, und beide Werte einzeln im Bereich),
der Import misst die aktuelle Shard-Datei und bricht mit einer Meldung ab, statt
halb zu schreiben. Die Referenz macht dieselbe Vorprüfung vor jeder
Gerätemutation (`photos.py:2118-2177 _preflight_photo_ithmb_sizes`), allerdings
gegen die Dateisystemgrenze des Geräteprofils; ein solches Profil hat der Port
nicht, deshalb gilt die Grenze des eigenen Datensatzformats.

Abnahme: Qt-Suite 49/49, Foto-Parität unverändert. `photo_image_test.cpp` prüft
die Grenzwerte (voller Rahmen, ein Byte zu viel, letzter passender Rahmen,
übergroßer Shard) und der bestehende Import-Test läuft weiter gegen ein echtes
temporäres Geräteverzeichnis.


### Wiedergabe-Warteschlange: 5. November 2026

Die Wiedergabe hat jetzt eine Warteschlange. Ein Start (Menü, Kontextmenü,
Doppelklick) nimmt die sichtbare Liste als Warteschlange und die gewählte Zeile
als Einstieg (`app.py:769-782`); auf der Bibliotheksseite sind das die Zeilen des
Album-/Künstlerfilters, zurückgerechnet auf das `TrackModel`, sonst die Zeilen der
Geräteansicht. „Voriger Titel“ und „Nächster Titel“ gehen genau einen Schritt
innerhalb der Warteschlange und nie über ihre Enden (`app.py:966-972`); beide
sind nur innerhalb derselben freigegeben. Läuft ein Titel zu Ende, startet der
nächste aus der Warteschlange, der letzte beendet sie (`app.py:1015-1018`);
Stoppen und Pause bleiben unverändert und behalten ihre Fortsetzungsposition.
Ein neuer Bibliotheksstand verwirft die Warteschlange, solange nichts spielt,
weil die Zeilennummern dann nicht mehr stimmen.

Einschränkung, ausdrücklich: Der Lauf vor/zurück ist im Test **nicht**
automatisiert. `qt-window-tests` prüft, dass beide Aktionen vorhanden und ohne
laufende Wiedergabe gesperrt sind; das Öffnen einer echten Audiodatei und das
Durchschreiten der Warteschlange bleibt ein manueller Prüfschritt, weil der Test
kein Audio startet (MCI-Gerät, mögliche Dialoge).

Abnahme: Qt-Suite 49/49, Kernsuite 31/31.


### Nur ungespielte Folgen: 5. November 2026

„Ansicht ▸ Podcastdarstellung ▸ Nur ungespielte Folgen“ ist jetzt verdrahtet und
filtert beide Folgentabellen (Gerätebereich und Podcast-Seite). Das Kriterium ist
das der Referenz: eine ausdrückliche Markierung (`listened_override`) gewinnt,
sonst gelten eine Wiedergabe (`play_count > 0`) oder ein Wiedergabezeitpunkt
(`last_played > 0`) als gehört (`podcastBrowser.py:_episode_is_listened`,
`localPodcastBrowser.py:53-55, :211-212`).

Umgesetzt als `PodcastEpisodeFilter`, ein `QSortFilterProxyModel` ohne `Q_OBJECT`
(das Projekt bleibt ohne moc); das Modell beantwortet dafür die Rolle
`PodcastEpisodeModel::ListenedRole`. Beide Tabellen hängen am selben Filter, die
Auswahl bleibt also eine. Weil die Folgentabelle gefiltert ist, rechnet
„Folge herunterladen…“ die sichtbare Zeile mit `mapToSource` auf die Folge des
Abos zurück. Der Filter wird nur freigegeben, wenn der Podcast-Bereich des
Geräts geöffnet ist; nach dem Umschalten setzt `refreshPodcastViews` die Auswahl
neu.

Nebenbefund: `QSortFilterProxyModel::invalidateRowsFilter()` ist in Qt 6.11 als
veraltet markiert und scheiterte an `-Werror`; der Filter nutzt jetzt
`beginFilterChange()`/`endFilterChange(Direction::Rows)`.

Abnahme: Qt-Suite 49/49, Kernsuite 31/31. Der Fenstertest öffnet ein Gerät mit
drei Folgen, von denen eine eine Wiedergabehistorie hat: ungefiltert drei Zeilen,
nach dem Einschalten zwei, nach dem Ausschalten wieder drei. Die Aktion selbst
ist nur mit geöffnetem Podcast-Bereich frei.


### Zähler bei Podcastreihen: 5. November 2026

Die Abo-Tabelle hat jetzt eine Zählerspalte. `Ansicht ▸ Podcastdarstellung ▸
Zähler bei Podcastreihen` bietet die beiden Modi der Referenz
(`podsyncHeader.py:208-214`, `localPodcastBrowser.py:576-589`):

- **Ungehört** („unplayed“, Standard): zählt Folgen, die nach
  `podcastBrowser.py:_episode_is_listened` nicht gehört sind — Markierung
  (`listened_override`) gewinnt, sonst `play_count > 0` oder `last_played > 0`.
- **Noch nicht auf diesem iPod** („not_transferred“): zählt Folgen ohne
  Geräte-Track-ID (`ipod_db_track_id == 0`).

Die Spalte heißt je nach Modus „Ungehört“ bzw. „Auf dem iPod“ und zeigt
„N ungehörte Folgen“ beziehungsweise „N noch nicht auf diesem iPod“; die Zahl
entsteht in `podcast_feed_badge_count`, der Text in `podcast_feed_badge_label`.
Die Aktionen sind exklusiv (eine `QActionGroup`), die Wahl liegt als
`podsync_podcast_badge` in `settings.json` (Default „unplayed“, unbekannte Werte
fallen darauf zurück) und wird beim Start angewandt. Ein Moduswechsel setzt das
Modell zurück, damit Kopf und Spalte sofort stimmen.

Abnahme: Qt-Suite 49/49, Kernsuite 31/31. Der Fenstertest liest bei drei Folgen
(eine mit Wiedergabehistorie) „2 unplayed episodes“, schaltet auf den
Gerätezähler („3 not on this iPod“, alle ohne Track-ID), prüft den gespeicherten
Wert in `settings.json` und kehrt zum Ungehört-Zähler zurück.

### Podcastdarstellung: Reihen und Neueste: 5. November 2026

`Ansicht ▸ Podcastdarstellung` bietet jetzt auch die beiden Darstellungsmodi der
Referenz (`podsyncHeader.py:201-202`):

- **Podcastreihen** (Standard): die Folgenliste bleibt in der Reihenfolge des
  Abos, wie sie in den Abodaten steht (`sort(-1)` hebt eine Sortierung auf).
- **Neueste Podcasts**: dieselbe Liste, nach Datum absteigend. Die Datumsspalte
  trägt ISO-Text, deshalb ist die Textsortierung des Proxys zugleich eine
  Datumssortierung — das Quellmodell bleibt unangetastet, es wird nichts neu
  gebaut (`podcast_episode_filter_->sort(1, Qt::DescendingOrder)`).

Beide Einträge sind exklusiv (eine `QActionGroup`, „Podcastreihen“ ist angehakt)
und nur mit geöffnetem Podcast-Bereich frei. Die Referenz zeigt
in „Neueste Podcasts“ die neuesten Folgen **aller** Abos in einer Liste; der Port
sortiert die Folgen des gewählten Abos, weil die Folgentabelle an genau ein Abo
gebunden ist. Eine aboübergreifende Liste bleibt offen (siehe unten).

Abnahme: Qt-Suite 52/52, Kernsuite 31/31. Der Fenstertest setzt Datumswerte an
die drei Folgen, schaltet auf „Neueste Podcasts“ und erwartet „Folge 2“ (das
jüngste Datum) in der ersten Zeile sowie die exklusive Markierung; „Podcastreihen“
stellt die Abo-Reihenfolge wieder her.

### iPod auswählen mit eigenem Gerätescan: 5. November 2026

`iPod ▸ iPod auswählen…` (`podsyncHeader.py:96 window.selectDevice`) war der
einzige Menüeintrag, der ohne Gerätedienst sinnlos schien — der Port öffnet sonst
eine Datenbankdatei über den Dateidialog. Jetzt sucht der Port selbst:

- `desktop/device_scan.hpp/.cpp`: `scan_ipod_roots()` prüft übergebene
  Einhängepunkte auf `iPod_Control/iTunes/iTunesDB` (genau die Markierung, die
  auch der Gerätedienst der Referenz verlangt), `candidate_device_roots()` liefert
  die Kandidaten der Maschine — unter Windows alle Laufwerke, sonst `/media`,
  `/run/media`, `/Volumes` und `/mnt` ein bzw. zwei Ebenen tief.
- Der Dialog listet Einhängepunkt und Datenbankpfad, die Auswahl geht durch den
  normalen Lesepfad (`openDatabase`). Nichts wird geöffnet, geprüft oder
  geschrieben, was der Scan nicht gefunden hat; ohne Fund erscheint ein Hinweis.

Abnahme: Qt-Suite 52/52 (`device-discovery`), Kernsuite 31/31. Der neue Test
`tests/device_scan_test.cpp` legt eine Gerätestruktur und ein einfaches Volume
an: nur das Gerät wird gemeldet, die Reihenfolge der Wurzeln bleibt, eine
iTunesDB ohne `iPod_Control` zählt nicht, doppelte Wurzeln werden doppelt
gemeldet, und der echte Maschinenscan liefert nur vorhandene Datenbanken.

### Speicherverwaltung: 5. November 2026

`iPod ▸ Verwaltung ▸ Speicherverwaltung…` (`podsyncHeader.py:107`) öffnet den
Bericht aus `desktop/storage_report.hpp/.cpp` — dieselbe Gliederung wie
`databaseStorageBrowser.py:112-156` („Komponente“, „Größe“, „Grenze“, „Details“):

- klassische Geräte: `iTunesDB` (und `iTunesCDB`, falls vorhanden),
- SQLite-Geräte (`iTunes Library.itlp` vorhanden): die sechs `.itdb`-Dateien der
  Referenz in ihrer Reihenfolge (`database_storage.py:320-323`),
- `Artwork` und `Photos`: Datenbankdatei plus Summe der `.ithmb`-Shards darunter,
- freier und gesamter Platz des Volumes über `std::filesystem::space`,
- „Grenze“ nennt für jede Datenbankdatei den 32-Bit-Datensatzbereich
  (`photo_image.cpp:122-127`, `format_storage_size(0xFFFFFFFF)` = „4.0 GB“).

Größen formatiert `format_storage_size` wie `sync_executor.py:205-212` (eine
Nachkommastelle, 1024er-Schritte). Der Dialog liest nur; die Byte-Aufteilung pro
Chunk (`mhbd`/`mhsd`/`mhlt`/`mhod`) der Referenz ist **nicht** portiert und steht
als Hinweis in der Fußzeile.

Abnahme: Qt-Suite 52/52 (`storage-report`), Kernsuite 31/31. Der Test prüft die
Formatierung an den Grenzen (0, 1023, 1024, 1536, 5 GiB, 2 TiB), ein klassisches
Gerät (1000 B Datenbank, 210 B Artwork, 305 B Fotos, eine Nicht-Shard-Datei
zählt nicht), ein fehlendes Artwork-Verzeichnis („- + 0 x .ithmb“), ein
SQLite-Gerät (600 B aus zwei `.itdb`) und den geschlossenen Fall.

### Geräte-Backups: 5. November 2026

`iPod ▸ Geräte-Backups…` (`podsyncHeader.py:105`, `backupBrowser.py`) zeigt die
Sicherungen des Ports und legt neue an. `desktop/backup_store.hpp/.cpp` kopiert
`iTunesDB`, `iTunesCDB`, `ArtworkDB` und `Photo Database`, soweit vorhanden, nach
`<Einstellungsverzeichnis>/backups/<Gerät>/<Zeitstempel>/` und schreibt daneben
ein `snapshot.json` (Version, Zeitpunkt, Gerätename, Pfad, Summe, Dateiliste mit
Größen). Das Manifest wird atomar ersetzt, eine halb geschriebene Sicherung wird
wieder entfernt, und eine vorhandene Zeitstempelmarke wird nie überschrieben.

Bewusst schmaler als die Referenz: `sync/backup_manager.py` führt ein
content-addressable Objektverzeichnis mit Sperren, einem Manifest pro Snapshot
und einem Wiederherstellungspfad; der Port sichert Dateien einfach (ohne
Deduplizieren) und bietet **kein** Wiederherstellen und kein Löschen. Die
Snapshot-Liste liest nur Verzeichnisse mit lesbarem Manifest — fremde Ordner
bleiben unangetastet. „Ordner öffnen“ zeigt das Sicherungsverzeichnis im
Dateimanager.

Abnahme: Qt-Suite 52/52 (`backup-store`), Kernsuite 31/31. Der Test sichert ein
Gerät mit drei Dateien (1015 B, „1015.0 B“), prüft kopierte Größen, Manifest und
Liste, ignoriert ein Verzeichnis ohne Manifest, verweigert einen leeren
Gerätepfad und ein Gerät ohne Datenbank (ohne Rückstände) und liefert für einen
unbekannten Sicherungsordner eine leere Liste statt eines Fehlers.


### Paket 5: was bewusst nicht portiert bleibt: 5. November 2026

Die restlichen Einträge aus Paket 5 sind geprüft und mit Begründung offen; sie
bleiben sichtbar, aber deaktiviert (`refreshMenuActions`):

- **Schnell-Buttons in Zeilen**: Die Referenz zeichnet in jede Podcastzeile
  Abspiel- und Downloadknöpfe über einen Delegate. Der Port bedient Zeilen über
  Menü, Doppelklick und Auswahl; ein Delegate mit Trefferflächen, Fokus, Rollen
  und Tastaturbedienung ist ein eigener UI-Schritt.
- **Tags normalisieren…**: Die Referenz schreibt korrigierte Tags zurück
  (`_onIpodTagFixesRequested`). Dem Port fehlt der ID3-/MP4-Tag-**Schreiber**;
  eine Vorschau ohne Anwendung wäre eine Attrappe, deshalb bleibt der Eintrag
  aus. Die Zählung in der Seitenleiste zeigt weiterhin, was auffällt.
- **Vollständiger Bibliotheks-Sync**: `sync_plan` (Vorschau) **und** die
  Ausführung der Podcast-Regeln über „Ablage anwenden…“ sind portiert
  (`applyPodcastSlots`: entfernen über `commit_removal`, dann die geladenen
  Folgen über `TransferController`/`commit_transfer`, mit Bestätigung,
  Fortschritt, Abbruch und Sicherung). Offen ist `sync/sync_session.py`: der Sync
  über die ganze Bibliothek samt Medienordnern, Playlists, Artwork-Stapeln,
  Wiederaufnahme und Regel-Dialog (`syncPolicyDialog.py`).
- **Podcastreihen als Gruppenbaum** und **aboübergreifende Liste „Neueste
  Podcasts“**: beide brauchen ein zweites Podcastmodell mit eigener Auswahl-
  und Downloadzuordnung; die Sortierung der bestehenden Liste reicht dafür nicht.

Für alle gilt: Der Menüeintrag ist sichtbar, aber dauerhaft deaktiviert, damit
die Oberfläche nicht mehr verspricht, als der Port kann.

### Seitenhinweise auf dem echten Stand: 5. November 2026

`retranslate()` setzte zwei Hinweise, die den Stand früherer Pakete
wiedergaben — beide sind korrigiert:

- Die Sync-Seite bekam **zwei** `syncPageNote`-Texte; der zweite („Der
  Sync-Planer ist noch nicht portiert.“) überschrieb den richtigen, obwohl die
  Seite längst den echten Plan aus `plan_podcast_sync` rendert
  (`refreshSyncPlan`). Jetzt steht dort genau das, was noch fehlt: das Anwenden
  über „Ablage anwenden…“ wartet auf den Sync-Schreiber.
- Der Fotos-Hinweis behauptete „Der Foto-Schreibweg ist noch nicht portiert.“,
  obwohl `add_photo`/`import_photo_to_device` und das Löschen portiert sind. Die
  Seite hat jetzt eine eigene Fußzeile (`photoPageNote`, deaktiviert wie auf der
  Sync-Seite), die den portierten Import nennt und Alben, Album-Pflege und
  Export als offen ausweist.

Der Fenstertest hielt den alten Wortlaut fest (`qt_window_test.cpp`); er prüft
jetzt den neuen Text, den Sprachwechsel und dass die Fotos-Seite den Import
nennt und den pauschalen „Schreibweg fehlt“-Satz nicht mehr führt.

Abnahme: Qt-Suite 52/52, Kernsuite 31/31 (`qt-window-tests` grün).




### Bibliotheks-Sync, Scheibe 1: Policy und Vorschau: 5. November 2026

Referenz: `application/sync_policy.py` (Moden, Gerätekennung, Policy-Speicher,
Ordner-Inventar), `infrastructure/media_folders.py` (gespeicherte Ordner),
`application/sync_review_model.py` (Aktionen, Medien-Buckets, Zählungen),
`gui/syncSummary.py` (Zeilen der Zusammenfassung) und
`gui/syncConfirmation.py` (destruktive Aktionen). Portiert ist der rein rechnende
Teil; diese Scheibe schreibt nichts auf ein Gerät.

- **`desktop/sync_policy.hpp/.cpp`** — Moden `manual`/`mirror`/`session`
  (`sync_policy.py:16`), für Podcasts zusätzlich `rules`. `MediaFolderEntry`
  wird wie in `media_folders.py` normalisiert: Aliase (`audio`/`songs` → `music`,
  `images` → `photo`, …), Dedupe über den Ordnerschlüssel, Verständnis der alten
  String-Liste, `recurse`-Auswertung. Die Gerätekennung folgt der Referenz
  (`firewire_guid:` → `serial:` → `volume:`, sonst die Absage „keine verlässliche
  Gerätekennung“). `SyncPolicyStore` legt `policies(device PRIMARY KEY, value)`
  mit JSON je Gerät in einer Host-SQLite-Datei an, `get` liefert für unbekannte
  Geräte die manuelle Vorgabe, `all_folders` die deduplizierte Vereinigung.
  `scan_audio` inventarisiert die Ordner wie `sync_policy.py:82-106`: ein nicht
  erreichbarer Ordner ist ein **Fehler** (kein leerer Spiegel), Links/Junctions
  werden abgelehnt, `recurse == false` bleibt flach, sortierte Ausgabe.
  `SessionInventory` merkt sich die Baseline je Ordner für den Lauf und meldet
  nur Neuzugänge; ein nie beobachteter Ordner wird mit dem Referenztext
  abgelehnt.
- **`desktop/sync_review.hpp/.cpp`** — Aktionen `ADD_TO_IPOD` … `NO_ACTION`,
  Medien-Buckets in der Reihenfolge von `sync_review_model.py`. Der Matcher
  `score_pc_to_ipod_track` trägt die Gewichte der Referenz (Album 40, Titel 30,
  Künstler 25, Tracknummer 15, Disc 8, Jahr 4, Länge 12/7/3) und wertet einen
  identischen Dateinamen wie der Direkttreffer der Referenz mit 1000.
  `build_library_review` erzeugt die Vorschau: Zugänge für Dateien ohne
  Gegenstück, Entfernungen **nur** im Mirror und nur für Musikzeilen,
  Datei-Ersatz bei abweichender Größe, Metadaten-Änderung mit Felddiff
  (`Title: "alt" → "neu"`, Feldschlüssel wie `_METADATA_FIELD_LABELS`).
  `scope_review` bildet `scope_music_plan` nach (manual plant nichts, session
  behält nur die Neuzugänge), `bind_review`/`validate_review_target` verlangen
  bei Gerätewechsel, anderer Kennung oder neuer Datenbank-Generation eine neue
  Vorschau. Zusammenfassung, destruktive Aktionen, Zeilen und Mediengruppen
  folgen `syncSummary.py`/`syncConfirmation.py` in Deutsch und Englisch.

**Grenze, die bewusst offen bleibt.** Die Referenz erkennt vorhandene Titel
zuerst über einen akustischen Fingerabdruck (`fpcalc`/Chromaprint,
`sync/audio_fingerprint.py`) und führt dazu ein `iOpenPod.json`-Mapping. Beides
ist nicht portiert (externes Werkzeug bzw. Schreibpfad). Der Port nutzt deshalb
den **eigenen Metadaten-Matcher der Referenz** (`existing_track_matcher.py` —
dort der Weg ohne `fpcalc`) plus Dateiname und Dateigröße. „Datei ersetzen“
heißt hier also „Größe weicht ab“, nicht „Fingerabdruck weicht ab“; das steht
auch im Kopf der Header-Datei.

Abnahme: Qt-Suite **53/53** (`sync-library-policy-and-review` neu), Kernsuite
31/31. Der neue Test prüft Moden, Ordner-Aliase und Dedupe, den JSON-Rundlauf
der Policy, die Gerätekennungs-Reihenfolge, Speichern/Lesen/Vereinigung im
Store, das Ordner-Inventar (rekursiv, flach, fehlender Ordner, Datei statt
Ordner), die Sitzungs-Baseline mit Neuzugang, die Matcher-Gewichte, die
Vorschau (Zugang, Entfernung, Ersatz, Metadaten), beide Sprachfassungen der
Zusammenfassung, die destruktiven Aktionen, die Zeilen, die Mediengruppen sowie
die Bindungsprüfungen.

### Bibliotheks-Sync, Scheibe 2: die Vorschau in der Oberfläche: 5. November 2026

`desktop/library_sync.hpp/.cpp` verbindet die rechnende Scheibe mit echten
Daten, `Window::librarySyncPreview` und `Window::showLibrarySyncDialog` zeigen
sie an:

- **PC-Seite:** `read_pc_track_facts` liest die Tags jeder gefundenen Datei über
  `ipod::read_media_tags` (Größe immer aus der Datei). Nicht lesbare Dateien
  landen in `unreadable`, statt still zu verschwinden; der Leser ist injizierbar,
  damit Tests ohne echte Tag-Dateien auskommen.
- **Geräteseite:** `read_device_library_tracks` projiziert die MHIT-Zeilen
  (MHOD 1/2/3/4/5 = Titel/Location/Album/Künstler/Genre, dazu `size`, `length`,
  `track_number`, `disc_number`, `year`, `media_type`) in `DeviceTrackFacts`.
  Die Location bleibt wie gespeichert (`:iPod_Control:Music:F00:name.mp3`).
- **Gerätekennung:** `device_policy_key` nutzt `inspect_device`
  (FireWire-GUID → Seriennummer → Einhängepunkt als Volume-Ersatz),
  `sync_policy_database_path` legt die Policy-Datei neben `settings.json`.
- **Zusammenführung:** `build_library_sync` scannt die Ordner der Policy (bzw.
  die Sitzungs-Neuzugänge), liest die Tags, vergleicht mit den Gerätezeilen,
  wendet `scope_review` an und bindet die Vorschau an Gerät und Kennung.

Die Sync-Seite trägt dafür eine eigene Zeile: eine Modus-Auswahl
(`librarySyncMode`: Manuell/Spiegel/Sitzung, je Gerät in der Policy-Datei
gespeichert, Fallback auf die Ordner aus `settings.json`), den Knopf
„Sync-Vorschau…“ (`librarySyncReview`) und eine Statuszeile
(`librarySyncHint`) mit Kennung, gespeichertem Modus und Ordnerzahl. Der Dialog
zeigt die Zusammenfassung aus `syncSummary.py`, eine Zeile je Entscheidung, die
destruktiven Aktionen aus `syncConfirmation.py` und die Zahl der übersprungenen
Dateien; „Jetzt übertragen“ ist sichtbar, aber **deaktiviert**, bis die
Ausführung (Scheibe 3) existiert.

Abnahme: Qt-Suite **53/53**, Kernsuite 31/31. `qt_window_test.cpp` prüft die
Zeile an einem Gerät mit FireWire-GUID: Modus „manuell“ und aktiv, leere
manuelle Vorschau mit gemeldeten Gerätezeilen, „Spiegel“ übernimmt die Ordner
aus `settings.json`, eine Datei ohne Tags wird Zugang, eine Datei mit kaputtem
ID3-Kopf gilt als übersprungen, die unpaarige Musikzeile wird zum Löschen
vorgeschlagen, und der Rückwechsel auf „manuell“ wird gespeichert.
`sync_policy_test.cpp` deckt zusätzlich `read_pc_track_facts` mit injiziertem
Leser ab (Größe aus der Datei, unlesbare und fehlende Dateien gemeldet).


