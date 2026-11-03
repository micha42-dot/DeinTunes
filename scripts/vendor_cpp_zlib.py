"""Fetch/check a minimal, hash-pinned upstream zlib source subset. No binaries."""

import argparse
import hashlib
import io
import json
import tarfile
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TARGET = ROOT / "cpp/vendor/zlib"
URL = "https://zlib.net/zlib-1.3.2.tar.gz"
SHA256 = "bb329a0a2cd0274d05519d61c667c062e06990d72e125ee2dfa8de64f0119d16"
FILES = ("adler32.c", "compress.c", "crc32.c", "crc32.h", "deflate.c", "deflate.h", "infback.c", "inffast.c", "inffast.h", "inffixed.h", "inflate.c", "inflate.h", "inftrees.c", "inftrees.h", "trees.c", "trees.h", "uncompr.c", "zutil.c", "zutil.h", "zlib.h", "zconf.h", "gzguts.h", "LICENSE", "README")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fetch", action="store_true", help="Fetch the exact official archive and refresh its source subset")
    args = parser.parse_args()
    if args.fetch:
        with urllib.request.urlopen(URL, timeout=60) as response:
            archive = response.read(4 * 1024 * 1024)
        if hashlib.sha256(archive).hexdigest() != SHA256:
            raise SystemExit("Official zlib archive hash mismatch; no files changed")
        with tarfile.open(fileobj=io.BytesIO(archive), mode="r:gz") as bundle:
            payloads = {}
            for name in FILES:
                member = bundle.getmember(f"zlib-1.3.2/{name}")
                if not member.isfile() or member.size > 2 * 1024 * 1024:
                    raise SystemExit("Unexpected source archive member")
                payloads[name] = bundle.extractfile(member).read()
        TARGET.mkdir(parents=True, exist_ok=True)
        manifest = {"version": "1.3.2", "source": URL, "archive_sha256": SHA256, "files": {name: hashlib.sha256(data).hexdigest() for name, data in payloads.items()}}
        for name, data in payloads.items():
            (TARGET / name).write_bytes(data)
        (TARGET / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    manifest = json.loads((TARGET / "manifest.json").read_text())
    if manifest["archive_sha256"] != SHA256 or manifest["version"] != "1.3.2" or set(manifest["files"]) != set(FILES):
        raise SystemExit("Unexpected zlib source manifest")
    for name, expected in manifest["files"].items():
        if hashlib.sha256((TARGET / name).read_bytes()).hexdigest() != expected:
            raise SystemExit(f"Vendored zlib source changed: {name}")
    print(f"zlib 1.3.2: {len(FILES)} upstream source/license files verified")


if __name__ == "__main__":
    main()
