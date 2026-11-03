from pathlib import Path
from iopenpod.itunesdb_writer.mhit_writer import TrackInfo
from iopenpod.sync.contracts import SyncPlan, SyncItem, SyncAction
from iopenpod.sync.mapping import MappingFile
from iopenpod.sync.sync_executor import SyncExecutor, _SyncContext


def test_database_commit_preserves_device_play_counts_without_services(
    monkeypatch,
    tmp_path: Path,
) -> None:
    import iopenpod.sync.sync_executor as sync_executor

    ctx = _SyncContext(plan=SyncPlan(to_sync_playcount=[SyncItem(action=SyncAction.SYNC_PLAYCOUNT)]),
                       mapping=MappingFile(), progress_callback=None, dry_run=False,
                       write_back_to_pc=False, _is_cancelled=None)
    ctx.plan.to_sync_playcount[0].db_track_id = 123
    ctx.plan.to_sync_playcount[0].ipod_track = {"play_count_2": 3}
    track = TrackInfo(title="Song", location=":iPod_Control:Music:F00:ABCD.mp3")
    track.db_track_id = 123
    track.play_count = 7
    track.play_count_2 = 3
    ctx.tracks_by_db_track_id[123] = track
    executor = SyncExecutor(tmp_path)

    def fake_write_database_commit(_ipod_path, payload, **_kwargs):
        assert payload.all_tracks[0].play_count == 7
        assert payload.all_tracks[0].play_count_2 == 3
        return True

    monkeypatch.setattr(sync_executor, "write_database_commit", fake_write_database_commit)
    monkeypatch.setattr(executor, "_backpatch_new_tracks", lambda ctx: None)
    monkeypatch.setattr(executor.mapping_manager, "save", lambda mapping: None)
    monkeypatch.setattr(executor, "_update_podcast_subscriptions", lambda ctx: None)
    monkeypatch.setattr(executor, "_clear_gui_cache", lambda ctx: None)
    monkeypatch.setattr(
        sync_executor,
        "apply_itunes_protections_from_tracks",
        lambda *_args, **_kwargs: None,
    )
    monkeypatch.setattr(
        executor,
        "_build_and_evaluate_playlists",
        lambda ctx, tracks: ("iPod", None, [], "iPod", None, [], []),
    )
    monkeypatch.setattr(sync_executor, "read_photo_db", lambda path: None)
    monkeypatch.setattr(executor, "_delete_playcounts_file", lambda: None)

    executor._execute_write_and_finalize(ctx)

    assert track.play_count == 7
    assert track.play_count_2 == 3
    assert ctx.plan.to_sync_playcount[0].ipod_track["play_count_2"] == 3
