"""Verify the deployed C++ app and its SQLite driver without SDK/Python PATH entries."""

import argparse
import json
import os
import shutil
import subprocess
import tempfile
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    args = parser.parse_args()
    build = args.build_dir.resolve(strict=True)
    app = (build / "app").resolve(strict=True)
    if ROOT not in build.parents or app.parent != build or (build / "app").is_symlink():
        raise ValueError("Runtime check must stay in the project build directory")
    if os.name != "nt":
        raise ValueError("This deployment check targets Windows")
    executable = app / "DeinTunes.exe"
    probe_source = build / "host-index-tests.exe"
    if not executable.is_file() or not probe_source.is_file():
        raise ValueError("Build and deploy the C++ preview and tests first")
    temporary = Path(tempfile.mkdtemp(prefix="runtime-check-", dir=build)).resolve()
    if temporary.parent != build or temporary.is_symlink():
        raise ValueError("Unexpected runtime check directory")
    probe = app / (".deintunes-runtime-check-" + uuid.uuid4().hex + ".exe")
    env = {key: value for key, value in os.environ.items() if not key.upper().startswith(("QT_", "QML_", "PYTHON"))}
    env.update(PATH=str(Path(os.environ["SystemRoot"]) / "System32"), TEMP=str(temporary), TMP=str(temporary))
    try:
        # A private test executable exercises the same bundled Qt Sql driver.
        # It is removed again and never becomes part of the distributed app.
        with probe.open("xb") as destination, probe_source.open("rb") as source:
            shutil.copyfileobj(source, destination)
        for binary, arguments in ((probe, []), (executable, ["--version"])):
            process = subprocess.run([str(binary), *arguments], cwd=app, env=env, capture_output=True,
                                     text=True, encoding="utf-8", timeout=30, check=False,
                                     creationflags=subprocess.CREATE_NO_WINDOW)
            if process.returncode or process.stderr:
                raise RuntimeError(f"Standalone {binary.name} failed: {process.returncode}: {process.stderr}")
            if binary == executable and not process.stdout.startswith("DeinTunes "):
                raise RuntimeError("Standalone app did not report its version")
        print(json.dumps({"ok": True, "system32_only_path": True, "sqlite_driver": True, "version": process.stdout.strip()}))
    finally:
        probe.unlink(missing_ok=True)
        # Test-created files are cleaned by the native fixture, not recursively.
        temporary.rmdir()


if __name__ == "__main__":
    main()
