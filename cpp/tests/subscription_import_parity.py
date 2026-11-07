"""Compare the port's subscription import with the retained Python reference.

Both sides read the same files: a binary iTunes library (.itl, AES-ECB encrypted
and zlib compressed), an OPML export and an iTunes library XML. The fixtures are
built here with pycryptodome, so the crypto path is exercised end to end instead
of relying on a stored blob.
"""

import argparse
import json
import os
import plistlib
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))

KEY = b"BHUILuilfghuila3"


def feed_record(url, kind=0x131, encoding=2, little=True):
    """One "mhoh"/"hohm" feed record (subscription_import.py:149-159)."""
    endian = "<" if little else ">"
    text = url.encode("utf-8" if encoding == 2 else ("utf-16-le" if little else "utf-16-be"))
    record = bytearray(40)
    record[:4] = b"mhoh" if little else b"hohm"
    struct.pack_into(endian + "III", record, 4, 24, 40 + len(text), kind)
    struct.pack_into(endian + "II", record, 24, encoding, len(text))
    return bytes(record) + text


def atom_record(url, little=True):
    """The older podcast playlist record with a typed "url " atom (:160-171)."""
    endian = "<" if little else ">"
    text = url.encode("utf-8") + b"\x00"
    record = bytearray(36)
    record[:4] = b"mhoh" if little else b"hohm"
    struct.pack_into(endian + "III", record, 4, 24, 36 + len(text), 0x67)
    struct.pack_into(endian + "I", record, 16, 20 + len(text))
    record[20:24] = b" lru" if little else b"url "
    return bytes(record) + text


def itl_file(records, little=True, version="12.13.10.3", compress=True, header_little=False,
             truncated=False):
    """A whole library: header + AES-ECB encrypted, zlib compressed record body."""
    from Crypto.Cipher import AES

    endian = "<" if little else ">"
    head_endian = "<" if header_little else ">"
    body = (b"msdh" if little else b"hdsm") + struct.pack(endian + "I", 8) + b"".join(records)
    packed = zlib.compress(body) if compress else body
    major = int(version.split(".")[0]) if version[:1].isdigit() else 0
    encrypted = (min(len(packed), 102400) if major >= 10 else len(packed)) // 16 * 16
    stored = AES.new(KEY, AES.MODE_ECB).encrypt(packed[:encrypted]) + packed[encrypted:]
    header = bytearray(144)
    header[:4] = b"mfdh" if header_little else b"hdfm"
    struct.pack_into(head_endian + "II", header, 4, len(header), len(header) + len(stored))
    header[16] = len(version)
    header[17:17 + len(version)] = version.encode("ascii")
    data = bytes(header) + stored
    return data[:-1] if truncated else data


def main():
    from iopenpod.podcasts.subscription_import import read_subscriptions

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()

    # Only valid addresses: the reference raises on an invalid feed address where the
    # port drops it (that documented difference is covered by
    # subscription_import_test.cpp:opml_is_read), so this comparison stays about the
    # file formats.
    xml = plistlib.dumps({"Tracks": {
        "1": {"Podcast URL": "https://Feeds.Example.test/a.xml", "Album": "Sendung A"},
        "2": {"Podcast URL": "https://feeds.example.test/a.xml", "Name": "Doppelt"},
        "3": {"Name": "Nur ein Lied"},
    }})
    opml = (b'<?xml version="1.0" encoding="UTF-8"?><opml version="2.0"><body>'
            b'<outline text="Gruppe"><outline text="Show B" '
            b'xmlUrl="http://feeds.example.test/B.xml?x=1"/></outline></body></opml>')

    cases = {
        "library-little.itl": itl_file([feed_record("https://example.test/rss?token=Case")]),
        "library-big.itl": itl_file([feed_record("https://example.test/big.xml", 0x131, 1, False)],
                                    little=False),
        "library-uncompressed.itl": itl_file(
            [feed_record("https://example.test/plain.xml", 0x25, 2, True)], compress=False),
        "library-format9.itl": itl_file([feed_record("https://example.test/nine.xml")],
                                        version="9.2.1"),
        "library-header-little.itl": itl_file([feed_record("https://example.test/mfdh.xml")],
                                              header_little=True),
        "library-atom.itl": itl_file([atom_record("https://example.test/atom.xml")]),
        "library-atom-big.itl": itl_file([atom_record("https://example.test/atom-big.xml", False)],
                                         little=False),
        "library-duplicate.itl": itl_file([feed_record("https://Example.test/rss"),
                                           feed_record("https://example.test/rss")]),
        "library-truncated.itl": itl_file([feed_record("https://example.test/rss")],
                                          truncated=True),
        "library-broken-version.itl": itl_file([feed_record("https://example.test/rss")],
                                               version="x.y"),
        "library-plain.itl": b"not a library",
        "library.xml": xml,
        "subscriptions.opml": opml,
    }

    expected, commands = [], []
    with tempfile.TemporaryDirectory() as scratch:
        for name, data in cases.items():
            path = Path(scratch) / name
            path.write_bytes(data)
            try:
                references = read_subscriptions(path)
                expected.append({"ok": True,
                                 "feeds": [{"url": r.url, "title": r.title} for r in references]})
            except ValueError as error:
                expected.append({"ok": False, "feeds": [], "error": str(error)})
            commands.append(f"import {path}")

        env = dict(os.environ)
        env.pop("PYTHONPATH", None)  # the probe links Qt, so PATH stays inherited
        run = subprocess.run([str(args.executable.resolve(strict=True)), "--probe"],
                             input="\n".join(commands) + "\n", capture_output=True, text=True,
                             encoding="utf-8", env=env, timeout=180)
        assert run.returncode == 0, run.stderr
        lines = run.stdout.removesuffix("\n").split("\n")
        assert len(lines) == len(cases), (len(lines), len(cases), run.stderr)
        for name, wanted, line in zip(cases, expected, lines, strict=True):
            actual = json.loads(line)
            if wanted["ok"]:
                assert actual["error"] == "", (name, actual["error"])
                assert actual["feeds"] == wanted["feeds"], (name, actual["feeds"],
                                                            wanted["feeds"])
            else:
                assert actual["feeds"] == [], (name, actual["feeds"])
                assert actual["error"], (name, "the port accepted a rejected file")
    print(json.dumps({"ok": True, "cases": len(cases),
                      "reference": "iopenpod.podcasts.subscription_import",
                      "device_writes": False}))


if __name__ == "__main__":
    main()

