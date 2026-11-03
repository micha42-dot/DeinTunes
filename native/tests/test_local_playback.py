from iopenpod.application.local_index import MediaIndex
from iopenpod.application.local_playback import PlaybackJournal


def test_progress_survives_restart_and_completion_counts_once(tmp_path):
    ticks = [0.0]
    db = tmp_path / "index.sqlite3"
    journal = PlaybackJournal(MediaIndex(db), lambda: ticks[0])
    assert journal.start("episode.mp3", resume=True) == 0
    for second in range(1, 26):
        ticks[0] = second
        journal.update(second * 1000, 60000, True)
    journal.close()
    journal = PlaybackJournal(MediaIndex(db), lambda: ticks[0])
    assert journal.start("episode.mp3", resume=True) == 25000
    for second in range(26, 61):
        ticks[0] = second
        journal.update(second * 1000, 60000, True)
    assert journal.finish()
    assert not journal.finish()
    fact = journal.index.facts()[MediaIndex.key("episode.mp3")]
    assert fact["local_plays"] == 1 and fact["last_played"] > 0
    assert journal.start("episode.mp3", resume=True) == 0
    journal.close()


def test_seeking_and_pausing_do_not_fabricate_listening(tmp_path):
    ticks = [0.0]
    journal = PlaybackJournal(MediaIndex(tmp_path / "index.sqlite3"), lambda: ticks[0])
    journal.start("song.mp3")
    ticks[0] = 120
    journal.update(0, 120000, False)
    journal.seek(119000)
    ticks[0] += 1
    journal.update(120000, 120000, True)
    assert not journal.finish()
    assert journal.index.facts()[MediaIndex.key("song.mp3")]["local_plays"] == 0
    journal.close()


def test_music_starts_at_beginning_and_switch_checkpoints_previous(tmp_path):
    journal = PlaybackJournal(MediaIndex(tmp_path / "index.sqlite3"))
    journal.start("song.mp3")
    journal.seek(15000)
    journal.start("other.mp3")
    assert journal.index.playback_state("song.mp3")["position"] == 15000
    assert journal.start("song.mp3") == 0
    journal.close()


def test_metadata_writer_does_not_block_playback_checkpoint(tmp_path, monkeypatch):
    from iopenpod.application.playback_store import PlaybackStore
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path))
    index = MediaIndex()
    journal = PlaybackJournal()
    try:
        index.connection.execute("BEGIN IMMEDIATE")
        journal.start("episode.mp3", resume=True)
        journal.seek(14000)
        journal.flush()
        reader = PlaybackStore()
        try:
            assert reader.playback_state("episode.mp3")["position"] == 14000
        finally:
            reader.close()
    finally:
        index.connection.rollback()
        index.close()
        journal.close()


def test_listening_history_is_in_local_metadata_backup(tmp_path, monkeypatch):
    from iopenpod.application.library_backup import apply_pending_restore, create_backup, read_backup, schedule_restore
    from iopenpod.application.playback_store import PlaybackStore
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    store = PlaybackStore()
    store.save_playback("episode.mp3", 14000, 60000, 12000, completed=True)
    backup = create_backup(tmp_path / "backup.zip")
    assert "playback.sqlite3" in read_backup(backup)
    store.save_playback("episode.mp3", 29000, 60000, 25000)
    store.close()
    schedule_restore(backup)
    apply_pending_restore()
    restored = PlaybackStore()
    try:
        assert restored.playback_state("episode.mp3")["position"] == 14000
        assert restored.facts()[restored.key("episode.mp3")]["local_plays"] == 1
    finally:
        restored.close()
