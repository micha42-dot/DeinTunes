"""Exact playlist limits must not lose a fitting track to floating-point rounding."""

import pytest
from iopenpod.application.local_playlists import evaluate
from iopenpod.itunesdb_writer.mhod_spl_writer import SmartPlaylistPrefs, SmartPlaylistRules
from iopenpod.sync.spl_evaluator import spl_update


@pytest.mark.parametrize("limit_type, count", [(1, 60), (4, 3600)])
def test_exact_time_boundary_includes_every_one_second_track(limit_type, count):
    rows = [{"track_id": n + 1, "Title": str(n), "length": 1000} for n in range(count)]
    prefs = SmartPlaylistPrefs(check_rules=False, check_limits=True, limit_type=limit_type, limit_sort=3, limit_value=1)
    assert len(spl_update(prefs, SmartPlaylistRules(), rows)) == count


def test_oversized_track_is_skipped_without_losing_later_fitting_tracks():
    rows = [{"track_id": n + 1, "Title": str(n), "length": length} for n, length in enumerate((61000, 30000, 30000))]
    prefs = SmartPlaylistPrefs(check_rules=False, check_limits=True, limit_type=1, limit_sort=3, limit_value=1)
    assert spl_update(prefs, SmartPlaylistRules(), rows) == [2, 3]


def test_longest_local_playlist_uses_the_same_exact_budget():
    rows = [{"track_id": n + 1, "length": 1000, "_path": f"clip-{n}.mp3"} for n in range(60)]
    playlist = {"playlist_id": 42, "local_order": "longest", "smart_playlist_data": {"check_rules": False, "check_limits": True, "limit_type": 1, "limit_value": 1}, "smart_playlist_rules": {"conjunction": 0, "rules": []}}
    assert len(evaluate(playlist, rows, refresh=True)) == 60
