# DeinTunes auf GitHub veröffentlichen

Stand: 7. November 2026. Der C++-Desktop ist die aktive Anwendung; die alte
Python-/Qt-App wurde aus dem Repository entfernt. `native/src/iopenpod` bleibt
als Python-Referenz (Parity-Orakel) für den C++-Build erhalten. Es wurde nichts
hochgeladen und kein GitHub-Remote angelegt. Die C++-Pipeline prüft Generatoren,
CTest, Parity-Programme und das eigenständige Deployment.

## Was gehört wohin?

| Ort | Inhalt |
| --- | --- |
| Git-Repository | `native/src`, `cpp`, `scripts` (C++-Generatoren/Prüfungen), Anforderungen, Dokumentation, Ressourcen und Lizenzhinweise |
| GitHub Releases | Geprüfte C++-Windows-App aus `cpp/build-Qt-Release/app` und deren SHA-256-Datei |
| Nur lokal | `.venv`, `runtime`, `cpp/build-*`, `cpp/.cache`, Datenbanken, heruntergeladene Medien, QA-Ausgaben und persönliche Rückfallsicherungen |

Die `.gitignore` schließt diese lokalen Ordner aus. `release` bleibt auf dem PC
erhalten und wird nicht ins Git-Repository aufgenommen. Die früheren
Programmsicherungen sind keine öffentlichen Release-Pakete.

GitHub warnt bei Git-Dateien über 50 MiB und blockiert Dateien über 100 MiB.
Programm-ZIPs werden daher als Release-Anhänge verteilt.
[GitHub: große Dateien](https://docs.github.com/en/repositories/working-with-files/managing-large-files/about-large-files-on-github)

## Vor dem öffentlichen Start

- `LICENSE` und [Komponentenhinweise](THIRD_PARTY.md) mit veröffentlichen.
  Die ursprüngliche MIT-Lizenz bleibt in `native/LICENSE-iOpenPod` erhalten.
  Mutagen-Referenztests und das mitgelieferte Qt unterliegen eigenen Lizenzen;
  Lizenzhinweise und erforderlichen korrespondierenden Quelltext für das
  Gesamtpaket bereitstellen. Die eigene MIT-Lizenz ersetzt diese Pflichten nicht.
- Autor und Grundlage sind im README genannt.
  Mitgelieferte C++-Komponentenhinweise liegen unter `cpp/resources/licenses`.
- Hardware-Abnahme an einem echten iPod durchführen. Ein getestetes Modell samt
  Firmware und Einschränkungen in den Release-Notizen nennen. Die bisherigen
  automatischen Tests ersetzen diese Abnahme nicht.
- Neue Versionsnummer vergeben. Windows-Paket und Quelltext-Paket aus demselben
  geprüften Commit erzeugen; vorhandene lokale ZIPs vor einer Veröffentlichung
  diesem Stand ausdrücklich zuordnen.
- Zwei aussagekräftige Screenshots mit echten, freigegebenen Inhalten ergänzen.
  Keine persönlichen Dateipfade, Gerätekennungen oder Bibliotheksdaten veröffentlichen.

## Quelltext hochladen

Git für Windows ist auf diesem Rechner vorhanden. GitHub Desktop ist eine
Alternative für die Bedienung mit der Maus. Zunächst ein **privates** Repository
namens beispielsweise `DeinTunes` auf GitHub erstellen, ohne automatisch erzeugte
README-, Lizenz- oder gitignore-Datei.

Im Projektordner in PowerShell:

```powershell
.venv\Scripts\python.exe scripts/check_publication.py
git init -b main
git add .
git status --short
git diff --cached --stat
git diff --cached
git commit -m "Initial DeinTunes desktop source"
git remote add origin https://github.com/DEIN-ACCOUNT/DeinTunes.git
git push -u origin main
```

`DEIN-ACCOUNT` ersetzen und mit dem eigenen GitHub-Konto anmelden. Der
Veröffentlichungscheck prüft die Projektstruktur und das Vorhandensein der Lizenz.
Er erstellt keine Commits, verändert keine Projektdateien und lädt nichts hoch.
Er prüft Dateistruktur, Größen und persönliche Benutzerpfade; den vorgemerkten
Diff zusätzlich auf Zugangsdaten und unerwünschte Inhalte prüfen.

Nach Prüfung der Komponentenpflichten und Abnahme kann das Repository öffentlich werden.
[GitHub: vorhandenen Quelltext hinzufügen](https://docs.github.com/en/migrations/importing-source-code/using-the-command-line-to-import-source-code/adding-locally-hosted-code-to-github)

## Windows-Version anbieten

Nach Tests und mit festgelegter Lizenz aus dem freigegebenen Stand bauen:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build_cpp_desktop.ps1 -Deploy
```

Dieser Befehl ersetzt die lokale aktuelle App unter `cpp/build-Qt-Release/app`;
alte freigegebene Versionen vorher getrennt aufbewahren. Auf GitHub unter **Releases → Draft a new
release** einen Versions-Tag für genau diesen Commit wählen und anhängen:

- `DeinTunes-desktop-windows.zip` und `.sha256`

Die Notizen nennen Windows-Version, getestete iPods, manuelle Standardverwaltung
und bekannte Grenzen. Erst den Entwurf prüfen, dann veröffentlichen.
[GitHub: Releases verwalten](https://docs.github.com/en/repositories/releasing-projects-on-github/managing-releases-in-a-repository)

## Entwicklung und Beiträge

Die lokale Einrichtung und Prüfungen stehen in [CONTRIBUTING.md](CONTRIBUTING.md).
Für den ersten öffentlichen Stand sind außerdem automatische C++-Prüfungen
auf GitHub und eine kleine Liste getesteter Gerätemodelle sinnvoll. Ein
automatischer Release-Upload sollte erst folgen, wenn Build und Geräte-Abnahme
für einen konkreten Stand bestätigt sind.
