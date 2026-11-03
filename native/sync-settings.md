# Sync-Einstellungen je iPod

Unter **iPod → Sync-Einstellungen und Vorschau** oder in der rechten Seitenleiste:

- **Manuell** ist für jedes neue Gerät der Standard. Medien ausdrücklich auswählen
  oder hineinziehen. Einzelne Audiodateien und Podcastfolgen starten beim
  Hineinziehen direkt die echte Übertragung, ohne zusätzliche Sync-Bestätigung.
  Downloads und Kopiervorgänge zeigen ihren tatsächlichen Fortschritt.
  Ein manueller Import übernimmt keine Löschungen aus einem
  Vergleich mit der gesamten PC-Mediathek und keine Podcast-Aufräumregeln.
- **Lokale Mediathek spiegeln** gleicht die Musikordner bzw. die lokal geladenen
  Podcastfolgen mit der jeweiligen Gerätekategorie ab. Auch manuell hinzugefügte
  Geräteinhalte, die lokal fehlen, erscheinen als Löschvorschläge.
- **Nur Neuzugänge dieser Sitzung** ergänzt neu hinzugekommene Dateien; es ersetzt
  und entfernt keine vorhandenen Inhalte. Eine Sitzung endet mit dem Programm.
  Bereits konfigurierte Quellen werden beim Start erfasst, neu gewählte Ordner
  ab dem Speichern. Ein neu aktivierter gerätespezifischer Podcast-Cache wird beim
  Laden der Geräteeinstellungen erfasst. Änderungen an vorhandenen Dateien gelten
  nicht als Neuzugänge. Ein erneuter Sync überspringt bereits vorhandene Medien.
- **Podcast-Reihenregeln** ist ein zusätzlicher, ausdrücklich wählbarer Modus.
  Nur hier gelten Episodenanzahl, Reihenfolge, Alter und „Gehört → entfernen“ aus
  den Reiheneinstellungen. Letzteres ist für neue Reihen standardmäßig aus.
  Vorhandene gespeicherte Reihenregeln bleiben erhalten, sind jedoch ohne
  ausdrücklich aktivierten Regelmodus nicht Teil eines allgemeinen Syncs.

Musik und Podcasts werden unabhängig eingestellt. Hörbücher, Filme, Fotos und
Playlists bleiben manuell. Einstellungen werden transaktional in der lokalen
`sync-policies.sqlite3` anhand der Gerätekennung gespeichert, nicht anhand eines
wiederverwendbaren Laufwerksbuchstabens. Das Speichern startet keinen Sync.

**Speichern und Vorschau** erstellt zunächst den tatsächlichen Änderungsplan.
Nach Auswahl der Aktionen folgt eine letzte Bestätigung mit Details; Löschungen
und Ersetzungen erfordern zusätzlich ein bewusst gesetztes Zustimmungsfeld.
Gerätewechsel oder eine geänderte Gerätedatenbank machen die Vorschau ungültig.
Fehlende/unlesbare Quellen führen zum Abbruch statt zu einer leeren Spiegelquelle.

Lokale Podcastdownloads werden nach Übertragung oder Geräte-Löschung nicht mehr
automatisch entfernt. Das Löschen lokaler Downloads bleibt eine separate manuelle
Aktion. Es gibt keinen automatischen Sync beim Anschließen oder Herunterladen.

Der Sofortweg ist auf rein additive Audio-Drops beschränkt. Er führt keine
anderen offenen Sync-Vorschläge mit aus. Ordner, Playlistimporte, Ersetzungen
und Löschungen bleiben in der Vorschau. Eine ausdrücklich konfigurierte
Rückfrage zum Backup sowie Rückfragen bei Platzmangel bleiben erhalten.
Die normale automatische Sicherung läuft auch vor einem direkten Drop.

## Prüfung

17 zusätzliche Regressionstests prüfen die Modi, SQLite-Persistenz je Gerät,
reale Dateiinventare, lokale Podcastpläne, Geräte-/Datenbankwechsel und das
Ausbleiben impliziter Podcastregeln im manuellen Sync. Zusammen mit den bisherigen
nativen Tests und acht Sofortimport-Prüfungen: 34 bestanden. Die Sofortimport-
Tests prüfen insbesondere die Trennung von offenen Syncs, Löschschutz,
Gerätewechsel und die erneute Prüfung vor dem Start des Schreib-Workers.
Qt prüft zusätzlich Modusauswahl, Abbruch,
Vorschau-Anforderung und geräteabhängige Verfügbarkeit. Die Änderung wurde ohne
angeschlossenen iPod geprüft; ein Hardwaretest bleibt erforderlich.
