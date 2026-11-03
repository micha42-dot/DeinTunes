"""Audit a local release and preserve a read-only runtime fingerprint across updates."""
import argparse
import hashlib
import json
import re
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def runtime_hashes(runtime):
    root = runtime.resolve(strict=True)
    result = {}
    for path in root.rglob("*"):
        if not path.is_file():
            continue
        if not path.resolve().is_relative_to(root):
            raise ValueError("Runtime fingerprint does not follow files outside its root.")
        result[path.relative_to(root).as_posix()] = hashlib.sha256(path.read_bytes()).hexdigest()
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("snapshot", "verify"))
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--snapshot", type=Path, required=True)
    parser.add_argument("--test-report", type=Path)
    args = parser.parse_args()
    hashes = runtime_hashes(args.runtime)
    if args.mode == "snapshot":
        args.snapshot.parent.mkdir(parents=True, exist_ok=True)
        args.snapshot.write_text(json.dumps(hashes), encoding="utf-8")
        print(f"Runtime fingerprint: {len(hashes)} files")
        return
    if hashes != json.loads(args.snapshot.read_text(encoding="utf-8")):
        raise ValueError("Installed runtime changed during update.")
    build = json.loads((ROOT / "native/qa/desktop-build.json").read_text(encoding="utf-8"))
    sys.path.insert(0, str(ROOT / "native/src"))
    from iopenpod.infrastructure.version import get_version
    if not build["ok"] or build.get("application_version") != get_version():
        raise ValueError("Frozen release self-test or version mismatch.")
    manifest = {"version": get_version(), "runtime_files_unchanged": len(hashes), "frozen_check": build,
                "hardware_sync_tested": False, "packages": {}}
    if args.test_report:
        summary = args.test_report.read_text(encoding="utf-8", errors="replace").strip().splitlines()[-1]
        match = re.search(r"(\d+) passed", summary)
        if not match or re.search(r"\d+ (failed|error)", summary):
            raise ValueError("Test report does not show a successful complete run.")
        manifest["tests_passed"] = int(match[1])
        for field, word in (("tests_skipped", "skipped"), ("subtests_passed", "subtests passed")):
            match = re.search(rf"(\d+) {word}", summary)
            manifest[field] = int(match[1]) if match else 0
    for name in ("DeinTunes-native.zip", "DeinTunes-desktop-windows.zip"):
        package = ROOT / "release" / name
        digest = hashlib.sha256(package.read_bytes()).hexdigest()
        if package.with_suffix(".zip.sha256").read_text().split()[0] != digest:
            raise ValueError(f"Package checksum mismatch: {name}")
        with zipfile.ZipFile(package) as archive:
            if archive.testzip() is not None:
                raise ValueError(f"Archive integrity failure: {name}")
            if name == "DeinTunes-native.zip":
                for filename, expected in build["source_sha256"].items():
                    if hashlib.sha256((ROOT / filename).read_bytes()).hexdigest() != expected or hashlib.sha256(archive.read(filename.replace("\\", "/"))).hexdigest() != expected:
                        raise ValueError(f"Source/binary revision mismatch: {filename}")
        manifest["packages"][name] = {"bytes": package.stat().st_size, "sha256": digest}
    (ROOT / "release/release-manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print(f"Release {get_version()} verified; source/binary hashes match; {len(hashes)} runtime files unchanged")


if __name__ == "__main__":
    main()
