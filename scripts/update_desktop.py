"""Apply the verified release to an existing installation, preserving user data."""
import argparse
import hashlib
import json
import subprocess
import zipfile
from datetime import UTC, datetime
from pathlib import Path, PurePosixPath

ROOT = Path(__file__).resolve().parent.parent
ALLOWED = {"_internal", "native", "scripts", "DeinTunes.exe", "Installieren.bat",
           "Start-DeinTunes.bat", "Start-DeinTunes.vbs", "Start-PodSync.bat", "Start-PodSync.vbs",
           "README.md", "NATIVE-MIGRATION.md", "LICENSE-Python.txt", "GITHUB.md", "CONTRIBUTING.md",
           "LICENSE", "THIRD_PARTY.md"}

# Exact obsolete program resources only. Never enumerate or prune user folders.
OBSOLETE_PROGRAM_FILES = (
    "PodSync.exe",
    "_internal/iopenpod/assets/qtbase_de.qm",
    "_internal/iopenpod/assets/icons/chevron-down.svg",
    *(f"_internal/iopenpod/assets/glyphs/{name}.svg" for name in (
        "annotation-dots", "annotation-warning", "arrow-down", "arrow-left", "arrow-right",
        "chevron-left", "cloud", "floppy-disc", "spinner", "arrow-up", "box", "chart",
        "check", "clock", "code", "flag", "heart", "wifi",
    )),
)


def write_verified(target, data):
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
    if target.read_bytes() != data:
        raise OSError(f"Update verification failed: {target.name}")


def _this_installation_running(target):
    """Only processes whose executable is inside this installation block the update.

    A name check alone refused to update while any ``DeinTunes.exe`` ran - including the
    separate C++ preview under ``cpp/build-Qt-Release/app``, which this tool never
    touches. An unreadable path counts as this installation: a false "is running" is
    harmless, a false "not running" would replace a live program.
    """
    quoted = str(target).replace("'", "''")
    script = (
        f"$target = '{quoted}'\n"
        "$prefix = $target.TrimEnd('\\') + '\\'\n"
        "$blocking = @(Get-Process -Name PodSync,DeinTunes -ErrorAction SilentlyContinue | Where-Object {\n"
        "  $path = $null\n"
        "  try { $path = $_.Path } catch { $path = $null }\n"
        "  if (-not $path) { return $true }\n"
        "  return $path.Equals($target, [StringComparison]::OrdinalIgnoreCase) -or "
        "$path.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)\n"
        "})\n"
        "if ($blocking.Count -gt 0) { exit 1 }\n"
    )
    return subprocess.run(["powershell.exe", "-NoProfile", "-Command", script], check=False)


def update_installation(target, archive, backup_directory, *, apply=False):
    target = target.resolve()
    if target == ROOT or target.is_relative_to(ROOT) or ROOT.is_relative_to(target):
        raise ValueError("Installation must be separate from the development directory")
    if not any((target / name).is_file() for name in ("PodSync.exe", "DeinTunes.exe")):
        raise ValueError("No existing PodSync/DeinTunes installation at the selected path")
    expected = archive.with_suffix(".zip.sha256").read_text().split()[0]
    if hashlib.sha256(archive.read_bytes()).hexdigest() != expected:
        raise ValueError("Release checksum mismatch")
    changed = []
    with zipfile.ZipFile(archive) as bundle:
        if bundle.testzip() is not None:
            raise ValueError("Damaged release archive")
        if "DeinTunes.exe" not in bundle.namelist():
            raise ValueError("Release is missing DeinTunes.exe")
        seen = set()
        for item in bundle.infolist():
            name = item.filename.replace("\\", "/")
            parts = PurePosixPath(name).parts
            destination = (target / name).resolve()
            if (not parts or parts[0] not in ALLOWED or ".." in parts or ":" in name
                    or not destination.is_relative_to(target)
                    or destination.is_relative_to((target / "runtime").resolve())):
                raise ValueError(f"Unsafe release path: {name}")
            if item.is_dir():
                continue
            if destination in seen:
                raise ValueError(f"Duplicate release path: {name}")
            seen.add(destination)
            data = bundle.read(item)
            if not destination.is_file() or destination.read_bytes() != data:
                changed.append((name, destination, data))
    removed = []
    for name in OBSOLETE_PROGRAM_FILES:
        obsolete = target / name
        if obsolete.resolve() in seen:
            continue  # A release containing this resource still needs it.
        parent = target
        for part in PurePosixPath(name).parts:
            parent = parent / part
            if parent.is_symlink() or parent.is_junction():
                raise ValueError(f"Obsolete program resource is a link: {name}")
        resolved = obsolete.resolve()
        if not resolved.is_relative_to(target) or resolved.is_relative_to((target / "runtime").resolve()):
            raise ValueError(f"Unsafe obsolete program path: {name}")
        if obsolete.is_file():
            removed.append((name, obsolete))
    result = {"target": str(target), "changed_program_files": len(changed),
              "removed_program_files": [name for name, _ in removed], "user_data": "excluded"}
    if not apply or not (changed or removed):
        return result
    running = _this_installation_running(target)
    if running.returncode:
        raise RuntimeError("This PodSync/DeinTunes installation is running; no files changed")
    backup_directory.mkdir(parents=True, exist_ok=True)
    stamp = datetime.now(UTC).strftime("%Y%m%dT%H%M%S%fZ")
    backup_path = backup_directory / f"previous-installed-program-{stamp}.zip"
    original = {name: path.read_bytes() if path.is_file() else None
                for name, path in [(name, path) for name, path, _ in changed] + removed}
    with zipfile.ZipFile(backup_path, "x", zipfile.ZIP_DEFLATED) as backup:
        for name, data in original.items():
            if data is not None:
                backup.writestr(name, data)
    with zipfile.ZipFile(backup_path) as backup:
        if backup.testzip() is not None:
            raise OSError("Backup verification failed; no files changed")
    try:
        for _, path, data in changed:
            write_verified(path, data)
        for _, path in removed:
            path.unlink()
    except Exception:
        for name, data in original.items():
            path = target / name
            if data is None:
                path.unlink(missing_ok=True)
            else:
                path.write_bytes(data)
        raise
    result["backup"] = str(backup_path)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", required=True, type=Path, help="Existing PodSync/DeinTunes installation directory")
    parser.add_argument("--apply", action="store_true", help="Apply the update; default is a read-only preview")
    args = parser.parse_args()
    result = update_installation(args.target, ROOT / "release/DeinTunes-desktop-windows.zip", ROOT / "release", apply=args.apply)
    print(json.dumps(result))


if __name__ == "__main__":
    main()
