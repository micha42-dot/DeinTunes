# Repository-Abgleich

Quelle: https://github.com/TheRealSavi/iOpenPod

Geprüfter Commit: `a20242428b93b672d14b37230772dbad75139c69`
(Commit-Datum 2026-08-29), Projektversion 1.68.1. Abruf: 2026-09-23.
Dieser Stand enthält Änderungen gegenüber dem zuvor installierten PyPI-Paket
mit derselben Versionsnummer.

## Übernommen

- Beim ursprünglichen Abgleich: 23 geänderte Dateien und eine neue Datei;
  keine Upstream-Quelldatei entfernt. Spätere gezielte Entfernungen sind unten dokumentiert.
- Native Smart-Playlist-Vorschau im Hintergrund mit Abbruch und Schutz gegen
  veraltete Ergebnisse. Vorschauen verändern die Gerätedatenbank nicht.
- Playlistordner und Drag-and-Drop-Verwaltung einschließlich großer IDs.
- Verbesserte USB-Erkennung und `libusb-package==1.0.30.0` als neue Abhängigkeit.
- Korrekturen für Podcast-/Hörbuch-Konvertierung und Dateigrößenschätzungen.
- Weitere Änderungen an Scrobbling und Smart-Playlist-Auswertung.
- Optimiertes HASHAB-Modul. Zwei Referenzvektoren stimmen bytegenau mit der
  zuvor installierten Engine überein und sind als Regressionstest hinterlegt.

Unsere Anordnung und Bestätigungen bleiben bei der Zusammenführung erhalten.
Im Playlist-Schreibweg wurde die neue `notify`-Option mit unserer Bestätigung
kombiniert. Der Quellstand ist in `upstream-manifest.json` dokumentiert.

## UI und Prüfungen

Menü-Kopfzeile, gespeicherter Schnell-Button-Schalter, Hell-/Dunkel-Schalter,
neutrale iPod-Abbildung, kompakte Episodenspalten, ausklappbare Reiheneinstellungen
und Playlistnavigation in der linken Seitenleiste sind ergänzt.
Die Geräteabbildung zeigt keinen erfundenen Verbindungs- oder Speicherstand.

20 relevante Original-Testdateien unter `tests/upstream` erlauben die Prüfung
ohne zusätzlichen Checkout. Der Runner erzwingt unseren nativen Quelltext und
ein separates Testprofil. Ergebnis: **330 bestanden, 2 umgebungsbedingt übersprungen**.

Ein originaler Layouttest wurde angepasst: Eine kompakte Zeile wird nun zur
Detailkarte. Statt identischer Geometrie prüft er sichtbare Aktionen,
Beschreibung und überlappungsfreie Bereiche.

Für die ausdrücklich gewünschte lokale Aufbewahrung wurden außerdem zwei
Erwartungen in `test_podcast_storage_safety.py` geändert: Downloads bleiben nach
Übertragung sowie nach Entfernen einer gehörten Folge vom Gerät bytegenau erhalten.
Die Originalversion erwartete hier automatische lokale Löschung.
Ein zusätzlicher Fall prüft, dass ein während des Syncs heruntergeladener Podcast
anschließend mit seinem realen lokalen Dateipfad erhalten bleibt.

Zusätzlich: native Struktur-/Persistenz-/HASHAB-Tests, Qt-Navigation und
Bestätigungsdialoge, Abhängigkeitscheck, Installer-Syntax und Pfadgrenzen sowie
Ruff. Visuelle Prüfung mit tatsächlich abgerufenem Tagesschau-RSS, ohne
Geräte- oder Abonnementschreibvorgänge.

Ein Hardware-Abnahmetest für vollständige Übertragung, Auswerfen, Backups und
Firmware-Live-Update intelligenter Regeln steht weiterhin aus.

Gerätebezogene manuelle/spiegelnde/sitzungsbezogene Sync-Modi und deren zusätzliche
Prüfungen sind in [sync-settings.md](sync-settings.md) beschrieben.

## Bereinigung

Auf Wunsch wurden die drei Dienstmodule `lb_scrobbler.py`, `lastfm_scrobbler.py`
und `scrobble_plan.py` sowie deren Einstellungsseite, Authentifizierung und Sync-Aufrufe
entfernt. Frühere Zugangsdaten werden beim Laden der lokalen Einstellungen verworfen.
Die binären iPod-Abspielzähler, Bewertungen und Lesezeichen bleiben kompatibel.
Eigene Regressionstests prüfen deren Erhalt und verhindern, dass ein alter
sekundärer Gerätezähler allein eine neue Sync-Aktion auslöst. Der Manifesttest
erlaubt diese drei Originalmodule sowie die unter `intentional_removals`
ausdrücklich dokumentierten späteren Entfernungen.
Die früher ausschließlich dienstbezogenen Tests wurden entfernt; der darin
enthaltene Test zum Erhalt der Gerätezähler ist als eigener Test weitergeführt.

Lokale Wiedergabe und fortsetzbare PC-Downloads sind unabhängige Host-Funktionen.
Tests verwenden tatsächliche HTTP-Streams mit Range/ETag, lokale SQLite-Dateien
und eine WAV-Datei im echten Qt-Mediaplayer. Sie schreiben nicht auf einen iPod.

Web-Quelltext, Node-Abhängigkeiten, Next-Builds, alte Web-Pakete und temporärer
Checkout sind entfernt. Auch die ungenutzte installierte Original-iOpenPod-Kopie
und Flask samt ausschließlich dafür verwendeten Paketen wurden deinstalliert.
Der Entwicklungsordner enthält Quellen, Ressourcen, Tests und Werkzeuge sowie
die private Python-Umgebung. Kopierte EXE-/Laufzeitdateien, historische
Prüfergebnisse und die vollständig leere alte Web-Datenbank wurden entfernt.
Vorhandene Releases und Rückfallsicherungen bleiben erhalten.


## Bereinigung der Oberflächenressourcen (2026-10-04)

Neun nicht referenzierte SVG-Symbole wurden entfernt; die genaue Liste und der
Grund stehen unter `intentional_removals` im unveränderten Quellbestand des
Upstream-Manifests. Der Bestandscheck prüft, dass genau diese Dateien fehlen.
Die doppelte Qt-Sprachdatei wurde auf `assets/translations/qtbase_de.qm`
zusammengeführt. Gerätebilder, dynamisch geladene Anwendungssymbole und
Schrift-Fallbacks bleiben erhalten. Releases und Benutzerdateien wurden nicht
bereinigt.

## Quelltext- und Paketbereinigung (2026-10-10)

Entfernt wurden der ursprüngliche GitHub-Updater (`gui/auto_updater.py`) und seine
Dialoge, Startprüfung und Einstellungsaktionen. Er bezog sich auf iOpenPod-Releases,
deren Programmdateien nicht zu DeinTunes gehören. In den Einstellungen entfallen
außerdem die alten Links für iOpenPod-Fehlerberichte und die Spendenzeile; die
Autoren- und Lizenzangaben bleiben im Über-Dialog erhalten. Der geprüfte lokale
DeinTunes-Updater unter `scripts/update_desktop.py` bleibt aktiv.

Eine Importgraph-Prüfung aller ausführbaren Pfade zeigte die unbenutzte
`application/sync_plan_merge.py`-Implementierung und die Foto-Aliasdatei
`gui/widgets/photoTile.py`. Beide wurden entfernt. Der eigenständig ausführbare,
lesende Geräte-Diagnosebefehl `device/dump.py` bleibt für Entwicklung und Hardware-QA
im Quellpaket, wird jedoch nicht mehr in die Windows-GUI eingebettet.

Der nicht mehr installierte Scrollbar-Proxy, unreferenzierte Stilfunktionen und
alte Titelleisten-CSS-Adapter wurden entfernt. Neun weitere unbenutzte Glyphen und
ein doppeltes Pfeilsymbol entfallen; 14 ausschließlich dazugehörige Übersetzungen
wurden bereinigt. Dynamische Gerätebilder, Anwendungssymbole, auswählbare Themes
und Sprach-/Schrift-Fallbacks sind weiterhin tatsächlich verwendet und bleiben.
Die ursprüngliche Dateiliste mit Hashes im Manifest bleibt zur Herkunftsprüfung
erhalten; `intentional_removals` benennt jede gezielte Dateientfernung.

Bei einem Update werden ausschließlich die bekannten alten Ressourcen unter
`_internal/iopenpod/assets` entfernt, sofern das neue Paket sie nicht benötigt.
Die bisherigen Dateien werden gesichert; bei einem Fehler werden geänderte und
entfernte Programmdateien wiederhergestellt. Benutzerordner werden nicht auf
vermeintlichen Müll untersucht. Bestehende Releases bleiben unverändert erhalten.
