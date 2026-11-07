"""Package the native source and installer; exclude dependencies and user data."""
import hashlib
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main():
    files = [ROOT / name for name in (
        "deintunes_native.py", "podsync_native.py", "Installieren.bat", "Start-DeinTunes.bat", "Start-DeinTunes.vbs", "Start-PodSync.bat", "Start-PodSync.vbs",
        "README.md", "NATIVE-MIGRATION.md", "GITHUB.md", "CONTRIBUTING.md", "THIRD_PARTY.md", "LICENSE", ".gitignore", ".gitattributes", ".github/workflows/windows-tests.yml", "scripts/setup_windows.ps1",
        "scripts/start_windows.ps1", "scripts/windows_common.ps1",
        "scripts/install_native.py", "scripts/check_native_ui.py",
        "scripts/package_native.py", "scripts/check_native_menus.py", "native/requirements.txt",
        "scripts/check_windows_controls.py",
        "scripts/update_desktop.py", "native/requirements-dev.txt", "native/constraints-windows-py312.txt",
        "scripts/check_publication.py", "scripts/check_release.py",
        "native/LICENSE-iOpenPod", "native/upstream-manifest.json",
        "native/upstream-review.md", "native/ruff.toml", "native/upstream-pyproject.toml", "scripts/check_upstream.py",
        "native/sync-settings.md",
        "native/performance.md", "scripts/profile_native_ui.py", "scripts/profile_podcast_state.py",
        "native/local-library.md", "scripts/check_local_podcasts_online.py", "scripts/build_desktop.py", "scripts/collect_licenses.py",
        "cpp/CMakeLists.txt", "cpp/README.md", "cpp/DESKTOP-PLAN.md", "cpp/requirements-build.txt", "cpp/migration-inventory.json",
        "scripts/build_cpp.ps1", "scripts/inventory_cpp_migration.py", "scripts/generate_cpp_fields.py", ".github/workflows/cpp-core.yml",
        "scripts/generate_cpp_timezones.py", "cpp/timezone-manifest.json", "scripts/generate_cpp_hash58.py",
        "scripts/generate_cpp_unicode.py", "cpp/unicode-manifest.json",
        "scripts/generate_cpp_hash72.py",
        "scripts/vendor_cpp_zlib.py",
        "scripts/check_cpp_reference.py",
        "scripts/generate_cpp_authoring.py",
        "scripts/generate_cpp_ithmb_formats.py",
        "Start-DeinTunes-CPP.vbs", "scripts/setup_cpp_qt.py", "scripts/build_cpp_desktop.ps1", "scripts/check_cpp_desktop_runtime.py",
        "cpp/qt-sdk-manifest.json", "cpp/requirements-desktop.txt", ".github/workflows/cpp-desktop.yml",
    )]
    for directory in ("native/src", "native/tests", "cpp/include", "cpp/src", "cpp/desktop", "cpp/docs", "cpp/tests", "cpp/resources", "cpp/vendor"):
        files.extend(p for p in (ROOT / directory).rglob("*")
                     if p.is_file() and "__pycache__" not in p.parts and p.suffix != ".pyc")
    missing = [str(p) for p in files if not p.is_file()]
    if missing:
        raise SystemExit(f"Missing package inputs: {missing}")
    target = ROOT / "release/DeinTunes-native.zip"
    target.parent.mkdir(exist_ok=True)
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for path in sorted(files):
            archive.write(path, path.relative_to(ROOT))
    with zipfile.ZipFile(target) as archive:
        assert archive.testzip() is None
        assert not any(name.startswith(("out/", "node_modules/", "runtime/", "cache/", ".venv/"))
                       for name in archive.namelist())
    digest = hashlib.sha256(target.read_bytes()).hexdigest()
    target.with_suffix(".zip.sha256").write_text(f"{digest}  {target.name}\n")
    print(f"{target}: {target.stat().st_size / 1024 / 1024:.1f} MiB; {len(files)} files")


if __name__ == "__main__":
    main()
