# DeinTunes: Projektcode und Komponenten

Der eigene DeinTunes-Code von Michael Förtsch steht unter der [MIT License](LICENSE).
Die übernommenen Teile von iOpenPod tragen den Copyright-Hinweis von John Gibbons.
Der ursprüngliche [MIT-Lizenztext von iOpenPod](native/LICENSE-iOpenPod) liegt dem Projekt bei.

## Welche Teile aus iOpenPod stammen

Der dokumentierte Ausgangspunkt ist **iOpenPod 1.68.1**, Commit
`a20242428b93b672d14b37230772dbad75139c69`. Das Manifest verzeichnet den
ursprünglichen Pfad und die SHA-256-Prüfsumme jeder erfassten Datei.
[Originalstand](https://github.com/TheRealSavi/iOpenPod/tree/a20242428b93b672d14b37230772dbad75139c69) · [Manifest](native/upstream-manifest.json)

| Bereich | Was DeinTunes verwendet | Nachweis |
| --- | --- | --- |
| iPod-Datenbank | Der C++-Kern enthält 148 Felddefinitionen für fünf Datensatztypen, Zuordnungen für intelligente Playlists und Standardwerte für neu angelegte Einträge. Die Generatoren lesen Definitionen und Ausgaben der Python-Referenz. | [Felder](scripts/generate_cpp_fields.py) · [Standardwerte](scripts/generate_cpp_authoring.py) |
| Gerätemodelle und Cover | Modellnummern, Gerätegenerationen, unterstützte Coverformate und ITHMB-Bildformate werden als C++-Tabellen eingebunden. Die ursprünglichen Quellen der Gerätedaten sind in den Python-Modulen vermerkt. | [Gerätetabelle](scripts/generate_cpp_device_table.py) · [Coverformate](scripts/generate_cpp_ithmb_formats.py) · [Quellen der Modelldaten](native/src/iopenpod/device/models.py) |
| Signaturen und Gerätezeit | Tabellen, Konstanten und Feldpositionen für HASH58 und HASH72 stammen aus der Referenz. Die dortigen Signaturmodule nennen libgpod als Vorlage. Für die Geräteuhr kommen die Städtenamen und Zeitzonen-Aliasse aus der Referenz, die Zeitumstellungen aus der IANA-Datenbank. | [HASH58](scripts/generate_cpp_hash58.py) · [HASH72](scripts/generate_cpp_hash72.py) · [Gerätezeit](scripts/generate_cpp_timezones.py) |
| Portiertes Verhalten | DeinTunes liest und schreibt iPod-Datenbanken und Cover in C++. Auch die Auswertung intelligenter Playlists und das Einlesen von Podcast-Feeds orientieren sich an der Python-Referenz. Vergleichstests prüfen Ergebnisse beider Implementierungen. | [Datenbank- und Coververgleiche](scripts/check_cpp_reference.py) · [Playlist-Auswertung](cpp/src/smart_evaluation.cpp) · [Feed-Vergleich](cpp/tests/podcast_feed_parity.py) |
| Titeleditor | Feldgruppen, Beschriftungen und schreibgeschützte Metadaten orientieren sich an `gui/widgets/trackEditorDialog.py` aus iOpenPod. Die entsprechenden Zuordnungen stehen heute in C++. | [C++-Umsetzung mit Verweisen auf den ursprünglichen Dialog](cpp/desktop/track_editor.cpp) |
| Eigenständige Weiterentwicklung | Die heutige Qt-Oberfläche, der Windows-Player mit Warteschlange und der Import von Titeln, Playlists und archivierten Podcastfolgen aus einer binären iTunes-Mediathek werden im DeinTunes-Projekt entwickelt. | [Albumansicht](cpp/desktop/album_header.cpp) · [Player](cpp/desktop/local_player.cpp) · [Warteschlange](cpp/tests/qt_window_test.cpp) · [Mediathekimport](cpp/desktop/host_index_writer.cpp) |

**Referenz im Repository.** Unter `native/src/iopenpod` liegen ursprüngliche
Quelldateien und Ressourcen neben späteren Anpassungen. Beim Abgleich am
4. Dezember 2026 stimmen von 470 Manifestpfaden 354 Dateien mit dem Original
überein, 38 sind geändert und 78 fehlen am ursprünglichen Pfad. Weitere 51
versionierte Dateien sind im Referenzbaum hinzugekommen. Diese Zahlen beschreiben
Dateien samt Ressourcen im Referenzbaum. Für die Windows-App werden die
C++-Quellen kompiliert. Eine weitere Kopie der MHOD-Felddefinitionen liegt unter
[`cpp/ref_mhod_defs.py`](cpp/ref_mhod_defs.py).

Der Abgleich ist mit `python scripts/report_iopenpod_origin.py --files` für
jeden Pfad nachvollziehbar. Textdateien werden mit beiden üblichen
Zeilenenden geprüft, Binärdateien bytegenau. So stimmt etwa
[`device/models.py`](native/src/iopenpod/device/models.py) mit dem Original
überein. Das Modul zum [Fortsetzen von Podcast-Downloads](native/src/iopenpod/podcasts/resumable_download.py)
kam bei DeinTunes hinzu. Sein [Vergleichstest](cpp/tests/podcast_download_parity.py)
verwendet diese erweiterte Referenz.

## Weitere Komponenten

Die Windows-Ausgabe enthält die MIT-Lizenztexte neben `DeinTunes.exe` und die
Hinweise zu mitgelieferten Komponenten im Unterordner `licenses`. Hinweise zu
Schriften, Bildern und Bibliotheken des Python-Referenzbestands liegen bei den
jeweiligen Ressourcen und im [Lizenzkatalog der Referenz](native/src/iopenpod/assets/licenses/catalog.json).

Der neue C++-Kern enthält gebündelte IANA-Zeitzonentabellen aus `tzdata 2026.4`.
Die zugehörigen Lizenz- und Datenhinweise werden unter
`cpp/resources/licenses/tzdata.txt` mitgeführt. Compiler und Python-Pakete zur
Generierung sind Entwicklungswerkzeuge und keine Laufzeitabhängigkeiten des Kerns.

Die Unicode-Sortiertabellen des C++-Kerns wurden aus den Unicode-15.0.0-APIs von
CPython 3.12 abgeleitet. Die zugehörigen vollständigen Hinweise liegen unter
`cpp/resources/licenses/unicode.txt` und `cpp/resources/licenses/python.txt`.
Der C++-Kern führt zur Sortierung keinen Python-Code aus.

Die C++-Desktopanwendung verwendet unveraenderte Qt-6.11.3-Bibliotheken
(Core, Gui, Widgets, Network und Sql mit dem SQLite-Treiber) und MinGW-13.1-Laufzeitdateien. SDK und Compiler werden
nur für die Entwicklung unter `cpp/.cache` abgelegt. Archivquellen und feste
Prüfsummen stehen in `cpp/qt-sdk-manifest.json`. Die Qt-LGPL-/GPL-Texte,
Quellverweise und MinGW-Laufzeithinweise stehen unter `cpp/resources/licenses`
und werden bei der lokalen Bereitstellung neben die Anwendung kopiert.
Die Anwendung enthaelt keine Python-/PyQt-Laufzeit.
Für iTunesCDB enthält der C++-Kern einen unveränderten Quelltextauszug aus zlib
1.3.2 von Jean-loup Gailly und Mark Adler. Der vollständige Lizenztext liegt in
`cpp/vendor/zlib/LICENSE`, der Ursprung und die SHA-256-Prüfsummen in dessen
`manifest.json`. Der Entwicklungsbuild prüft die Quellen; es gibt keinen
automatischen Download beim Bauen. Gzip-Dateioperationen gehören nicht zum
eingebundenen Funktionsumfang.

HASH72 verwendet unter Windows die vorhandene Betriebssystem-Kryptografie (CNG).
Auf Linux/macOS wird OpenSSL 3 für AES/SHA1 angebunden; bei einer späteren
Binärverteilung sind die zur tatsächlich verwendeten OpenSSL-Version gehörenden
Lizenztexte mitzuliefern. Der Windows-Kern bündelt keine OpenSSL-Binärdateien.

## Verteilung des Gesamtprogramms

Die Referenztests verwenden Mutagen unter GPL-2.0-or-later. Die mitgelieferten
Qt-Bibliotheken werden unter LGPL v3 verwendet.
MIT für die eigenen Quelldateien bedeutet deshalb nicht, dass die kombinierte
Anwendung mitsamt diesen Komponenten ausschließlich unter MIT verteilt wird.
Bei öffentlichen Paketen sind die zusätzlichen GPL-/LGPL-Pflichten einzuhalten,
insbesondere passende Lizenzhinweise und die Bereitstellung des erforderlichen
korrespondierenden Quelltexts.

Python-Referenzpakete (nur Entwicklung/Pruefung, keine Laufzeit): feedparser, mutagen, orjson, Pillow, numpy, pycryptodome, tzdata, requests (siehe cpp/requirements-desktop.txt und THIRD_PARTY-Hinweise oben).
