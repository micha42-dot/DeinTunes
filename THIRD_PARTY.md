# DeinTunes: Projektcode und Komponenten

Der eigene DeinTunes-Code von Michael Förtsch steht unter der [MIT License](LICENSE).
Die ursprüngliche iOpenPod-Grundlage von John Gibbons steht ebenfalls unter MIT;
ihr unveränderter Lizenztext liegt unter [native/LICENSE-iOpenPod](native/LICENSE-iOpenPod).
Die Copyright-Hinweise beider Projekte bleiben erhalten.

Die Projektlizenz ändert keine Lizenzbedingungen von Bibliotheken, Laufzeiten,
Schriften oder anderen übernommenen Ressourcen. Die tatsächlich installierten
Komponenten und ihre vollständigen Lizenztexte sind unter
`native/src/iopenpod/assets/licenses` sowie im Über-Dialog verfügbar.
Weitere Ressourcenhinweise liegen bei den jeweiligen Assets.

Der neue C++-Kern enthält gebündelte IANA-Zeitzonentabellen aus `tzdata 2026.4`.
Die zugehörigen Lizenz- und Datenhinweise werden unter
`cpp/resources/licenses/tzdata.txt` mitgeführt. Compiler und Python-Pakete zur
Generierung sind Entwicklungswerkzeuge und keine Laufzeitabhängigkeiten des Kerns.

Die Unicode-Sortiertabellen des C++-Kerns wurden aus den Unicode-15.0.0-APIs von
CPython 3.12 abgeleitet. Die zugehörigen vollständigen Hinweise liegen unter
`cpp/resources/licenses/unicode.txt` und `cpp/resources/licenses/python.txt`.
Der C++-Kern führt zur Sortierung keinen Python-Code aus.

Die getrennte C++-Desktopvorschau verwendet unveränderte Qt-6.11.3-Bibliotheken
(Core, Gui, Widgets und Sql mit dem SQLite-Treiber) und MinGW-13.1-Laufzeitdateien. SDK und Compiler werden
nur für die Entwicklung unter `cpp/.cache` abgelegt. Archivquellen und feste
Prüfsummen stehen in `cpp/qt-sdk-manifest.json`. Die Qt-LGPL-/GPL-Texte,
Quellverweise und MinGW-Laufzeithinweise stehen unter `cpp/resources/licenses`
und werden bei der lokalen Bereitstellung neben die Anwendung kopiert.
Die Vorschau enthält keine Python-/PyQt-Laufzeit; die Hinweise für das bisherige
Gesamtprogramm gelten weiterhin für dessen eigene Pakete.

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

Die derzeit verwendete freie PyQt6-Version ist GPL-3.0-only-lizenziert.
Mutagen steht unter GPL-2.0-or-later, das mitgelieferte Qt unter LGPL v3.
MIT für die eigenen Quelldateien bedeutet deshalb nicht, dass die kombinierte
Anwendung mitsamt diesen Komponenten ausschließlich unter MIT verteilt wird.
Bei öffentlichen Paketen sind die zusätzlichen GPL-/LGPL-Pflichten einzuhalten,
insbesondere passende Lizenzhinweise und die Bereitstellung des erforderlichen
korrespondierenden Quelltexts. Eine Änderung der GUI-Bibliothek allein würde
die Mutagen-Lizenzbedingungen nicht beseitigen.

- [Riverbank: PyQt-Lizenzbedingungen](https://riverbankcomputing.com/commercial/license-faq)
- [Mutagen: GPL Version 2 oder später](https://mutagen.readthedocs.io/en/latest/)
- [GNU: GPL FAQ](https://www.gnu.org/licenses/gpl-faq.html)

Für eine Veröffentlichung Windows-Paket, Anwendungsquelltext, genaue
Abhängigkeitsversionen und Komponentennachweise demselben freigegebenen Stand
zuordnen. Eine Anwendungs-Quelltext-ZIP allein ersetzt nicht sämtliche
Quelltextpflichten der mitgelieferten Bibliotheken.

Der lokale Podcastkatalog verwendet außerdem [orjson](https://github.com/ijl/orjson).
Die geprüfte Windows-Auflösung hält dessen genaue Version fest. Die tatsächlich
mitgelieferten Lizenztexte einschließlich der Paketbestandteile werden durch
scripts/collect_licenses.py in assets/licenses/orjson.txt und den Über-Dialog
übernommen. Die eigene Projektlizenz bleibt unverändert.
