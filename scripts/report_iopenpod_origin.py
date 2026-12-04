"""List the tracked reference files and compare them with the pinned iOpenPod manifest."""
import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
REFERENCE = ROOT / "native/src/iopenpod"


def matches_original(path, expected):
    data = path.read_bytes()
    if sha256(data).hexdigest() == expected:
        return True
    # The manifest hashes checkout bytes. Accept either Git line ending for
    # its text formats, but always compare fonts, icons and other binaries raw.
    if path.suffix not in {".py", ".md", ".svg", ".rules", ".json"}:
        return False
    lf = data.replace(b"\r\n", b"\n")
    return any(sha256(content).hexdigest() == expected for content in (lf, lf.replace(b"\n", b"\r\n")))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--files", action="store_true", help="Show the status of each relative path")
    args = parser.parse_args()
    manifest = json.loads((ROOT / "native/upstream-manifest.json").read_text(encoding="utf-8"))
    original = manifest["files"]
    output = subprocess.check_output(["git", "ls-files", "-z", "--", "."], cwd=REFERENCE)
    names = {name.decode("utf-8") for name in output.split(b"\0") if name}
    present = {name for name in names if (REFERENCE / name).is_file()}
    counts = Counter()
    for name in sorted(present | original.keys()):
        if name not in present:
            status = "entfernt"
        elif name not in original:
            status = "zusätzlich"
        elif matches_original(REFERENCE / name, original[name]):
            status = "übereinstimmend"
        else:
            status = "geändert"
        counts[status] += 1
        if args.files:
            print(f"{status}\t{name}")
    print(f"iOpenPod {manifest['version']} ({manifest['commit']})")
    print(f"{len(original)} Pfade im Manifest, {len(present)} Dateien im Referenzbaum")
    for status in ("übereinstimmend", "geändert", "entfernt", "zusätzlich"):
        print(f"{counts[status]:4} {status}")


if __name__ == "__main__":
    main()
