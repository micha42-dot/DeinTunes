"""Compare native ArtworkDB metadata with the retained real Python writer/readers."""

import argparse
import json
import os
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    from iopenpod.artworkdb_shared.mhlf import extract_format_ids
    from iopenpod.artworkdb_shared.mhni import read_mhni_fields
    from iopenpod.artworkdb_shared.mhod import decode_mhod_string_chunk
    from iopenpod.artworkdb_writer.artwork_types import ArtworkEntry, IthmbLocation, PassthroughFormatRef
    from iopenpod.artworkdb_writer.artworkdb_chunks import (
        _write_mhod_container,
        _write_mhod_string,
        _write_mhsd,
        build_artworkdb,
    )

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    commands, expected = [], []

    def u32(raw, at):
        return struct.unpack_from("<I", raw, at)[0]

    def set32(raw, at, value):
        struct.pack_into("<I", raw, at, value)

    def catalog(raw):
        result = {"next": u32(raw, 28), "images": [], "formats": []}
        dataset = u32(raw, 4)
        for _ in range(u32(raw, 20)):
            kind = struct.unpack_from("<H", raw, dataset + 12)[0]
            listing = dataset + u32(raw, dataset + 4)
            if kind in (1, 3):
                item = listing + u32(raw, listing + 4)
                for _ in range(u32(raw, listing + 8)):
                    if kind == 3:
                        result["formats"].append([u32(raw, item + 16), u32(raw, item + 20)])
                    else:
                        image = {"id": u32(raw, item + 16), "track": str(struct.unpack_from("<Q", raw, item + 20)[0]), "source_size": u32(raw, item + 48), "thumbnails": []}
                        child = item + u32(raw, item + 4)
                        for _ in range(u32(raw, item + 12)):
                            mhod_type = struct.unpack_from("<H", raw, child + 12)[0]
                            if mhod_type in (2, 5, 6):
                                name = child + u32(raw, child + 4)
                                fields = read_mhni_fields(raw, name)
                                thumb = {
                                    "type": mhod_type, "format": fields.format_id, "offset": fields.ithmb_offset,
                                    "size": fields.image_size, "size_2": fields.image_size_2, "unknown": fields.unk1,
                                    "vpad": fields.vertical_padding, "hpad": fields.horizontal_padding,
                                    "height": fields.image_height, "width": fields.image_width, "filename": None,
                                }
                                filename = name + u32(raw, name + 4)
                                for _ in range(fields.child_count):
                                    if struct.unpack_from("<H", raw, filename + 12)[0] == 3:
                                        # Future encoding IDs stay opaque in C++; no guessed path.
                                        body = filename + u32(raw, filename + 4)
                                        if raw[body + 4] in (1, 2):
                                            thumb["filename"] = decode_mhod_string_chunk(raw, filename, u32(raw, filename + 8))
                                    filename += u32(raw, filename + 8)
                                image["thumbnails"].append(thumb)
                            child += u32(raw, child + 8)
                        result["images"].append(image)
                    item += u32(raw, item + 8)
            dataset += u32(raw, dataset + 8)
        assert extract_format_ids(raw) == [entry[0] for entry in result["formats"]]
        return result

    def add(raw, canonical=False):
        commands.append(f"{'artwork-canonical' if canonical else 'artwork'} {raw.hex()}")
        expected.append({"ok": True, "encoded": raw.hex(), **catalog(raw)})

    def reject(raw):
        commands.append("artwork " + (raw.hex() or "-"))
        expected.append({"ok": False})

    sources = []
    for count in (0, 1, 31, 2048):
        entries, locations = [], {}
        for n in range(count):
            formats = {}
            where = {}
            for index, format_id in enumerate((1017, 1061, 9999)):
                name = f"F{format_id}_{n % 3 + 1}.ithmb"
                # Metadata-only references, not fabricated encoded image bytes.
                formats[format_id] = PassthroughFormatRef(path=name, ithmb_offset=0xFFFFFFFF if n == 0 else n * 512, size=200 + index, width=10 + index, height=10, hpad=index, vpad=index + 1)
                where[format_id] = IthmbLocation(f":Artwork:{name}", formats[format_id].ithmb_offset)
            entries.append(ArtworkEntry(img_id=n + 64, db_track_id=0xFEDCBA9800000000 + n, art_hash=None, src_img_size=800 + n, formats=formats))
            locations[n + 64] = where
        source = build_artworkdb(entries, locations, [1061, 1017, 9999], {1061: 202, 1017: 200, 9999: 201}, 64 + count)
        sources.append(source)
        add(source)
        add(source, canonical=True)

    source = sources[1]
    ds = u32(source, 4)
    listing = ds + u32(source, ds + 4)
    item = listing + u32(source, listing + 4)
    obj = item + u32(source, item + 4)
    name = obj + u32(source, obj + 4)
    filename = name + u32(source, name + 4)
    body = filename + u32(source, filename + 4)

    # All interpreted numeric fields, signed padding, and every image container.
    for kind in (2, 5, 6):
        for number in (0, 1, 0x7FFFFFFF, 0xFFFFFFFF):
            raw = bytearray(source)
            struct.pack_into("<H", raw, obj + 12, kind)
            for field in (16, 20, 24, 36, 40):
                set32(raw, name + field, number)
            struct.pack_into("<hhHH", raw, name + 28, -32768, 32767, 65535, 0)
            add(raw)

    texts = ("", "A", "äöü ß", "🎧 Podcast", "中文 日本語", "a\x00b\x00", "\u0085\u2028\u2029", "e\u0301", "x" * 65536)
    for text in texts:
        for kind in (1, 3):
            value = _write_mhod_string(kind, text)
            commands.append(f"artwork-string {text.encode().hex() or '-'} {kind}")
            expected.append({"ok": True, "encoded": value.hex(), "text": text.rstrip("\x00")})

    # Decoder replacement behavior is measured against the actual retained codec.
    for encoding, data in ((1, b"\xff\xc0a"), (2, b"\x00\xd8x"), (2, b"A\x00\x00\xdc"), (99, b"opaque")):
        raw = bytearray(source)
        capacity = u32(raw, filename + 8) - u32(raw, filename + 4) - 12
        set32(raw, body, len(data))
        raw[body + 4] = encoding
        raw[body + 12: body + 12 + capacity] = data + b"\x94" * (capacity - len(data))
        add(raw)

    # Header extensions, trailers on each known layer, unknown objects and
    # datasets, and photo albums are preserved exactly; no lossy reconstruction.
    for at in (0, ds, listing, item, obj, name, filename):
        for extra in (4, 37):
            raw = bytearray(source)
            offset = at + u32(raw, at + 4)
            raw[offset:offset] = b"\xa7" * extra
            set32(raw, at + 4, u32(raw, at + 4) + extra)
            for ancestor in (0, ds, item, obj, name, filename):
                if ancestor <= at:
                    set32(raw, ancestor + 8, u32(raw, ancestor + 8) + extra)
            add(raw)
    for at in (0, ds, item, obj, name, filename):
        raw = bytearray(source)
        offset = at + u32(raw, at + 8)
        raw[offset:offset] = b"\x87\x65\x43\x21"
        for ancestor in (0, ds, item, obj, name, filename):
            if ancestor <= at:
                set32(raw, ancestor + 8, u32(raw, ancestor + 8) + 4)
        add(raw)
    raw = bytearray(source)
    extra = _write_mhsd(99, b"unknown dataset payload")
    raw += extra
    set32(raw, 8, len(raw))
    set32(raw, 20, 4)
    add(raw)
    add(source + b"outside-root-extension")
    for extra in (_write_mhod_container(99, b"opaque unknown object"), _write_mhod_string(1, "Album 🎧")):
        raw = bytearray(source)
        raw[obj:obj] = extra
        for ancestor in (0, ds, item):
            set32(raw, ancestor + 8, u32(raw, ancestor + 8) + len(extra))
        set32(raw, item + 12, u32(raw, item + 12) + 1)
        add(raw)
    raw = bytearray(source)
    second = ds + u32(raw, ds + 8)
    photos = second + u32(raw, second + 4)
    extra = b"mhba\x91\x92\x93\x94photo record"
    raw[photos + u32(raw, photos + 4):photos + u32(raw, photos + 4)] = extra
    set32(raw, photos + 8, 1)
    set32(raw, second + 8, u32(raw, second + 8) + len(extra))
    set32(raw, 8, len(raw))
    add(raw)

    for length in (0, 4, 11, 31, 131, len(source) - 1):
        reject(source[:length])
    for at in (0, ds, item, obj, name, filename):
        for header in (0, 11, 0xFFFFFFFF):
            raw = bytearray(source)
            set32(raw, at + 4, header)
            reject(raw)
        for total in (0, 11, 0xFFFFFFFF):
            raw = bytearray(source)
            set32(raw, at + 8, total)
            reject(raw)
    for at in (20, listing + 8, item + 12, name + 12):
        raw = bytearray(source)
        set32(raw, at, 0xFFFFFFFF)
        reject(raw)
    raw = bytearray(source)
    set32(raw, ds + 8, u32(raw, ds + 4) + u32(raw, listing + 4) + 52)
    reject(raw)
    raw = bytearray(source)
    set32(raw, body, 0xFFFFFFFF)
    reject(raw)
    raw = bytearray(source)
    set32(raw, name + 8, u32(raw, name + 4))
    reject(raw)
    raw = bytearray(source)
    extra = raw[filename:filename + u32(raw, filename + 8)]
    raw[filename:filename] = extra
    for ancestor in (0, ds, item, obj, name):
        set32(raw, ancestor + 8, u32(raw, ancestor + 8) + len(extra))
    set32(raw, name + 12, 2)
    reject(raw)

    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    run = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n", capture_output=True, text=True, encoding="utf-8", env=env, timeout=180)
    assert run.returncode == 0, run.stderr
    lines = run.stdout.removesuffix("\n").split("\n")
    assert len(lines) == len(expected), (len(lines), len(expected))
    for index, (line, wanted) in enumerate(zip(lines, expected, strict=True)):
        actual = json.loads(line)
        for key, value in wanted.items():
            assert actual.get(key) == value, (index, key, str(actual.get(key))[:200], str(value)[:200], actual.get("error"))
    print(json.dumps({"ok": True, "artwork_cases": len(commands), "max_reference_images": 2048, "python_required_by_probe": False}, indent=2))


if __name__ == "__main__":
    main()
