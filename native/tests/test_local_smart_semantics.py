import copy

import pytest

from iopenpod.application.local_playlists import LocalPlaylistStore, evaluate, preset, transfer_payloads
from iopenpod.itunesdb_parser.mhod_parser import _parse_mhod50, _parse_mhod51
from iopenpod.itunesdb_shared.mhod_defs import MHOD_HEADER_SIZE
from iopenpod.itunesdb_writer.mhod_spl_writer import prefs_from_parsed, rules_from_parsed, write_mhod50, write_mhod51


def rows():
    return [dict(track_id=i, Title=f"Track {i}", Artist="Band", Genre="Rock" if i < 3 else "Jazz",
                 length=i * 60000, size=i * 1048576, play_count_1=i, date_added=i,
                 checked_flag=int(i == 3), _path=f"track{i}.mp3") for i in range(1, 5)]


def test_live_update_off_freezes_paths_even_after_ids_change(tmp_path):
    store = LocalPlaylistStore(tmp_path / "playlists.db")
    playlist = preset("Meistgehörte Titel")
    playlist["smart_playlist_data"].update(live_update=False, limit_value=1)
    saved = store.save(playlist, rows())
    changed = rows()
    changed[0]["play_count_1"] = 100
    changed[-1]["track_id"] = 99
    assert [r["track_id"] for r in evaluate(saved, changed)] == [99]
    assert [r["track_id"] for r in evaluate(saved, changed, refresh=True)] == [1]
    saved["smart_playlist_data"]["live_update"] = True
    assert [r["track_id"] for r in evaluate(saved, changed)] == [1]


@pytest.mark.parametrize("unit,value,expected", [(1, 5, [4, 1]), (4, 1, [4, 3, 2, 1]), (2, 5, [4, 1]), (5, 1, [4, 3, 2, 1]), (3, 2, [4, 3])])
def test_limits_use_real_duration_size_or_count(unit, value, expected):
    playlist = preset("Meistgehörte Titel")
    playlist["smart_playlist_data"].update(limit_type=unit, limit_value=value)
    assert [r["track_id"] for r in evaluate(playlist, rows())] == expected


def test_longest_applies_limit_after_duration_order():
    playlist = preset("Längste Titel")
    playlist["smart_playlist_data"].update(check_limits=True, limit_value=1, limit_sort=3)
    assert [r["track_id"] for r in evaluate(playlist, rows())] == [4]


def test_nested_rules_and_dependencies_roundtrip_to_native_rules(tmp_path):
    store = LocalPlaylistStore(tmp_path / "playlists.db")
    base = store.save({"Title": "Auswahl", "local_paths": ["track1.mp3", "track3.mp3"]})
    playlist = preset("Regeln")
    playlist["smart_playlist_data"].update(check_rules=True, check_limits=False, match_checked_only=True)
    playlist["smart_playlist_rules"]["rules"] = [
        {"field_id": 0x28, "action_id": 1, "from_value": base["playlist_id"]},
        {"header_bytes": bytes(40), "group": {"conjunction": "OR", "rules": [
            {"field_id": 0x08, "action_id": 0x01000002, "string_value": "Rock"},
            {"field_id": 0x16, "action_id": 0x10, "from_value": 2}]}}]
    saved = store.save(playlist, rows())
    reloaded = next(item for item in store.all() if item["playlist_id"] == saved["playlist_id"])
    assert reloaded["smart_playlist_rules"] == saved["smart_playlist_rules"]
    payloads = transfer_payloads(saved, rows(), store.all())
    assert [p["playlist_id"] for p in payloads] == [base["playlist_id"], saved["playlist_id"]]
    assert payloads[-1]["items"] == [{"source_path": "track1.mp3"}]
    blob50 = write_mhod50(prefs_from_parsed(payloads[-1]["smart_playlist_data"]))
    blob51 = write_mhod51(rules_from_parsed(payloads[-1]["smart_playlist_rules"]))
    native = dict(saved,
                  smart_playlist_data=_parse_mhod50(blob50, MHOD_HEADER_SIZE, len(blob50) - MHOD_HEADER_SIZE),
                  smart_playlist_rules=_parse_mhod51(blob51, MHOD_HEADER_SIZE, len(blob51) - MHOD_HEADER_SIZE))
    assert [r["track_id"] for r in evaluate(native, rows(), store.all())] == [1]
    assert native["smart_playlist_data"]["live_update"]


def test_missing_and_cyclic_playlist_dependencies_fail_explicitly():
    playlist = preset("Regeln")
    playlist.update(playlist_id=1)
    playlist["smart_playlist_data"]["check_rules"] = True
    playlist["smart_playlist_rules"]["rules"] = [{"field_id": 0x28, "action_id": 0x02000001, "from_value": 2}]
    with pytest.raises(ValueError, match="fehlt"):
        evaluate(playlist, rows())
    other = copy.deepcopy(playlist)
    other["playlist_id"] = 2
    other["smart_playlist_rules"]["rules"][0]["from_value"] = 1
    with pytest.raises(ValueError, match="Zirkelbezug"):
        transfer_payloads(playlist, rows(), [playlist, other])


def test_device_builder_updates_dependency_chain_before_dependent_playlist():
    from iopenpod.itunesdb_writer.mhyp_writer import PlaylistInfo
    from iopenpod.sync._playlist_builder import _reevaluate_live_update
    from iopenpod.sync.spl_evaluator import spl_update
    data = preset("Meistgehörte Titel")
    data["smart_playlist_data"]["limit_value"] = 1
    base = PlaylistInfo(name="Base", playlist_id=11, track_ids=[],
                        smart_prefs=prefs_from_parsed(data["smart_playlist_data"]), smart_rules=rules_from_parsed(data["smart_playlist_rules"]))
    def reference(key, target):
        return PlaylistInfo(name=str(key), playlist_id=key, track_ids=[],
                            smart_prefs=prefs_from_parsed(dict(live_update=True, check_rules=True)),
                            smart_rules=rules_from_parsed({"conjunction": "AND", "rules": [{"field_id": 0x28, "action_id": 1, "from_value": target}]}))
    middle, end = reference(12, 11), reference(13, 12)
    _reevaluate_live_update([end, middle, base], [], {1, 2, 3, 4}, rows(), spl_update, None)
    assert end.track_ids == middle.track_ids == base.track_ids == [4]
