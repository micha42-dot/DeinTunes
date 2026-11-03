"""Album-list counts include show identities even when legacy map keys collide."""

import io
import struct

import pytest
from iopenpod.itunesdb_parser import parse_itunesdb
from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
from iopenpod.itunesdb_writer.mhit_writer import TrackInfo
from iopenpod.itunesdb_writer.mhla_writer import write_mhla


def tracks_for_shows(shows):
    return [TrackInfo(title=f"Episode {n}", location=f":iPod_Control:Music:F00:T{n}.mp3", album="Same Album", artist="Same Artist", album_artist="Same Album Artist", show_name=show, db_track_id=n + 100) for n, show in enumerate(shows)]


@pytest.mark.parametrize("shows, expected", [(["Series A", "Series B"], 2), (["Series A", "Series B", "Series A"], 2), ([None, "Series A"], 2), (["Series A", "Series A"], 1)])
def test_album_count_matches_serialized_show_groups(shows, expected):
    tracks = tracks_for_shows(shows)
    data, legacy_map, next_id = write_mhla(tracks, starting_index_for_album_id=7)
    header_size, count = struct.unpack_from("<II", data, 4)
    assert count == expected
    assert next_id == 7 + expected
    at = header_size
    album_ids = []
    for _ in range(count):
        assert data[at:at + 4] == b"mhia"
        album_ids.append(struct.unpack_from("<I", data, at + 16)[0])
        at += struct.unpack_from("<I", data, at + 8)[0]
    assert at == len(data)
    assert set(album_ids) == {track.album_id for track in tracks}
    # The compatibility lookup intentionally has no show-name key. It must
    # never determine how many full-identity records were serialized.
    assert len(legacy_map) == 1


def test_full_database_keeps_same_named_albums_for_distinct_shows():
    tracks = tracks_for_shows(["Series A", "Series B"])
    data = write_mhbd(tracks, db_id=123, master_playlist_id=456, podcast_master_playlist_id=789)
    parsed = parse_itunesdb(io.BytesIO(data))
    albums = next(item["data"] for item in parsed["children"] if item["data"]["dataset_type"] == 4)
    assert len(albums["children"][0]["data"]) == 2
    # Walk the complete dataset independently: its declared list must consume
    # every serialized album, rather than leaving a second record unaccounted.
    at = struct.unpack_from("<I", data, 4)[0]
    for _ in range(struct.unpack_from("<I", data, 20)[0]):
        header, size, kind = struct.unpack_from("<III", data, at + 4)
        if kind == 4:
            list_at = at + header
            list_header, count = struct.unpack_from("<II", data, list_at + 4)
            cursor = list_at + list_header
            for _ in range(count):
                cursor += struct.unpack_from("<I", data, cursor + 8)[0]
            assert cursor == at + size
            break
        at += size
    else:
        pytest.fail("Missing album dataset")
