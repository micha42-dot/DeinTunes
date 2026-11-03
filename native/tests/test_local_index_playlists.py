"""Real local scans, cache invalidation, and native smart-rule evaluation."""
import wave
from unittest.mock import patch

from iopenpod.application.local_index import IndexedPCLibrary, MediaIndex
from iopenpod.application.local_playlists import LocalPlaylistStore, device_payload, evaluate, preset
from iopenpod.sync.pc_library import PCLibrary


def test_index_survives_reopen_and_rereads_only_changed_audio(tmp_path):
    media = tmp_path / "music"
    media.mkdir()
    audio = media / "one.wav"

    def write_audio(seconds):
        with wave.open(str(audio), "wb") as stream:
            stream.setnchannels(1)
            stream.setsampwidth(2)
            stream.setframerate(8000)
            stream.writeframes(b"\0\0" * 8000 * seconds)

    write_audio(1)
    path = tmp_path / "index.sqlite3"
    index = MediaIndex(path)
    try:
        library = IndexedPCLibrary([str(media)], index)
        tracks = list(library.scan())
        assert tracks[0].duration_ms == 1000
        index.snapshot([str(media)], tracks)
        added = index.facts()[index.key(audio)]["date_added_unix"]
    finally:
        index.close()
    index = MediaIndex(path)
    try:
        assert index.restore([str(media)])[0].title == tracks[0].title
        library = IndexedPCLibrary([str(media)], index)
        with patch.object(PCLibrary, "_read_track", side_effect=AssertionError("unchanged audio must use cache")):
            assert len(list(library.scan())) == 1
        write_audio(2)
        updated = list(library.scan())
        assert updated[0].duration_ms == 2000
        index.snapshot([str(media)], updated)
        assert index.facts()[index.key(audio)]["date_added_unix"] == added
    finally:
        index.close()


def test_saved_rules_use_native_evaluator_and_survive_reopen(tmp_path):
    rows = [
        {"track_id": 1, "Title": "Song", "play_count_1": 9, "length": 1000, "media_type": 1, "podcast_flag": 0, "date_added": 100, "_path": "song.mp3"},
        {"track_id": 2, "Title": "Episode", "play_count_1": 1, "length": 2000, "media_type": 4, "podcast_flag": 1, "date_added": 200, "_path": "episode.mp3"},
    ]
    store = LocalPlaylistStore(tmp_path / "playlists.sqlite3")
    saved = store.save(preset("Zuletzt geladene Podcasts"))
    reloaded = LocalPlaylistStore(store.path).all()[0]
    assert reloaded == saved
    matches = evaluate(reloaded, rows)
    assert [row["track_id"] for row in matches] == [2]
    payload = device_payload(reloaded, matches)
    assert payload["smart_playlist_data"]["live_update"]
    assert payload["smart_playlist_rules"] == saved["smart_playlist_rules"]
    assert payload["items"] == [{"source_path": "episode.mp3"}]
    assert [row["track_id"] for row in evaluate(preset("Meistgehörte Titel"), rows)] == [1, 2]
    longest = preset("Längste Titel")
    assert [row["track_id"] for row in evaluate(longest, rows)] == [2, 1]
    assert not device_payload(longest, rows)["smart_playlist_data"]["live_update"]


def test_downloaded_podcast_metadata_is_indexed_without_a_music_root(tmp_path, monkeypatch):
    from iopenpod.application.local_playlists import library_rows
    from iopenpod.podcasts.local_store import LocalSubscriptionStore
    from iopenpod.podcasts.models import PodcastEpisode, PodcastFeed
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    audio = tmp_path / "episode.wav"
    with wave.open(str(audio), "wb") as stream:
        stream.setnchannels(1)
        stream.setsampwidth(2)
        stream.setframerate(44100)
        stream.writeframes(b"\0\0" * 44100)
    store = LocalSubscriptionStore(root=tmp_path / "podcasts")
    store.add_feed(PodcastFeed("https://example.invalid/feed", title="Show", episodes=[PodcastEpisode("episode", title="Episode", downloaded_path=str(audio), duration_seconds=1)]))
    rows = library_rows([], store)
    assert rows[0]["sample_rate_1"] == 44100
    assert rows[0]["media_type"] == 4
    index = MediaIndex()
    index.record_play(audio)
    index.set_checked([audio], False)
    index.close()
    rows = library_rows([], store)
    assert rows[0]["last_played"] > 0
    assert rows[0]["checked_flag"] == 1


def test_empty_podcast_library_does_not_require_a_download_directory(tmp_path, monkeypatch):
    from iopenpod.application.local_playlists import library_rows
    from iopenpod.podcasts.local_store import LocalSubscriptionStore
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    store = LocalSubscriptionStore(root=tmp_path / "not-created")
    assert library_rows([], store) == []
