"""Set up a private pinned Qt/MinGW SDK; no system installation or PATH changes."""

import argparse
import hashlib
import json
import shutil
import subprocess
import time
from pathlib import Path, PurePosixPath

ROOT = Path(__file__).resolve().parent.parent
CACHE = ROOT / "cpp/.cache/qt-sdk"


def verified(path, archive):
    if not path.is_file() or path.stat().st_size != archive["size"]:
        return False
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest() == archive["sha256"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--download", action="store_true", help="Download and extract missing verified archives")
    args = parser.parse_args()
    manifest = json.loads((ROOT / "cpp/qt-sdk-manifest.json").read_text(encoding="utf-8"))
    sdk = CACHE / "sdk"
    qt = sdk / manifest["qt_version"] / "mingw_64"
    compiler = sdk / "Tools/mingw1310_64/bin/g++.exe"
    if not args.download:
        if not compiler.is_file() or not (qt / "lib/cmake/Qt6/Qt6Config.cmake").is_file() or not (qt / "translations/catalogs.json").is_file():
            raise SystemExit("Private Qt SDK is missing; run scripts/setup_cpp_qt.py --download")
        print(json.dumps({"qt": str(qt), "compiler": str(compiler)}))
        return
    import requests

    CACHE.mkdir(parents=True, exist_ok=True)
    sdk.mkdir(exist_ok=True)
    for archive in manifest["archives"]:
        target = CACHE / archive["name"]
        temporary = target.with_suffix(".part")
        if verified(temporary, archive):
            temporary.replace(target)
        if not verified(target, archive):
            temporary = target.with_suffix(".part")
            digest, count, last = hashlib.sha1(), 0, time.monotonic()
            with requests.get(archive["url"], stream=True, timeout=(15, 60)) as response:
                response.raise_for_status()
                with temporary.open("wb") as output:
                    for chunk in response.iter_content(1024 * 1024):
                        output.write(chunk)
                        digest.update(chunk)
                        count += len(chunk)
                        if count > archive["size"]:
                            raise ValueError("Qt archive exceeds pinned size")
                        if time.monotonic() - last > 5:
                            print(f'{archive["name"]}: {count}/{archive["size"]} bytes', flush=True)
                            last = time.monotonic()
            if count != archive["size"] or digest.hexdigest() != archive["sha1"]:
                raise ValueError("Qt archive differs from pinned publisher checksum")
            if not verified(temporary, archive):
                raise ValueError("Qt archive differs from pinned SHA-256")
            temporary.replace(target)
        listing = subprocess.run(["tar.exe", "-tf", str(target)], capture_output=True, text=True, encoding="utf-8", check=True).stdout.splitlines()
        prefix = PurePosixPath(archive["prefix"])
        for name in listing:
            path = PurePosixPath(name.replace("\\", "/"))
            if path.is_absolute() or ".." in path.parts or ":" in name or not path.is_relative_to(prefix):
                # Some archives list the ancestor directories themselves.
                if path in prefix.parents and not path.is_absolute() and ":" not in name:
                    continue
                raise ValueError(f"Unexpected Qt archive path: {name}")
        print(f'Extracting verified {archive["name"]}', flush=True)
        destination = (sdk / archive["destination"]).resolve()
        if not destination.is_relative_to(sdk.resolve()):
            raise ValueError("Qt extraction destination is outside the private SDK")
        destination.mkdir(parents=True, exist_ok=True)
        subprocess.run(["tar.exe", "-xf", str(target), "-C", str(destination)], check=True)
    (qt / "bin/qt.conf").write_text("[Paths]\nPrefix=..\n", encoding="utf-8")
    for name in ("libstdc++-6.dll", "libgcc_s_seh-1.dll", "libwinpthread-1.dll"):
        shutil.copy2(compiler.parent / name, qt / "bin" / name)
    if not compiler.is_file() or not (qt / "lib/cmake/Qt6/Qt6Config.cmake").is_file():
        raise ValueError("Qt extraction did not produce the pinned SDK layout")
    print(json.dumps({"qt": str(qt), "compiler": str(compiler)}))


if __name__ == "__main__":
    main()
