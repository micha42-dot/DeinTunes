"""Compare the native Photo Database writer and reader with the retained Python one.

The C++ harness builds `Photos/Photo Database` from a key=value spec; the Python
reference must produce the same bytes from the same numbers (its own `_write_*`
record builders). Both readers must then report the same photos and albums for
the file either side wrote.
"""

import argparse
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))

SPEC = """\
next_image_id=102
mhfd_unknown2=6
# Photos (image_id|original_size|full_res_size|created_at|digitized_at|full_res_path|display_name)
photo=100|65536|131072|1700000000|1700000100||Urlaub 2024/IMG_0001.JPG
# Thumbnails (image_id|format_id|offset|size|width|height|hpad|vpad|filename)
thumb=100|1055|0|4096|100|80|0|0|
thumb=100|1066|4096|8192|240|192|15|24|
photo=101|2048|0|0|0||
# Datasets 3 (format_id|image_size)
format=1066|8192
format=1055|4096
# Albums (id|name|type|members|playmusic|repeat|random|show_title|transition|slide|transition_ms|song|prev)
album=100|Photo Library|1|100,101|0|0|0|0|0|0|0|0|0
album=101|Urlaub|2|100|0|0|0|0|0|3000|0|72623859790382856|0
"""


def reference_bytes() -> bytes:
    """The exact bytes sync/photos.py writes for the same records."""
    from iopenpod.sync.photos import (
        PhotoAlbum,
        PhotoEntry,
        PhotoThumbRef,
        _write_mhfd,
        _write_mhla,
        _write_mhli,
        _write_mhlf,
        _write_mhsd,
    )

    first = PhotoEntry(
        image_id=100,
        original_size=65536,
        full_res_size=131072,
        created_at=1700000000,
        digitized_at=1700000100,
        display_name="Urlaub 2024/IMG_0001.JPG",
    )
    first.thumbs = {
        1066: PhotoThumbRef(format_id=1066, offset=4096, size=8192, width=240, height=192, hpad=15, vpad=24),
        1055: PhotoThumbRef(format_id=1055, offset=0, size=4096, width=100, height=80),
    }
    second = PhotoEntry(image_id=101, original_size=2048)
    master = PhotoAlbum(album_id=100, name="Photo Library", album_type=1, members=[100, 101])
    holiday = PhotoAlbum(album_id=101, name="Urlaub", album_type=2, members=[100],
                         slide_duration=3000, song_id=72623859790382856)
    datasets = [
        _write_mhsd(1, _write_mhli([first, second], {})),
        _write_mhsd(2, _write_mhla([master, holiday])),
        _write_mhsd(3, _write_mhlf({1055: 4096, 1066: 8192})),
    ]
    return _write_mhfd(datasets, 102, 6)


def main():
    from iopenpod.sync import photos

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    executable = str(args.executable.resolve(strict=True))

    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    checks = 0

    def run(*arguments):
        result = subprocess.run([executable, *map(str, arguments)],
                                capture_output=True, text=True, encoding="utf-8", env=env,
                                timeout=120)
        assert result.returncode == 0, (result.stdout, result.stderr)
        return json.loads(result.stdout)

    with tempfile.TemporaryDirectory(prefix="deintunes-photos-") as folder:
        base = Path(folder)
        spec = base / "spec.txt"
        spec.write_text(SPEC, encoding="utf-8")
        built = base / "Photo Database"
        result = run("--photo-db", spec, built)
        actual = built.read_bytes()
        expected = reference_bytes()
        assert actual == expected, (len(actual), len(expected))
        assert result["bytes"] == len(expected), result
        checks += 2

        # The reference reads the native bytes and reports the same records.
        device = base / "device"
        (device / "Photos").mkdir(parents=True)
        (device / "Photos" / "Photo Database").write_bytes(actual)
        database = photos.read_photo_db(device)
        assert [entry.image_id for entry in database.photos.values()] == [100, 101], database.photos
        assert database.photos[100].original_size == 65536, database.photos[100]
        assert database.photos[100].full_res_size == 131072, database.photos[100]
        assert sorted(database.photos[100].thumbs) == [1055, 1066], database.photos[100].thumbs
        assert database.albums[0].name == "Photo Library" and database.albums[0].album_type == 1, database.albums
        assert database.albums[0].members == [100, 101], database.albums[0]
        assert database.albums[1].name == "Urlaub" and database.albums[1].members == [100], database.albums[1]
        assert database.next_image_id == 102 and database.mhfd_unknown2 == 6, database
        assert database.file_sizes == {1055: 4096, 1066: 8192}, database.file_sizes
        checks += 9

        # The native reader reports the same file the reference wrote.
        native = run("--photo-dump", device)
        assert native["present"] is True and native["valid"] is True, native
        assert native["photos"] == [[100, 65536], [101, 2048]], native["photos"]
        assert native["albums"] == [[100, 1, "Photo Library", [100, 101]], [101, 2, "Urlaub", [100]]], native["albums"]
        checks += 3

        # A reference-written database reads identically on both sides.
        elsewhere = base / "reference"
        (elsewhere / "Photos").mkdir(parents=True)
        (elsewhere / "Photos" / "Photo Database").write_bytes(expected)
        native = run("--photo-dump", elsewhere)
        assert native["photos"] == [[100, 65536], [101, 2048]], native["photos"]
        assert native["albums"] == [[100, 1, "Photo Library", [100, 101]], [101, 2, "Urlaub", [100]]], native["albums"]
        checks += 2

        # ── the native model rebuilds a reference file byte for byte ──
        rebuilt = base / "rebuilt.db"
        result = run("--photo-model", elsewhere, rebuilt)
        assert rebuilt.read_bytes() == expected, "The rebuilt database differs from the reference bytes"
        assert result["photos"] == 2 and result["albums"] == 2, result
        checks += 3

    print(json.dumps({"ok": True, "checks": checks, "reference": "photos._write_mhfd",
                      "reader": "photos.read_photo_db", "device_writes": False}))


if __name__ == "__main__":
    main()
