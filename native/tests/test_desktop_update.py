"""Real filesystem update/rollback checks, confined to temporary installations."""
import hashlib
import importlib.util
import os
import shutil
import subprocess
import zipfile
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("desktop_update", ROOT / "scripts/update_desktop.py")
updater = importlib.util.module_from_spec(spec)
spec.loader.exec_module(updater)


def installation(tmp_path):
    target = tmp_path / "Existing install"
    target.mkdir()
    (target / "PodSync.exe").write_bytes(b"previous executable")
    (target / "README.md").write_bytes(b"previous documentation")
    (target / "runtime/native-state").mkdir(parents=True)
    (target / "runtime/native-state/library.db").write_bytes(b"user library")
    return target


def release(tmp_path, extra=None):
    archive = tmp_path / "release.zip"
    with zipfile.ZipFile(archive, "w") as bundle:
        for name, data in {"DeinTunes.exe": b"new executable", "README.md": b"new documentation", **(extra or {})}.items():
            bundle.writestr(name, data)
    archive.with_suffix(".zip.sha256").write_text(hashlib.sha256(archive.read_bytes()).hexdigest())
    return archive


def contents(target):
    return {p.relative_to(target).as_posix(): p.read_bytes() for p in target.rglob("*") if p.is_file()}


@pytest.mark.skipif(__import__("sys").platform != "win32", reason="Windows process check")
def test_rename_update_preserves_library_and_backups(tmp_path):
    target = installation(tmp_path)
    archive = release(tmp_path)
    before = contents(target)
    preview = updater.update_installation(target, archive, tmp_path / "backups")
    assert preview["removed_program_files"] == ["PodSync.exe"]
    assert contents(target) == before
    result = updater.update_installation(target, archive, tmp_path / "backups", apply=True)
    assert not (target / "PodSync.exe").exists()
    assert (target / "DeinTunes.exe").read_bytes() == b"new executable"
    assert (target / "runtime/native-state/library.db").read_bytes() == b"user library"
    with zipfile.ZipFile(result["backup"]) as backup:
        assert backup.read("PodSync.exe") == before["PodSync.exe"]
        assert backup.read("README.md") == before["README.md"]
        assert not any(name.startswith("runtime/") for name in backup.namelist())
    assert updater.update_installation(target, archive, tmp_path / "backups")["changed_program_files"] == 0


@pytest.mark.skipif(__import__("sys").platform != "win32", reason="Windows process check")
def test_failed_update_restores_old_files_and_removes_new_files(tmp_path, monkeypatch):
    target = installation(tmp_path)
    archive = release(tmp_path)
    before = contents(target)
    write = updater.write_verified

    def fail_after_write(path, data):
        write(path, data)
        if path.name == "README.md":
            raise OSError("injected write failure")

    monkeypatch.setattr(updater, "write_verified", fail_after_write)
    with pytest.raises(OSError, match="injected"):
        updater.update_installation(target, archive, tmp_path / "backups", apply=True)
    assert contents(target) == before


@pytest.mark.parametrize("name", ["runtime/native-state/library.db", "scripts/../../escaped.txt"])
def test_release_cannot_write_user_data_or_escape(tmp_path, name):
    target = installation(tmp_path)
    before = contents(target)
    archive = release(tmp_path, {name: b"bad"})
    with pytest.raises(ValueError, match="Unsafe release path"):
        updater.update_installation(target, archive, tmp_path / "backups", apply=True)
    assert contents(target) == before


def test_modified_release_rejected_before_writes(tmp_path):
    target = installation(tmp_path)
    before = contents(target)
    archive = release(tmp_path)
    with archive.open("ab") as output:
        output.write(b"modified")
    with pytest.raises(ValueError, match="checksum"):
        updater.update_installation(target, archive, tmp_path / "backups", apply=True)
    assert contents(target) == before


@pytest.mark.skipif(__import__("sys").platform != "win32", reason="Windows process check")
def test_obsolete_assets_are_backed_up_and_only_program_files_removed(tmp_path):
    target = installation(tmp_path)
    name = "_internal/iopenpod/assets/glyphs/heart.svg"
    asset = target / name
    asset.parent.mkdir(parents=True)
    asset.write_bytes(b"old unused glyph")
    user_asset = target / "runtime/native-state/heart.svg"
    user_asset.write_bytes(b"personal file")
    archive = release(tmp_path)
    preview = updater.update_installation(target, archive, tmp_path / "backups")
    assert name in preview["removed_program_files"]
    assert asset.is_file()
    result = updater.update_installation(target, archive, tmp_path / "backups", apply=True)
    assert not asset.exists()
    assert user_asset.read_bytes() == b"personal file"
    with zipfile.ZipFile(result["backup"]) as backup:
        assert backup.read(name) == b"old unused glyph"


@pytest.mark.skipif(__import__("sys").platform != "win32", reason="Windows process check")
def test_resource_needed_by_release_is_kept_and_cleanup_rolls_back_on_error(tmp_path, monkeypatch):
    target = installation(tmp_path)
    needed = "_internal/iopenpod/assets/glyphs/check.svg"
    obsolete = "_internal/iopenpod/assets/glyphs/heart.svg"
    for name in (needed, obsolete):
        path = target / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"old program resource")
    archive = release(tmp_path, {needed: b"still needed by this release"})
    before = contents(target)
    unlink = Path.unlink

    def fail_removal(path, *args, **kwargs):
        if path == target / obsolete:
            raise OSError("injected cleanup failure")
        return unlink(path, *args, **kwargs)

    monkeypatch.setattr(Path, "unlink", fail_removal)
    with pytest.raises(OSError, match="injected cleanup"):
        updater.update_installation(target, archive, tmp_path / "backups", apply=True)
    assert contents(target) == before


def _run_same_named_program(path):
    """Start a real process named DeinTunes.exe; a copy of cmd.exe holds the handle."""
    shutil.copyfile(Path(os.environ["WINDIR"]) / "System32" / "cmd.exe", path)
    return subprocess.Popen([str(path), "/c", "ping -n 8 127.0.0.1 >nul"],
                            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)


@pytest.mark.skipif(__import__("sys").platform != "win32", reason="Windows process check")
def test_update_ignores_a_same_named_program_outside_the_installation(tmp_path):
    """The C++ preview is also called DeinTunes.exe; it must not block this update."""
    target = installation(tmp_path)
    archive = release(tmp_path)
    preview = tmp_path / "preview"
    preview.mkdir()
    process = _run_same_named_program(preview / "DeinTunes.exe")
    try:
        assert process.poll() is None
        result = updater.update_installation(target, archive, tmp_path / "backups", apply=True)
        assert result["changed_program_files"] == 2
        assert (target / "DeinTunes.exe").read_bytes() == b"new executable"
    finally:
        process.kill()
        process.wait()


@pytest.mark.skipif(__import__("sys").platform != "win32", reason="Windows process check")
def test_update_refuses_while_this_installation_runs(tmp_path):
    """A running program of the target installation still blocks every change."""
    target = installation(tmp_path)
    archive = release(tmp_path)
    process = _run_same_named_program(target / "DeinTunes.exe")
    try:
        assert process.poll() is None
        with pytest.raises(RuntimeError, match="installation is running"):
            updater.update_installation(target, archive, tmp_path / "backups", apply=True)
        assert not (tmp_path / "backups").exists()
        assert (target / "PodSync.exe").is_file()
    finally:
        process.kill()
        process.wait()

