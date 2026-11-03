"""Compare editable C++ records and playlist entries to retained Python format definitions."""

import argparse
import json
import os
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def parts(data):
    header, count = struct.unpack_from("<I", data, 4)[0], struct.unpack_from("<I", data, 12)[0]
    metadata, entries = [], []
    at = header
    for _ in range(count):
        length = struct.unpack_from("<I", data, at + 8)[0]
        metadata.append(data[at : at + length])
        at += length
    if data[:4] == b"mhyp":
        for _ in range(struct.unpack_from("<I", data, 16)[0]):
            length = struct.unpack_from("<I", data, at + 8)[0]
            entries.append(data[at : at + length])
            at += length
    return bytearray(data[:header]), metadata, entries, data[at:]


def rebuild(source, metadata=None, entries=None):
    from iopenpod.itunesdb_shared.mhod_defs import STRING_MHOD_TYPES

    header, old_metadata, old_entries, trailer = parts(source)
    metadata = old_metadata if metadata is None else metadata
    entries = old_entries if entries is None else entries
    struct.pack_into("<I", header, 12, len(metadata))
    if source[:4] == b"mhyp":
        old_strings = sum(struct.unpack_from("<I", item, 12)[0] in STRING_MHOD_TYPES for item in old_metadata)
        new_strings = sum(struct.unpack_from("<I", item, 12)[0] in STRING_MHOD_TYPES for item in metadata)
        struct.pack_into("<H", header, 40, struct.unpack_from("<H", header, 40)[0] + new_strings - old_strings)
        struct.pack_into("<I", header, 16, len(entries))
    result = header + b"".join(metadata) + b"".join(entries) + trailer
    struct.pack_into("<I", result, 8, len(result))
    return bytes(result)


def main():
    from iopenpod.itunesdb_shared import FIELD_REGISTRY
    from iopenpod.itunesdb_shared.device_time import DeviceTimeContext, use_device_time_context
    from iopenpod.itunesdb_shared.mhod_defs import write_mhod_header
    from iopenpod.itunesdb_writer.mhip_writer import write_mhip, write_mhip_podcast_group, write_mhod_position
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo, write_mhit
    from iopenpod.itunesdb_writer.mhla_writer import write_mhia
    from iopenpod.itunesdb_writer.mhli_writer import write_mhii_artist
    from iopenpod.itunesdb_writer.mhod_spl_writer import SmartPlaylistPrefs, SmartPlaylistRules
    from iopenpod.itunesdb_writer.mhod_writer import write_mhod_string
    from iopenpod.itunesdb_writer.mhyp_writer import write_mhyp

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    commands, expected = [], []

    def add(command, data=None, *, ok=True):
        commands.append(command)
        expected.append({"ok": ok, **({"encoded": data.hex()} if data is not None else {})})

    for zone, context in (("UTC", DeviceTimeContext.utc()), ("@20700", DeviceTimeContext.fixed_offset(20700))):
        for track in (0, 1, 0xFFFFFFFF):
            for position in (0, 123, 0xFFFFFFFF):
                for timestamp in (0, 1, 1700000000):
                    with use_device_time_context(context):
                        data = write_mhip(track, position, 0xABCDEF01, timestamp, 256, 12345, 0xFEDCBA9889ABCDEF, 0xFFFFFFFFFFFFFFFF)
                    add(f"playlist-entry {track} {position} 2882400001 {timestamp} 256 12345 18364758544817573359 18446744073709551615 {zone}", data)
    for position in (0, 1, 0xFFFFFFFF):
        add(f"playlist-position {position}", write_mhod_position(position))
    add("playlist-entry 1 0 0 0 65536 0 0 0 UTC", ok=False)
    add("playlist-entry 1 0 0 2212122496 0 0 0 0 UTC", ok=False)
    entry_count = len(commands)

    track = TrackInfo(title="Titel 🎧", artist="Künstler", album="Album", location=":iPod_Control:Music:F00:Song.mp3", db_track_id=0xFEDCBA9889ABCDEF)
    documents = [write_mhit(track, 123, db_version=version) for version in (18, 25, 45, 79)]
    documents += [
        write_mhyp("Liste 🎧", [123, 456], playlist_id=0xFEDCBA9889ABCDEF, timestamp=1700000000, playlist_description="Beschreibung"),
        write_mhyp("Smart", [123], playlist_id=99, timestamp=0, smart_prefs=SmartPlaylistPrefs(), smart_rules=SmartPlaylistRules()),
        write_mhyp("Podcasts", [123, 456], playlist_id=88, timestamp=0, podcast_flag=1, podcast_grouping=True, track_album_map={123: "Reihe eins", 456: "Reihe zwei"}),
        write_mhip(123, 0, track_persistent_id=0xFEDCBA9889ABCDEF),
        write_mhip_podcast_group("Podcast 🎧", 100),
        write_mhia(1, "Album", "Künstler"),
        write_mhii_artist(1, "Künstler 🎧"),
    ]
    edited_fields = set()
    for data in documents:
        add(f"record {data.hex()}", data)
        magic = data[:4].decode()
        header_size = struct.unpack_from("<I", data, 4)[0]
        for field in FIELD_REGISTRY[magic]:
            if field.min_header_length and field.min_header_length > header_size:
                continue
            if field.offset == 12 or (magic == "mhyp" and field.offset in (16, 40)):
                continue
            changed = bytearray(data)
            if field.struct_format.endswith("s"):
                value = bytes(range(field.size))
                command = f"record-set-bytes {data.hex()} {field.name} {value.hex()}"
            elif field.struct_format == "<f":
                value = 44100.25
                command = f"record-set-float {data.hex()} {field.name} {value}"
            elif field.struct_format == "<i":
                value = -123456789
                command = f"record-set-signed {data.hex()} {field.name} {value}"
            else:
                value = 0xFEDCBA9889ABCDEF if field.size == 8 else (1 << (field.size * 8)) - 1
                command = f"record-set-unsigned {data.hex()} {field.name} {value}"
                if field.size < 8:
                    add(f"record-set-unsigned {data.hex()} {field.name} {value + 1}", ok=False)
            struct.pack_into(field.struct_format, changed, field.offset, value)
            add(command, changed)
            edited_fields.add((magic, field.name))
        _, metadata, entries, _ = parts(data)
        for index, new_object in ((0, write_mhod_string(1, "Neu 🎧")), (len(metadata), write_mhod_header(999, 30) + b"opaque"), (len(metadata), write_mhod_string(8, "Kommentar"))):
            changed = list(metadata)
            if index == len(changed):
                changed.append(new_object)
            else:
                changed[index] = new_object
            add(f"record-set-metadata {data.hex()} {index} {new_object.hex()}", rebuild(data, changed))
        if metadata:
            add(f"record-set-metadata {data.hex()} 0 -", rebuild(data, metadata[1:]))
        if entries:
            changed = [bytearray(item) for item in entries]
            struct.pack_into("<I", changed[0], 24, 9876)
            add(f"record-entry-track {data.hex()} 0 9876", rebuild(data, entries=changed))

    # Extended headers, opaque metadata and record trailers must survive edits.
    source = documents[3]
    header, metadata, _, _ = parts(source)
    header += b"unknown extended header"
    struct.pack_into("<I", header, 4, len(header))
    metadata.append(write_mhod_header(999, 33) + b"unknown!!")
    struct.pack_into("<I", header, 12, len(metadata))
    opaque = header + b"".join(metadata) + b"record trailer"
    struct.pack_into("<I", opaque, 8, len(opaque))
    add(f"record {opaque.hex()}", opaque)
    changed = bytearray(opaque)
    struct.pack_into("<I", changed, 80, 17)
    add(f"record-set-unsigned {opaque.hex()} play_count_1 17", changed)
    # Preserve noncanonical string counts and unknown playlist/entry bytes.
    source = bytearray(documents[4])
    struct.pack_into("<H", source, 40, 17)
    add(f"record {source.hex()}", source)
    _, metadata, _, _ = parts(source)
    metadata.append(write_mhod_string(8, "Zusatz"))
    add(f"record-set-metadata {source.hex()} {len(metadata) - 1} {metadata[-1].hex()}", rebuild(source, metadata))
    # Setters fail before touching bytes; obsolete fields are not synthesized.
    source = documents[0]
    for command in ("record-set-unsigned", "record-set-signed", "record-set-float", "record-set-bytes"):
        add(f"{command} {source.hex()} not_a_field 1", ok=False)
    for field in ("child_count", "media_type"):
        add(f"record-set-unsigned {source.hex()} {field} 1", ok=False)
    add(f"record-set-unsigned {source.hex()} sample_rate_2 1", ok=False)
    add(f"record-set-signed {source.hex()} volume 2147483648", ok=False)
    add(f"record-set-signed {source.hex()} volume -2147483649", ok=False)
    add(f"record-set-float {source.hex()} volume 1.0", ok=False)
    add(f"record-set-bytes {documents[3].hex()} hash_0x104 ff", ok=False)
    for size in range(len(documents[7])):
        broken = bytearray(documents[7][:size])
        if size >= 12:
            struct.pack_into("<I", broken, 8, size)
        add(f"record {broken.hex() or '-'}", ok=False)
    for data in (b"", b"xxxx" + documents[7][4:], documents[7] + b"extra"):
        add(f"record {data.hex() or '-'}", ok=False)
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    run = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n", capture_output=True, text=True, encoding="utf-8", env=env, timeout=120)
    assert run.returncode == 0, run.stderr
    lines = run.stdout.splitlines()
    assert len(lines) == len(expected), (len(lines), len(expected), run.stderr)
    for command, line, result in zip(commands, lines, expected, strict=True):
        actual = json.loads(line)
        for key, value in result.items():
            assert actual.get(key) == value, (command[:100], key, str(actual.get(key))[:160], str(value)[:160])
    print(json.dumps({"ok": True, "playlist_entry_cases": entry_count, "record_cases": len(commands) - entry_count, "raw_fields_edited": len(edited_fields), "opaque_bytes_preserved": True, "python_required_by_probe": False}, indent=2))


if __name__ == "__main__":
    main()
