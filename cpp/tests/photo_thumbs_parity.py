"""Compare the native photo thumbnail geometry and tiles with the retained Python one.

Geometry: the C++ `photo_thumb_geometry` must report the same MHNI size and
margins as `photos._fit_photo_to_format` for the same source size, format and
mode. Tiles: `encode_photo_thumb` must produce the exact bytes of
`encode_image_for_format` for a prepared canvas.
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

SOURCES = [(400, 300), (300, 400), (1920, 1080), (64, 64), (1000, 500)]
FORMATS = [1009, 1013, 1015, 1066, 1024]


def canvas_bytes(width: int, height: int) -> bytes:
    """The same deterministic RGB888 canvas the C++ test builds."""
    data = bytearray(width * height * 3)
    for y in range(height):
        for x in range(width):
            at = (y * width + x) * 3
            data[at] = (x * 255) // (width or 1)
            data[at + 1] = (y * 255) // (height or 1)
            data[at + 2] = (x + y) % 256
    return bytes(data)


def main():
    from PIL import Image

    from iopenpod.artworkdb_writer.ithmb_codecs import encode_image_for_format
    from iopenpod.device import ITHMB_FORMAT_MAP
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

    with tempfile.TemporaryDirectory(prefix="deintunes-thumbs-") as folder:
        base = Path(folder)

        # ── Geometry against _fit_photo_to_format. ──
        for format_id in FORMATS:
            fmt = ITHMB_FORMAT_MAP[format_id]
            thumbnail = fmt.role in photos._THUMBNAIL_PHOTO_ROLES
            for width, height in SOURCES:
                for fit in (False, True):
                    native = run("--thumb-geometry", width, height, format_id,
                                 1 if thumbnail else 0, 1 if fit else 0)
                    source = Image.new("RGB", (width, height), (32, 64, 96))
                    prepared, mhni_w, mhni_h, hpad, vpad = photos._fit_photo_to_format(
                        source, fmt, fit_thumbnails=fit)
                    assert prepared.size == (fmt.width, fmt.height), (prepared.size, fmt.width, fmt.height)
                    assert native["canvas"] == f"{fmt.width}x{fmt.height}", native
                    assert native["mhni"] == f"{mhni_w}x{mhni_h}", (native, mhni_w, mhni_h)
                    assert native["hpad"] == hpad and native["vpad"] == vpad, (native, hpad, vpad)
                    assert native["crop"] == (thumbnail and not fit), native
                    checks += 3

        # ── Tiles against encode_image_for_format for a prepared canvas. ──
        for format_id in (1009, 1066, 1013, 1015):
            fmt = ITHMB_FORMAT_MAP[format_id]
            width, height = int(fmt.width), int(fmt.height)
            rgb = canvas_bytes(width, height)
            source = base / f"canvas-{format_id}.rgb"
            source.write_bytes(rgb)
            frame = base / f"frame-{format_id}.bin"
            result = run("--thumb-encode", format_id, width, height, source, frame)
            actual = frame.read_bytes()
            expected = encode_image_for_format(
                Image.frombytes("RGB", (width, height), rgb), format_id, width, height).data
            assert actual == expected, (format_id, len(actual), len(expected))
            assert result["bytes"] == len(expected), result
            checks += 2

    print(json.dumps({"ok": True, "checks": checks, "reference": "photos._fit_photo_to_format",
                      "tiles": "ithmb_codecs.encode_image_for_format", "device_writes": False}))


if __name__ == "__main__":
    main()
