"""Build and verify a compact Windows runtime; all build intermediates are temporary."""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main():
    if sys.platform != "win32":
        raise SystemExit("Build the Windows release on Windows.")
    subprocess.run([sys.executable, str(ROOT / "scripts/collect_licenses.py")], cwd=ROOT, check=True)
    with tempfile.TemporaryDirectory(prefix="podsync-release-build-") as folder:
        stage = Path(folder)
        spec = stage / "DeinTunes.spec"
        source = ROOT / "native/src/iopenpod"
        source_paths = [ROOT / "deintunes_native.py", *source.rglob("*.py"),
                        *(path for folder in ("assets", "themes") for path in (source / folder).rglob("*") if path.is_file())]
        source_hashes = {str(path.relative_to(ROOT)): hashlib.sha256(path.read_bytes()).hexdigest() for path in source_paths}
        spec.write_text(f'''
from pathlib import Path
from PyInstaller.utils.hooks import collect_dynamic_libs, collect_data_files, copy_metadata
from packaging.requirements import Requirement
root = Path({str(ROOT)!r})
source = root / 'native/src/iopenpod'
datas = [(str(source / name), 'iopenpod/' + name) for name in ('assets', 'themes', 'itunesdb_writer/wasm')]
datas += collect_data_files('tzdata')
for line in (root / 'native/requirements.txt').read_text().splitlines():
    if line.strip() and not line.startswith('#'):
        datas += copy_metadata(Requirement(line).name)
modules = ['iopenpod.' + '.'.join(path.relative_to(source).with_suffix('').parts) for path in source.rglob('*.py') if path.name != '__init__.py' and path.relative_to(source).as_posix() != 'device/dump.py']
a = Analysis([str(root / 'deintunes_native.py')], pathex=[str(root / 'native/src')],
    binaries=collect_dynamic_libs('wasmtime') + collect_dynamic_libs('libusb_package'),
    datas=datas, hiddenimports=modules + ['usb.backend.libusb1'],
    excludes=['pytest', 'ruff', 'pip', 'PyQt6.QtQml', 'PyQt6.QtQuick', 'PyQt6.QtDesigner', 'iopenpod.device.dump'], optimize=0)
pyz = PYZ(a.pure)
exe = EXE(pyz, a.scripts, [], exclude_binaries=True, name='DeinTunes', console=False,
    icon=str(source / 'assets/icons/icon.ico'), upx=False)
coll = COLLECT(exe, a.binaries, a.datas, name='DeinTunes', upx=False)
''', encoding="utf-8")
        env = dict(os.environ, PODSYNC_NATIVE_DATA_DIR=str(stage / "build-profile"), PYINSTALLER_CONFIG_DIR=str(stage / "pyinstaller-cache"))
        log_path = ROOT / "native/qa/desktop-build.log"
        log_path.parent.mkdir(exist_ok=True)
        with log_path.open("w", encoding="utf-8") as log:
            subprocess.run([sys.executable, "-m", "PyInstaller", "--noconfirm", "--workpath", str(stage / "work"), "--distpath", str(stage / "dist"), str(spec)], env=env, cwd=ROOT, stdout=log, stderr=subprocess.STDOUT, check=True)
        bundle = stage / "dist/DeinTunes"
        if any(hashlib.sha256((ROOT / name).read_bytes()).hexdigest() != digest for name, digest in source_hashes.items()):
            raise RuntimeError("Source changed while building; rebuild to avoid shipping a mixed revision.")
        for name in ("Installieren.bat", "Start-DeinTunes.bat", "Start-DeinTunes.vbs", "Start-PodSync.bat", "Start-PodSync.vbs", "README.md", "NATIVE-MIGRATION.md", "GITHUB.md", "CONTRIBUTING.md", "native/LICENSE-iOpenPod", "native/local-library.md", "native/performance.md", "native/sync-settings.md", "native/upstream-review.md", "scripts/setup_windows.ps1", "scripts/start_windows.ps1", "scripts/windows_common.ps1"):
            target = bundle / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / name, target)
        for name in ("LICENSE", "THIRD_PARTY.md"):
            shutil.copy2(ROOT / name, bundle / name)
        for name in ("LICENSE.txt", "LICENSE"):
            license_path = Path(sys.base_prefix) / name
            if license_path.is_file():
                shutil.copy2(license_path, bundle / "LICENSE-Python.txt")
                break
        report = stage / "bundle-check.json"
        try:
            run = subprocess.run([str(bundle / "DeinTunes.exe"), "--self-test", str(report)], cwd=bundle, timeout=120, check=False)
        except subprocess.TimeoutExpired:
            trace = report.with_suffix(".trace.log")
            if trace.is_file():
                print(trace.read_text(encoding="utf-8", errors="replace"), flush=True)
            raise
        details = json.loads(report.read_text(encoding="utf-8")) if report.exists() else {}
        if run.returncode or not details.get("ok"):
            trace = report.with_suffix(".trace.log")
            if trace.is_file():
                print(trace.read_text(encoding="utf-8", errors="replace"), flush=True)
            raise RuntimeError(f"Frozen runtime failed validation (exit {run.returncode:#x}): {details}")
        # Also exercise the shipped PowerShell launcher with spaces in its path.
        subprocess.run(["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(bundle / "scripts/start_windows.ps1"), "-CheckOnly"], cwd=bundle, timeout=60, check=True)
        files = [path for path in bundle.rglob("*") if path.is_file() and "runtime" not in path.relative_to(bundle).parts]
        total = sum(path.stat().st_size for path in files)
        destination = ROOT / "release/DeinTunes-desktop-windows.zip"
        destination.parent.mkdir(exist_ok=True)
        with zipfile.ZipFile(destination, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
            for path in sorted(files):
                archive.write(path, path.relative_to(bundle))
        with zipfile.ZipFile(destination) as archive:
            assert archive.testzip() is None
        destination.with_suffix(".zip.sha256").write_text(f"{hashlib.sha256(destination.read_bytes()).hexdigest()}  {destination.name}\n")
        details.update(installed_bytes=total, zip_bytes=destination.stat().st_size, files=len(files), source_sha256=source_hashes)
        (ROOT / "native/qa/desktop-build.json").write_text(json.dumps(details, indent=2), encoding="utf-8")
        print(f"Verified desktop runtime: {total / 1024**2:.1f} MiB installed; {destination.stat().st_size / 1024**2:.1f} MiB ZIP; {len(files)} files.")


if __name__ == "__main__":
    main()
