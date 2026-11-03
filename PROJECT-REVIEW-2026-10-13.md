# Kritische Projektprüfung: DeinTunes

Nachbearbeitung am 15. Oktober: Die vier konkreten Befunde sind korrigiert und
durch Regressionstests abgesichert. Mehrfach-Drag unterstützt jetzt auch Reihen
mit anschließender Bestätigung. Die Sync-Ansicht wird erst bei Bedarf aufgebaut;
Kataloge werden einmal eingelesen und kompakter gespeichert. DeinTunes hat eine
eigene Versionskennung, geprüfte Build-Constraints, eine vorbereitete Windows-CI
und ein lokales Git-Repository ohne Remote.

Präzisierung zum Downloadordner-Befund: Reproduziert war der interne
`remove_episode_download()`-Pfad. Das PC-Kontextmenü verwendet bereits einen
separaten Papierkorbpfad; die ursprüngliche Aussage über die normale
Kontextmenüaktion war zu weitgehend. Frühere gespeicherte Downloadwurzeln werden
jetzt auch vom internen Pfad geschützt unterstützt.

Die Hardware-Abnahme und die Veröffentlichungspflichten bleiben offen. Eine
weitergehende Aufteilung großer Module und die vollständige Entkopplung aller
Katalogschreibvorgänge vom GUI-Thread sind separate Architekturarbeiten.

Die folgenden Befunde dokumentieren den ursprünglichen Prüfstand. Für den
korrigierten Stand bestehen 479 Tests und 14 Untertests; zwei Tests wurden
übersprungen. Acht gezielte Regressionstests bestehen auch mit der Releasekennung
2026.10.15. Die Messung des Quelltextstarts ergab weniger Widgets und kürzere
Startzeit; für Themewechsel wurde keine Verbesserung nachgewiesen. Messbedingungen
und Grenzen stehen in `native/performance.md`. Paket- und Installationsprüfungen
werden getrennt im aktuellen `release/release-manifest.json` festgehalten.

Ursprünglicher Stand: 13. Oktober 2026. Geprüft wurde der aktuelle Quelltext zusammen mit dem
Windows- und Quelltextpaket dieses Datums. Diese Prüfung verändert keine
Programmfunktionen oder installierten Mediathekdaten.

## Gesamturteil

DeinTunes ist eine fortgeschrittene, funktionierende Beta mit einem klaren Nutzen:
eine unabhängige PC-Mediathek und eine übersichtliche Verwaltung klassischer
iPods. Die Anwendung verwendet echte RSS-, Datei-, Datenbank- und Sync-Verfahren.
Die Wahl einer nativen Qt-Anwendung passt zum Projekt. Die nächsten Schritte
sollten Verlässlichkeit, Reaktionszeiten und Wartbarkeit verbessern.

Ein uneingeschränktes öffentliches Stable-Release würde ich derzeit noch nicht
empfehlen. Die Hardware-Abnahme ist offen, einige Bedienungsfälle sind fehlerhaft,
und ein Teil der lokalen Zustandsverwaltung skaliert noch ungünstig.

## Nachgewiesene Bedienungsfehler

| Priorität | Befund | Nachweis und Auswirkung |
| --- | --- | --- |
| P1 | Bestätigung einer ganzen Podcastreihe kann bei gemischter Auswahl umgangen werden | Eine Reihe B mit zwei Folgen und eine Einzelfolge aus A auswählen; auf die bereits ausgewählte Einzelfolge rechtsklicken und „Auf den iPod“ wählen. Der echte Qt-Baum meldet drei Folgen, aber `whole_show=False`. `LocalPodcastBrowser.transfer_episode_rows()` leitet dies als unmittelbare Übertragung weiter. Damit wird die gewünschte Reihenbestätigung umgangen. Der additive Sync-Schutz bleibt bestehen; daraus folgt keine nachgewiesene unbestätigte Löschung. |
| P2 | Alte Downloads lassen sich nach einem Ordnerwechsel nicht normal entfernen | Eine verwaltete temporäre Datei im ursprünglichen Downloadordner anlegen, den Ablageort für neue Downloads ändern und die alte Datei entfernen. `DeviceWriteSafetyError` verhindert die Aktion; die Datei bleibt erhalten. Die Prüfung verwendet nur die aktuelle Downloadwurzel. Es fehlt die sichere Verwaltung früherer Ablageorte. |
| P2 | Auswahl einer eingeklappten Episode geht beim Aktualisieren verloren | Folge auswählen, ihre Reihe einklappen, `set_rows()` aktualisieren: vorher eine ausgewählte Folge, danach keine. Die Wiederherstellung materialisiert nur geöffnete Reihen. |
| P2 | Englisch ist noch nicht durchgängig umgesetzt | Im englischen Modus bleiben die Buttons des Sync-Dialogs „Jetzt übertragen“ und „Abbrechen“. Die gemeinsame Löschbestätigung enthält ebenfalls wörtliche deutsche Buttons und teilweise deutsche Zusatztexte. |

Betroffene Stellen:

- `native/src/iopenpod/gui/widgets/podcastTree.py:168` – Reihenmerkmal wird vom angeklickten Element statt von der gesamten Auswahl abgeleitet.
- `native/src/iopenpod/gui/widgets/localPodcastBrowser.py:293` – Reihenmerkmal entscheidet zwischen sofortiger Übertragung und Vorschau.
- `native/src/iopenpod/gui/widgets/localPodcastBrowser.py:484` und `native/src/iopenpod/podcasts/subscription_store.py` – neue Downloadwurzel bei unverändert gespeicherten alten Dateipfaden.
- `native/src/iopenpod/gui/widgets/podcastTree.py:44` – Wiederherstellung der Auswahl im verzögert aufgebauten Baum.
- `native/src/iopenpod/gui/syncConfirmation.py:49` und `native/src/iopenpod/gui/widgets/mediaActions.py` – unübersetzte Dialogtexte.

Mehrfachauswahl und ganze Reihen lassen sich außerdem im Podcastbaum nicht ziehen:
`startDrag()` akzeptiert genau eine Folge. Das ist eine funktionale Einschränkung
des Hauptworkflows; entsprechende Menüaktionen existieren bereits.

## Performance und Architektur

Der eingeklappte Podcastbaum wurde im letzten Release mit 61 Reihen und 23.799
Folgen erheblich beschleunigt. Der dokumentierte Median von 46 ms betrifft den
Baumaufbau. Er beschreibt weder den gesamten Start noch alle Medienansichten.

Die neue Prüfung mit dem echten Windows-Plattformtreiber und einem leeren
Testprofil ergab 13.244 ms für den Fensteraufbau und 861/837/687/632 ms für vier
Farbwechsel. Der anschließende Quelltext-Profiler ergab 13.750 ms bis zur
Oberfläche; Farbwechsel wurden nach mehreren Durchläufen schneller
(1.227/819/775/813/363/219 ms). Das Verhalten ist noch nicht gleichmäßig schnell.
Diese lokalen Quelltextmessungen sind keine Startzeitmessung der installierten EXE.

Der Profiler deaktiviert ausdrücklich den Bytecode-Cache. Rund vier Sekunden
des profilierten Starts entfielen auf Python-Kompilierung; das ist kein gleich
großer Kostenpunkt im eingefrorenen EXE-Paket. Weitere messbare Kosten liegen
beim Aufbau der Browser und beim Import umfangreicher GUI-Module. Im warmen
Farbwechsel entfielen rund 108 ms auf 28 `setStyleSheet()`-Aufrufe. Insgesamt
enthielt das leere Fenster bereits 990 Widgets. Daraus ergeben sich konkrete
Ansatzpunkte: weitere Ansichten erst bei Bedarf aufbauen, große Importketten
verkürzen und weniger Stylesheets neu setzen. Die EXE braucht eine eigene
vergleichbare Startmessung mit kleinem und großem Katalog.

Die Podcast-Persistenz ist atomar, schreibt bei Änderungen aber weiterhin den
vollständigen JSON-Katalog und dessen vorherigen Stand. Auch Hörstatusänderungen
stoßen dies aus dem GUI-Ablauf an. Das kann mit großen Katalogen merklich blockieren.
`LocalSubscriptionStore.load()` liest und parst den Katalog außerdem zweimal.
Einzelne Hörstände/Downloadzustände sollten künftig gezielt transaktional
gespeichert oder komplette Schreibvorgänge gebündelt außerhalb des GUI-Threads
ausgeführt werden. Dabei dürfen neue lokale Änderungen nicht von älteren
Hintergrundständen überschrieben werden.

Die Trennung in Anwendungsdienste, lokale Indizes und Hintergrundaufträge ist
eine gute Grundlage. Einige zentrale Dateien bleiben trotzdem sehr groß:
`syncReview.py` 4.713 Zeilen, `gui/app.py` 3.722 und `podcastBrowser.py` 3.629.
UI-Aufbau, Auswahl, Datenaufbereitung und Aktionen sind dort noch eng verbunden.
Gezieltes Aufteilen mit Verhaltenstests ist sinnvoller als ein kompletter Umbau.

## Sicherheit, Oberfläche und Qualität

Positiv sind manuelle Sync-Voreinstellungen, Änderungsvorschauen, zusätzliche
Löschzustimmung, Bindung an Gerätekennung und Datenbankgeneration, Pfadgrenzen,
atomare Dateischreibvorgänge, ein Instanz-Lock und konservative Behandlung
fehlender Quellen. Sofortige Audioübertragung ist ausdrücklich auf additive
Pläne begrenzt. Abonnements entfernen keine vorhandenen Audiodownloads.

Die Oberfläche ist gegenüber den früheren Ständen deutlich konsistenter:
gemeinsame Leisten, klare PC-/Gerätetrennung, dezenter Player und native
Kontextmenüs. Eine Mischung aus Podcastbaum, eigenen Episodenkarten und weiteren
Tabellen bleibt jedoch bestehen. Unterschiede bei Auswahl, Details und Aktionen
sind ein größeres Problem als weitere kleine Farb- oder Radiuskorrekturen.

Offen ist die Abnahme am echten iPod: Übertragung mehrerer Medienarten,
Playlists, Gerätewechsel, Auswerfen, Wiederherstellung und Firmware-Verhalten
intelligenter Playlists. Besonders Abbruch und unterbrochene Verbindungen müssen
an einem gesicherten Testgerät überprüft werden. Automatische Datei-/Datenbanktests
belegen nicht sämtliche Eigenschaften des Geräts und seiner Firmware.

## Release und Veröffentlichung

Die aktuellen Pakete passen anhand der Quelltext- und Paketprüfsummen zusammen.
Die Windows-ZIP ist 96,1 MiB groß; entpackte Programmdateien benötigen 210,4 MiB.
Das ist für einen gebündelten Python-/Qt-Desktopclient plausibel und kein Grund
für einen erneuten Frameworkwechsel. Entwicklungsumgebung und persönliche Medien
gehören nicht zu dieser Programmgröße.

Es gibt noch kein Git-Repository und keine CI-Konfiguration im Projekt.
Mehrere Laufzeitabhängigkeiten haben nur Mindestversionen statt einer vollständig
festgelegten Build-Auflösung. Versionierte Commits, eine reproduzierbare
Abhängigkeitsauflösung und eine Windows-Testpipeline fehlen deshalb noch.
Die Laufzeitversionsanzeige basiert weiterhin auf iOpenPod-Metadaten beziehungsweise
dem Fallback `1.68.1`, statt eine eigene DeinTunes-Releaseversion zu identifizieren.

Auch die Dokumentation braucht einen Abgleich: README beschreibt `native/qa`
als ausschließlich erzeugte Ergebnisse, tatsächlich liegen dort wiederverwendbare
Prüfskripte. Diese werden über `.gitignore` und die Quelltextpaketierung ausgeschlossen.
Solche Werkzeuge sollten in `scripts` eingeordnet werden; QA-Ausgaben bleiben separat.

MIT für die eigenen Quelldateien kann beibehalten werden. Für die Verteilung des
Gesamtpakets sind zusätzlich die Pflichten der enthaltenen GPL-/LGPL-Komponenten
zu erfüllen. Insbesondere die freie PyQt-Version und Mutagen sind relevant:
[Riverbank-Lizenzbedingungen](https://riverbankcomputing.com/commercial/license-faq),
[Mutagen-Lizenzangabe](https://mutagen.readthedocs.io/en/latest/).
Lizenztexte und eine ZIP des eigenen Programmcodes allein ersetzen nicht alle
Anforderungen an den korrespondierenden Quelltext der mitgelieferten Komponenten.

## Prüfumfang und nächste Prioritäten

Jetzt erneut geprüft: Quelltext-Lint, installierte Abhängigkeitskonsistenz,
SHA-256 und CRC beider Releasearchive, Übereinstimmung zwischen aktuellem Code
und Build sowie Ausschluss von Benutzerprofilen aus den Archiven. Weitere 50
Sicherheits-/Bedienungstests und 14 Untertests bestanden. Das unveränderte Release
hat außerdem den dokumentierten Volltest mit 470 bestandenen und zwei
übersprungenen Tests. Die oben beschriebenen Fehler wurden zusätzlich mit realen
Qt-Widgets beziehungsweise temporären Dateien reproduziert. Kein Hardware-Sync
wurde ausgeführt.

Reihenfolge:

1. Gemischte Reihenbestätigung, frühere Downloadorte, Auswahl und Dialogübersetzungen korrigieren und als Regressionstests aufnehmen.
2. Hardware-Abnahme dokumentieren, insbesondere echte Smart Playlists und unterbrochene Übertragungen.
3. GUI-Aufbau und Podcast-Zustandsschreibvorgänge weiter entlasten; Quelltext und EXE getrennt messen.
4. Eigene Versionskennung, Git/CI, Abhängigkeitsauflösung und Veröffentlichungspflichten fertigstellen.
5. Danach die verbleibenden Unterschiede zwischen Medienansichten und Mehrfach-Drag vereinheitlichen.

## Nachbearbeitung am 21. Oktober 2026

Häufige Hörstatusänderungen und abgeschlossene lokale Podcast-Wiedergaben
schreiben jetzt nur ihre Episoden in ein transaktionales SQLite-Journal. Der
vollständige RSS-Katalog bleibt unverändert. Ein späterer Feedstand kann neuere
Hörstände nicht überschreiben. Smart Playlists erkennen Änderungen am Journal;
Sicherung und Wiederherstellung unterstützen sowohl neue als auch ältere Backups.
Bei Schreibfehlern werden gespeicherte Modelle wieder in die Oberfläche geladen.

488 Tests und 14 Untertests bestanden, zwei Tests übersprungen. Native Klickpfade
bestanden. Der reproduzierbare Schreibvergleich mit 24.000 Testfolgen ergab im
letzten Durchlauf 1.002 ms für den vollständigen Katalog gegenüber 17 ms für
eine einzelne Journaländerung (Mediane von je drei Schreibvorgängen). Der erste
Journalzugriff benötigte 59 ms einschließlich Anlage. Die Messung beschreibt
nur die Speicherung, nicht die gesamte Bedienaktion oder einen Geräte-Sync.

Vollständige Feedänderungen speichern weiterhin synchron JSON. Der Themewechsel
wurde gemessen, aber in dieser Änderung nicht optimiert. Die Hardware-Abnahme
bleibt offen. Das aktuelle Release-Prüfmanifest enthält die gesonderten Ergebnisse
für EXE, Quelltext-/Paketabgleich und installierte Benutzerdaten.

## Nachbearbeitung 2026.10.21.1

Der vollständige PC-Katalog verwendet einen schnelleren JSON-Encoder und eine
schnellere Prüfung der bestehenden Datei. Format, atomare Sicherung und das
Hörstatus-Journal bleiben erhalten. Große alte Ganzzahlen sowie NaN-/Infinity-
Werte werden über den bisherigen Codec erhalten. Zusätzlich wird eine extern
ersetzte JSON-Datei mit falscher Katalogstruktur vor dem Ersetzen zurückgewiesen.
Bei einem lokalen Vergleich mit 24.000 Testfolgen sank die mediane vollständige
Speicherzeit von 1.616 auf 1.104 ms. Die Speicherung bleibt synchron.

Player, Titelleiste und Albumkarten wenden unveränderte Stylesheets nicht erneut
an. Ein Qt-Pixeltest prüft das erneute Zeichnen ohne zusätzliche StyleChange-
Ereignisse am Testpanel. Für den gesamten Themewechsel ist kein Geschwindigkeits-
vorteil nachgewiesen: Median im leeren Quelltextfenster 385 ms vorher, 429 ms
nachher. Auch eine kürzere EXE-Startzeit wird daraus nicht abgeleitet.

497 Tests und 14 Untertests bestanden, zwei Tests übersprungen. Native Klickpfade
bestanden; Light-/Dark-Darstellung und Player wurden anhand der erzeugten Bilder
kontrolliert. Der spätere EXE-/Paket- und Installationsabgleich wird im aktuellen
Release-Prüfmanifest festgehalten. Hardware-Abnahme und ein vollständig vom
GUI-Thread entkoppelter Katalogdienst bleiben offen.

## Designprüfung 26. Oktober 2026

Podcast-Inhaltsangaben passen sich jetzt an den tatsächlichen Textumbruch an.
Die alte Mindesthöhe des Textfeldes erzeugte unnötige Leerflächen. Lange Texte
bleiben auf 220px begrenzt und scrollbar; die Berechnung folgt der Fensterbreite.

Der lokale Smart-Playlist-Editor hat einen gemeinsamen 16px-Außenrand und mehr
Platz für Regeln. Die erste verschachtelte Gruppe passt in die Standardgröße;
überbreite Gruppen sind jetzt auch horizontal scrollbar. Eine ungültig
geklammerte Stylesheet-Regel wurde korrigiert. Qt-Geometrietests prüfen beide
Sprachen, beide Darstellungen sowie viele und tief verschachtelte Regeln.

Redundante Hilfstexte in Musik, Playlists und der leeren Podcastansicht wurden
entfernt. Playlisttitel und Aktionen stehen in einer gemeinsamen Toolbar.
Namenssuche und RSS-Eingabe sind im Abonnementdialog direkt zusammen angeordnet;
Suchzustand und Fehler erscheinen nur einmal. RSS-Inhalte, Medienmetadaten und
Lösch-/Sync-Bestätigungen bleiben erhalten.

Die visuellen Prüfungen verwenden echte Widgets und eine temporäre Kopie des
vorhandenen Podcastkatalogs. Kein Gerät wird geöffnet. Die Ergebnisse von
Volltests, EXE-Prüfung und Installationsabgleich stehen im Release-Prüfmanifest.
Diese Änderungen belegen keine allgemeine Geschwindigkeitssteigerung.

## Abschlussprüfung 27. Oktober 2026

Der EXE-Selbsttest erwartete noch den entfernten Playlist-Hilfstext in der
Fußzeile. Er prüft jetzt den sichtbaren Leerzustand direkt. Seine Qt-Objekte
werden auch bei einer fehlgeschlagenen Assertion geordnet freigegeben. Zwei
separate Prozessprüfungen bestätigen Erfolg und absichtlich ausgelösten Fehler
mit den erwarteten Rückgabecodes, ohne den bisherigen zusätzlichen Qt-Absturz.

502 Tests und 14 Untertests bestanden; zwei Tests übersprungen. Native
Klickpfade und die Quelltextprüfung mit Ruff sind erfolgreich. Der spätere
EXE-/Paket- und Installationsabgleich wird im Release-Prüfmanifest festgehalten.
