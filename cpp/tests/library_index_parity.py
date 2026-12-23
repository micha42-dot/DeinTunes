"""Compare Unicode sorting, library indices and master rebuilding with Python."""

import argparse
import json
import os
import random
import struct
import subprocess
import sys
from dataclasses import replace
from pathlib import Path
from types import SimpleNamespace

from database_rewrite_parity import datasets, reference_rewrite
from record_codec_parity import parts, rebuild

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))
FIELDS = ("title", "album", "artist", "genre", "composer", "album_artist", "show_name", "sort_name", "sort_album", "sort_artist", "sort_composer", "sort_album_artist", "sort_show")
NUMBERS = ("track_number", "disc_number", "season_number", "episode_number")
SORTS = (3, 4, 5, 7, 18, 29, 30, 31, 35)


def track_arguments(tracks):
    values = [str(len(tracks))]
    for track in tracks:
        for field in FIELDS:
            value = getattr(track, field, None) or ""
            raw = value if isinstance(value, bytes) else value.encode()
            values.append(raw.hex() or "-")
        values.extend(str(getattr(track, field, None) or 0) for field in NUMBERS)
    return " ".join(values)


def main():
    from iopenpod.itunesdb_writer.hash58 import compute_hash58
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo
    from iopenpod.itunesdb_writer.mhod52_writer import (
        _jump_table_letter,
        _sort_key,
        write_library_indices,
        write_mhod_type52,
        write_mhod_type53,
    )
    from iopenpod.itunesdb_writer.mhod_writer import write_mhod_string
    from iopenpod.itunesdb_writer.mhyp_writer import write_mhyp

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    commands, expected = [], []

    def add(command, result):
        commands.append(command)
        expected.append(result)

    scalar_count = 0
    for start in range(0, 0x110000, 4096):
        frame = bytearray()
        for cp in range(start, min(start + 4096, 0x110000)):
            if 0xD800 <= cp <= 0xDFFF:
                continue
            char = chr(cp)
            key = _sort_key(char).encode()
            frame += struct.pack("<II", cp, len(key)) + key + struct.pack("<H", _jump_table_letter(char))
            scalar_count += 1
        add(f"unicode-range {start} 4096", {"ok": True, "digest": compute_hash58(bytes(range(8)), frame).hex()})
    rng = random.Random(521526)
    strings = ["", "The Beatles", "THE ", "An Album", "A the ", "𝕋he Music", "Straße", "STRASSE", "é\u0327", "e\u0301\u0327", "\u0301\u0327a", "각", "각", "\U00010400Apple", "١٢٣", "²³", "½Song", "🎧 #Álbum", "ßMusik", "the \x00Ende", "a" + "\u0301\u0327" * 1000]
    pool = "aAbBcC \u0301\u0327\u0345\u0315éÅKßİﬃ①각각漢字🎧\U00010400\x00"
    strings += ["".join(rng.choice(pool) for _ in range(rng.randrange(1, 40))) for _ in range(3000)]
    for text in strings:
        add(f"library-text {text.encode().hex() or '-'}", {"ok": True, "key": _sort_key(text), "jump": _jump_table_letter(text)})
    for raw in (b"\xff\xe2\x82", b"the \xc0\x80a", b"\xed\xa0\x80Z", b"\xf0\x90\x80"):
        text = raw.decode(errors="replace")
        add(f"library-text {raw.hex()}", {"ok": True, "key": _sort_key(text), "jump": _jump_table_letter(text)})
    add(f"library-text {(b'a' * 65537).hex()}", {"ok": False})
    unicode_cases = len(commands)

    def track(title, **kwargs):
        return TrackInfo(title=title, location=":iPod_Control:Music:F00:Track.mp3", **kwargs)

    fixed = [track(title) for title in ("The Alpha", "Alpha", "é", "e\u0301", "STRASSE", "Straße", "각", "각", "١Musik", "🎧 Music", "ßTitel", "\U00010400Next")]
    fixed += [
        track("Display", sort_name="The First", album="Z", sort_album="A", artist="Z", sort_artist="A", album_artist="Artist", sort_album_artist="The Other", composer="Z", sort_composer="A", genre="Rock", show_name="Show", sort_show="A Series", season_number=3, episode_number=1, track_number=99, disc_number=2),
        track("Display", sort_name="The First", artist="A", season_number=2, episode_number=2),
    ]
    groups = [[], [track("")], fixed, [track("Same") for _ in range(25)]]
    for count in (31, 2048):
        rows = []
        for n in range(count):
            values = {name: "".join(rng.choice(pool) for _ in range(rng.randrange(0, 12))) for name in FIELDS if name != "title"}
            values.update({name: rng.randrange(10) for name in NUMBERS})
            rows.append(track(f"{rng.choice(strings[:20])} {n % 13}", **values))
        groups.append(rows)
    for tracks in groups:
        packed = track_arguments(tracks)
        for sort in SORTS:
            index52, jumps = write_mhod_type52(tracks, sort)
            positions = list(struct.unpack_from(f"<{len(tracks)}I", index52, 72))
            add(f"library-index {sort} {packed}", {"ok": True, "positions": positions, "jumps": [list(value) for value in jumps], "index52": index52.hex(), "index53": write_mhod_type53(sort, jumps).hex()})
        for flags, caps in ((0, None), (2, SimpleNamespace(supports_video=False)), (3, SimpleNamespace(supports_video=True))):
            encoded, count = write_library_indices(tracks, caps)
            add(f"library-indices {flags} {packed}", {"ok": True, "encoded": encoded.hex(), "count": count})
    index_cases = len(commands) - unicode_cases

    def rebuild_expected(source, tracks, flags):
        _, metadata, _, _ = parts(source)
        existing = any(struct.unpack_from("<I", item, 12)[0] in (52, 53) for item in metadata)
        output = []
        for item in metadata:
            kind = struct.unpack_from("<I", item, 12)[0]
            if kind not in (52, 53):
                output.append(item)
                continue
            header = struct.unpack_from("<I", item, 4)[0]
            sort, count = struct.unpack_from("<II", item, header)
            index52, jumps = write_mhod_type52(tracks, sort)
            canonical = index52 if kind == 52 else write_mhod_type53(sort, jumps)
            body_header, width = (48, 4) if kind == 52 else (16, 12)
            prefix = bytearray(item[: header + body_header])
            struct.pack_into("<I", prefix, header + 4, struct.unpack_from("<I", canonical, 28)[0])
            raw = prefix + canonical[24 + body_header :] + item[header + body_header + count * width :]
            struct.pack_into("<I", raw, 8, len(raw))
            output.append(raw)
        if not existing and tracks:
            categories = [3, 4, 5, 7, 18] + ([29, 30, 31] if flags & 1 else []) + ([35] if flags & 2 else [])
            for sort in categories:
                data, jumps = write_mhod_type52(tracks, sort)
                output.extend((data, write_mhod_type53(sort, jumps)))
        return rebuild(source, output)

    old_tracks = fixed
    new_tracks = [track(f"Changed 🎧 {n}", artist=f"Artist {n % 3}", album=f"Album {n % 2}") for n in range(len(old_tracks))]
    masters = []
    for flags in (0, 2, 3):
        caps = None if flags == 0 else SimpleNamespace(supports_video=bool(flags & 1))
        master = write_mhyp("Master", list(range(1, len(old_tracks) + 1)), playlist_id=123, master=True, timestamp=1700000000, tracks=old_tracks, capabilities=caps)
        masters.append(master)
        add(f"library-rebuild {master.hex()} 0 {track_arguments(new_tracks)}", {"ok": True, "encoded": rebuild_expected(master, new_tracks, 0).hex()})
        add(f"library-rebuild {master.hex()} 3 {track_arguments(old_tracks)}", {"ok": True, "encoded": master.hex()})
    # No existing tables: device options choose the newly created categories.
    no_tables = write_mhyp("Master", list(range(1, len(old_tracks) + 1)), playlist_id=123, master=True, timestamp=0)
    for flags in (0, 1, 2, 3):
        add(f"library-rebuild {no_tables.hex()} {flags} {track_arguments(new_tracks)}", {"ok": True, "encoded": rebuild_expected(no_tables, new_tracks, flags).hex()})
    empty = write_mhyp("Master", [], playlist_id=123, master=True, timestamp=0)
    add(f"library-rebuild {empty.hex()} 3 0", {"ok": True, "encoded": empty.hex()})
    source = masters[-1]
    header, metadata, _, _ = parts(source)
    extended = []
    for item in metadata:
        kind = struct.unpack_from("<I", item, 12)[0]
        if kind in (52, 53):
            raw = bytearray(item[:24] + b"extended" + item[24:] + b"future trailer")
            struct.pack_into("<II", raw, 4, 32, len(raw))
            raw[16:24] = bytes(range(8))
            prefix = 48 if kind == 52 else 16
            raw[40 : 32 + prefix] = bytes(range(prefix - 8))
            item = bytes(raw)
        extended.append(item)
    opaque = bytearray(write_mhod_string(1, "opaque"))
    struct.pack_into("<I", opaque, 12, 999)
    extended.insert(3, bytes(opaque))
    preserved = rebuild(source, list(reversed(extended)))
    add(f"library-rebuild {preserved.hex()} 0 {track_arguments(new_tracks)}", {"ok": True, "encoded": rebuild_expected(preserved, new_tracks, 0).hex()})
    for mutation in ("duplicate", "missing", "missing-permutation", "unknown-sort", "row-padding", "bad-range", "bad-position", "duplicate-position", "wrong-count"):
        objects = list(metadata)
        index52 = next(n for n, item in enumerate(objects) if struct.unpack_from("<I", item, 12)[0] == 52)
        index53 = next(n for n, item in enumerate(objects) if struct.unpack_from("<I", item, 12)[0] == 53)
        if mutation == "duplicate":
            objects.append(objects[index52])
        elif mutation == "missing":
            del objects[index53]
        elif mutation == "missing-permutation":
            del objects[index52]
        else:
            index = index53 if mutation in ("row-padding", "bad-range") else index52
            item = bytearray(objects[index])
            if mutation == "unknown-sort":
                struct.pack_into("<I", item, 24, 999)
            elif mutation == "row-padding":
                struct.pack_into("<H", item, 42, 1)
            elif mutation == "bad-range":
                struct.pack_into("<I", item, 44, 1)
            elif mutation == "bad-position":
                struct.pack_into("<I", item, 72, 0xFFFFFFFF)
            elif mutation == "duplicate-position":
                struct.pack_into("<I", item, 76, struct.unpack_from("<I", item, 72)[0])
            else:
                struct.pack_into("<I", item, 28, len(old_tracks) - 1)
            objects[index] = bytes(item)
        changed = rebuild(source, objects)
        command = f"library-rebuild {changed.hex()} 0 {track_arguments(new_tracks)}"
        if mutation == "missing":
            # The device omits jumps for this sort. Preserve that choice.
            add(command, {"ok": True, "encoded": rebuild_expected(changed, new_tracks, 0).hex()})
        elif mutation in ("missing-permutation", "unknown-sort"):
            # A foreign permutation is dropped. Its original jumps still
            # require a fresh known permutation, as if the pair were intact.
            add(command, {"ok": True, "encoded": rebuild_expected(source, new_tracks, 0).hex()})
        else:
            add(command, {"ok": False})
    nonmaster = bytearray(source)
    nonmaster[20] = 0
    add(f"library-rebuild {nonmaster.hex()} 0 {track_arguments(new_tracks)}", {"ok": False})
    add(f"library-rebuild {source.hex()} 0 0", {"ok": False})
    add("library-index 999 0", {"ok": False})
    master_cases = len(commands) - unicode_cases - index_cases
    for count in (0, 1, 31, 2048):
        rows = [
            track(
                f"The Title {n}",
                artist=f"Künstler {n % 7}",
                album=f"Album {n % 3}",
                sort_artist=f"Artist {n % 5}",
                genre=f"Genre {n % 3}",
                composer=f"Komponist {n % 9}",
                album_artist=f"Album Artist {n % 11}",
                show_name=f"Serie {n % 4}",
                sort_album=f"Sort Album {n % 5}",
                sort_composer=f"Sort Composer {n % 2}",
                sort_album_artist=f"Sort AA {n % 7}",
                sort_show=f"Sort Serie {n % 3}",
                track_number=n % 13,
                disc_number=n % 2,
                season_number=n % 4,
                episode_number=n % 17,
            )
            for n in range(count)
        ]
        database = write_mhbd(rows, db_id=123, platform=2, master_playlist_id=456, podcast_master_playlist_id=789)
        groups = datasets(database)
        primary_at, primary = next(item for _, _, kind, items in groups if kind == 2 for item in items if item[1][20] == 1)
        expected_master = rebuild_expected(primary, rows, 0)
        expected_db = reference_rewrite(database, {primary_at: expected_master})
        add(f"library-primary {database.hex()} 0", {"ok": True, "encoded": expected_db.hex(), "changed": expected_db != database})
        if count:
            offset, raw = next(items[0] for _, _, kind, items in groups if kind == 1)
            _, objects, _, _ = parts(raw)
            objects[0] = write_mhod_string(1, "A Changed Title 🎧")
            changed_db = reference_rewrite(database, {offset: rebuild(raw, objects)})
            changed_primary_at = next(at for _, _, kind, items in datasets(changed_db) if kind == 2 for at, item in items if item[20] == 1)
            changed_rows = list(rows)
            changed_rows[0] = replace(rows[0], title="A Changed Title 🎧")
            expected_master = rebuild_expected(primary, changed_rows, 0)
            expected_db = reference_rewrite(changed_db, {changed_primary_at: expected_master})
            add(f"library-primary {changed_db.hex()} 3", {"ok": True, "encoded": expected_db.hex(), "changed": expected_db != changed_db})
            # Sort fields remain the authoritative source when present.
            if count == 31:
                _, old_objects, _, _ = parts(primary)
                modern_objects = [item for item in old_objects if struct.unpack_from("<I", item, 12)[0] not in (52, 53)]
                for kind in SORTS:
                    index52, jumps = write_mhod_type52(rows, kind)
                    modern_objects.extend((index52, write_mhod_type53(kind, jumps)))
                modern_master = rebuild(primary, modern_objects)
                modern_db = reference_rewrite(changed_db, {changed_primary_at: modern_master})
                expected_modern = reference_rewrite(modern_db, {changed_primary_at: rebuild_expected(modern_master, changed_rows, 0)})
                add(f"library-primary {modern_db.hex()} 0", {"ok": True, "encoded": expected_modern.hex(), "changed": expected_modern != modern_db})
                broken = bytearray(changed_db)
                _, pmeta, pentries, _ = parts(primary)
                bad_entry = bytearray(pentries[0])
                struct.pack_into("<I", bad_entry, 24, 0xFFFFFFFF)
                bad_primary = rebuild(primary, entries=[bad_entry, *pentries[1:]])
                bad_db = reference_rewrite(changed_db, {changed_primary_at: bad_primary})
                add(f"library-primary {bad_db.hex()} 0", {"ok": False})
                bad_primary = bytearray(primary)
                bad_primary[20] = 0
                add(f"library-primary {reference_rewrite(changed_db, {changed_primary_at: bad_primary}).hex()} 0", {"ok": False})
                bad_track = bytearray(rebuild(raw, objects))
                header_size = struct.unpack_from("<I", bad_track, 4)[0]
                struct.pack_into("<I", bad_track, header_size + 24, 99)
                add(f"library-primary {reference_rewrite(database, {offset: bad_track}).hex()} 0", {"ok": False})
                rows_with_sort = list(rows)
                rows_with_sort[0] = replace(rows[0], title="Different display", sort_name="ZZZ Explicit")
                source_sorted = write_mhbd(rows_with_sort, db_id=123, platform=2, master_playlist_id=456, podcast_master_playlist_id=789)
                add(f"library-primary {source_sorted.hex()} 0", {"ok": True, "encoded": source_sorted.hex(), "changed": False})
    primary_cases = len(commands) - unicode_cases - index_cases - master_cases
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    run = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n", capture_output=True, text=True, encoding="utf-8", env=env, timeout=180)
    assert run.returncode == 0, run.stderr
    lines = run.stdout.splitlines()
    assert len(lines) == len(expected), (len(lines), len(expected), run.stderr)
    for command, line, result in zip(commands, lines, expected, strict=True):
        actual = json.loads(line)
        for key, value in result.items():
            assert actual.get(key) == value, (command[:100], key, str(actual.get(key))[:200], str(value)[:200])
    print(json.dumps({"ok": True, "unicode_scalars": scalar_count, "unicode_cases": unicode_cases, "index_cases": index_cases, "master_cases": master_cases, "primary_database_cases": primary_cases, "python_required_by_probe": False}, indent=2))


if __name__ == "__main__":
    main()
