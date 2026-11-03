"""Inspect Git publication candidates without staging or uploading anything.

This structural check detects user data, oversized files and personal home
paths. It is not a complete credential scanner; review the staged diff too.
"""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
PRIVATE_ROOTS = {".venv", "runtime", "cache", "release", "_internal", ".codex", ".agents", ".aws"}
HOME_PATH = re.compile(r"(?:[A-Za-z]:[\\/]+Users[\\/]+[^\\/\s\"']+|/(?:home|Users)/[^/\s\"']+)")
TEXT_SUFFIXES = {".py", ".md", ".txt", ".json", ".ps1", ".bat", ".vbs", ".yml", ".yaml"}


def candidates(root):
    # Before the first git init, a disposable Git directory lets Git itself
    # interpret .gitignore accurately. Nothing is written into the project.
    with tempfile.TemporaryDirectory(prefix="podsync-publication-") as folder:
        if (root / ".git").exists():
            command = ["git", "-C", str(root)]
        else:
            subprocess.run(["git", "init", "--quiet", folder], check=True, capture_output=True)
            command = ["git", "--git-dir", str(Path(folder) / ".git"), "--work-tree", str(root)]
        result = subprocess.run(command + ["ls-files", "--cached", "--others", "--exclude-standard", "-z"], check=True, capture_output=True)
        return sorted(set(name.decode("utf-8") for name in result.stdout.split(b"\0") if name))


def inspect(root, names):
    problems, total = [], 0
    for name in names:
        path = root / name
        parts = Path(name).parts
        if parts[0] in PRIVATE_ROOTS or "__pycache__" in parts or parts[:2] == ("native", "qa"):
            problems.append(f"Lokaler Zustand/Paket im Git-Dateisatz: {name}")
            continue
        if path.is_symlink() or not path.resolve().is_relative_to(root.resolve()):
            problems.append(f"Verknüpfung oder Pfad außerhalb des Projekts: {name}")
            continue
        if not path.is_file():
            continue  # Git may still list a tracked file deleted in the worktree.
        if path.name.startswith(".env") or path.suffix.lower() in {".db", ".sqlite", ".sqlite3", ".mp3", ".m4a", ".mp4", ".pem", ".key"} or path.name.endswith((".db-wal", ".db-shm")):
            problems.append(f"Mögliche Nutzerdatei/Zugangsdaten: {name}")
        size = path.stat().st_size
        total += size
        if size > 50 * 1024 * 1024:
            problems.append(f"Große Git-Datei ({size / 1048576:.1f} MiB): {name}")
        if path.suffix.lower() in TEXT_SUFFIXES:
            text = path.read_text(encoding="utf-8-sig", errors="replace")
            if HOME_PATH.search(text):
                problems.append(f"Persönlicher Benutzerpfad: {name}")
    if not (root / "LICENSE").is_file():
        problems.append("LICENSE fehlt (Projektlizenz und separate Komponentenhinweise erforderlich).")
    return problems, total


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.parse_args()
    names = candidates(ROOT)
    problems, total = inspect(ROOT, names)
    print(f"Git-Dateisatz: {len(names)} Dateien, {total / 1048576:.1f} MiB")
    for problem in problems:
        print(f"PRÜFEN: {problem}")
    if not problems:
        print("Strukturprüfung erfolgreich. Vor dem Push den vorgemerkten Diff prüfen.")
    return int(bool(problems))


if __name__ == "__main__":
    raise SystemExit(main())
