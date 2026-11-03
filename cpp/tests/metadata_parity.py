"""Compare real C++ metadata with Python-produced database bytes and parsed strings."""
import argparse
import hashlib
import io
import json
import math
import os
import random
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def compare_record(actual, legacy, magic, data):
    from iopenpod.itunesdb_shared import FIELD_REGISTRY

    offset, header = actual["offset"], actual["header_length"]
    expected = {}
    for field in FIELD_REGISTRY[magic]:
        if field.min_header_length and header < field.min_header_length:
            continue
        value = struct.unpack_from(field.struct_format, data, offset + field.offset)[0]
        expected[field.name] = value.hex() if isinstance(value, bytes) else value if isinstance(value, float) else str(value)
    assert actual["fields"].keys() == expected.keys(), (magic, actual["fields"].keys() ^ expected.keys())
    for name, value in expected.items():
        if isinstance(value, float) and not math.isfinite(value):
            value = "nan" if math.isnan(value) else "-inf" if value < 0 else "inf"
        assert actual["fields"][name] == value, (magic, name, actual["fields"][name], value)
    metadata = legacy["mhod_children"] if magic == "mhyp" else legacy["children"]
    assert len(actual["metadata"]) == len(metadata)
    at = offset + header
    for native, python in zip(actual["metadata"], metadata, strict=True):
        length = struct.unpack_from("<I", data, at + 8)[0]
        if native["text"] is not None:
            assert native["text"] == python["data"]["string"]
        else:
            assert native["raw_hex"] == data[at:at + length].hex()
        assert native["type"] == python["data"].get("mhod_type")
        at += length
    if magic != "mhyp":
        end = offset + struct.unpack_from("<I", data, offset + 8)[0]
        assert actual["trailing_hex"] == data[at:end].hex()
    return at


def main():
    from iopenpod.itunesdb_parser import parse_itunesdb
    from iopenpod.itunesdb_shared.field_base import write_generic_header, write_list_header
    from iopenpod.itunesdb_shared.mhod_defs import write_mhod_header
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo, write_mhit
    from iopenpod.itunesdb_writer.mhod_spl_writer import SmartPlaylistPrefs, SmartPlaylistRules
    from iopenpod.itunesdb_writer.mhsd_writer import write_mhsd
    from iopenpod.itunesdb_writer.mhyp_writer import PlaylistInfo

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", type=Path, required=True)
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)
    child_env = dict(os.environ)
    child_env.pop("PYTHONPATH", None)
    if os.name == "nt":
        child_env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")

    with tempfile.TemporaryDirectory(prefix="deintunes-metadata-") as temporary:
        path = Path(temporary) / "Titel Grüße 🎧.db"

        def run(data, *, reject=False):
            path.write_bytes(data)
            digest = hashlib.sha256(data).hexdigest()
            result = subprocess.run([str(executable), "--metadata", str(path)], env=child_env, capture_output=True,
                                    text=True, encoding="utf-8", errors="strict", timeout=30)
            assert result.returncode == (1 if reject else 0), result.stderr
            assert hashlib.sha256(path.read_bytes()).hexdigest() == digest
            return None if reject else json.loads(result.stdout)

        references = []
        for platform, count in ((1, 0), (2, 1), (1, 31), (2, 2048)):
            tracks = [TrackInfo(title=f'Musik 🎧 {i}\x00 "quoted"\n', location=f":iPod_Control:Music:F00:T{i}.mp3",
                                artist="Künstler", album=f"Album {i % 4}", album_artist="Interpreten", genre="Jazz",
                                description="<p>Über Musik & mehr</p>", podcast_enclosure_url="https://example.test/audio.mp3",
                                podcast_rss_url="https://example.test/feed.xml", db_track_id=0xfedcba9800000000 + i,
                                volume=-25, length=125000 + i, size=3000000 + i, rating=80, play_count=17,
                                sample_rate=48000, date_added=1700000000, bookmark_time=12345)
                      for i in range(count)]
            ids = [track.db_track_id for track in tracks[:3]]
            folder_id = 0xfedcba9876543210
            playlists = [PlaylistInfo("Ordner 🎧", playlist_id=folder_id, playlist_kind_flags=0x100),
                         PlaylistInfo("Meine Musik", ids[::-1], playlist_id=0xffffffffffffffff,
                                      parent_folder_playlist_id=folder_id)]
            data = write_mhbd(tracks, db_id=0xfedcba9889abcdef, platform=platform,
                              playlists_type2=playlists,
                              playlists_type3=[PlaylistInfo("Podcastliste", ids, playlist_id=456, playlist_kind_flags=1)],
                              playlists_type5=[PlaylistInfo("Smart", ids, playlist_id=789,
                                                           smart_prefs=SmartPlaylistPrefs(), smart_rules=SmartPlaylistRules())])
            legacy = parse_itunesdb(io.BytesIO(data))
            actual = run(data)
            for dataset in legacy["children"]:
                kind = dataset["data"]["dataset_type"]
                records = dataset["data"]["children"][0]["data"]
                if kind in (1, 4, 8):
                    key, magic = {1: ("tracks", "mhit"), 4: ("albums", "mhia"), 8: ("artists", "mhii")}[kind]
                    assert len(actual[key]) == len(records)
                    for native, python in zip(actual[key], records, strict=True):
                        compare_record(native, python["data"], magic, data)
                elif kind in (2, 3, 5):
                    parsed = [playlist for playlist in actual["playlists"] if playlist["dataset_type"] == kind]
                    assert len(parsed) == len(records)
                    for native, python in zip(parsed, records, strict=True):
                        at = compare_record(native["record"], python["data"], "mhyp", data)
                        entries = python["data"]["mhip_children"]
                        assert len(native["entries"]) == len(entries)
                        for item, py_item in zip(native["entries"], entries, strict=True):
                            assert item["offset"] == at
                            compare_record(item, py_item["data"], "mhip", data)
                            at += struct.unpack_from("<I", data, at + 8)[0]
                        start = native["record"]["offset"]
                        assert native["record"]["trailing_hex"] == data[at:start + struct.unpack_from("<I", data, start + 8)[0]].hex()
            references.append({"platform": platform, "tracks": count})

        # Standalone legacy-size track headers, allowing precise string/error vectors.
        base_track = write_mhit(TrackInfo(title="", location=":iPod_Control:Music:F00:TEST.mp3", date_added=1700000000), 123, db_version=0x12)
        header_length = struct.unpack_from("<I", base_track, 4)[0]

        def vector(objects, tail=b""):
            track = bytearray(base_track[:header_length])
            struct.pack_into("<II", track, 8, header_length + sum(map(len, objects)) + len(tail), len(objects))
            track += b"".join(objects) + tail
            dataset = write_mhsd(1, write_list_header(b"mhlt", 92, 1) + track)
            root = bytearray(64)
            write_generic_header(root, 0, b"mhbd", 64, len(root) + len(dataset))
            struct.pack_into("<III", root, 12, 1, 0x12, 1)
            return bytes(root) + dataset

        random_source = random.Random(20261029)
        vectors = [(encoding, bytes(random_source.randrange(256) for _ in range(size)))
                   for encoding in (0, 1, 2) for size in range(32)]
        vectors += [(2, bytes([value])) for value in range(256)]
        vectors += [(1, "A\x00😀é漢字".encode("utf-16-le")), (2, "A\x00😀é漢字".encode())]
        for encoding, raw in vectors:
            body = struct.pack("<IIII", encoding, len(raw), 1, 0) + raw
            blob = write_mhod_header(1, 24 + len(body)) + body
            actual = run(vector([blob]))
            expected = raw.decode("utf-8" if encoding == 2 else "utf-16-le", errors="replace")
            assert actual["tracks"][0]["metadata"][0]["text"] == expected, (encoding, raw.hex(), repr(actual["tracks"][0]["metadata"][0]["text"]), repr(expected))

        opaque = write_mhod_header(999, 29) + b"\x00\xffRAW"
        actual = run(vector([opaque], b"\xde\xadtrailer"))
        assert actual["tracks"][0]["metadata"][0]["raw_hex"] == opaque.hex()
        assert actual["tracks"][0]["trailing_hex"] == b"\xde\xadtrailer".hex()
        malformed = bytearray(write_mhod_header(1, 40) + struct.pack("<IIII", 1, 0xffffffff, 1, 0))
        run(vector([malformed]), reject=True)
        truncated = bytearray(write_mhod_header(1, 28) + b"\0" * 4)
        run(vector([truncated]), reject=True)

    print(json.dumps({"ok": True, "metadata_reference_cases": references, "string_vectors": len(vectors),
                      "raw_fields": 148, "playlist_datasets_separate": True, "opaque_and_trailing_bytes": True,
                      "corrupt_metadata_rejected": 2, "source_files_unchanged": True}, indent=2))


if __name__ == "__main__":
    main()
