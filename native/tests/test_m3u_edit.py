from pathlib import Path

import pytest

from iopenpod.application.m3u_edit import edit_m3u


def test_membership_edit_preserves_missing_files_streams_comments_and_encoding(tmp_path):
    playlist = tmp_path / "Meine Liste.m3u8"
    audio = tmp_path / "Track.wav"
    audio.write_bytes(b"audio")
    other = tmp_path / "Neu.wav"
    other.write_bytes(b"other")
    content = "#EXTM3U\r\n#Kommentar ä\r\n#EXTINF:30,Track\r\nTrack.wav\r\n#EXTINF:40,Fehlt\r\nfehlt.wav\r\nhttps://example.org/radio\r\n"
    playlist.write_bytes(b"\xef\xbb\xbf" + content.encode("utf-8"))
    paths = edit_m3u(playlist, remove=[audio], add=[other, other])
    expected = content.replace("#EXTINF:30,Track\r\nTrack.wav\r\n", "") + str(other) + "\r\n"
    assert playlist.read_bytes() == b"\xef\xbb\xbf" + expected.encode("utf-8")
    assert list(map(Path, paths)) == [tmp_path / "fehlt.wav", other]
    assert audio.read_bytes() == b"audio"


def test_legacy_encoding_failure_does_not_change_playlist(tmp_path):
    playlist = tmp_path / "Legacy.m3u"
    original = b"#Comment \xe4\nmissing.mp3\n"
    playlist.write_bytes(original)
    audio = tmp_path / "日本.wav"
    audio.write_bytes(b"audio")
    with pytest.raises(ValueError, match="Zeichenkodierung"):
        edit_m3u(playlist, add=[audio])
    assert playlist.read_bytes() == original


def test_atomic_replace_failure_keeps_original_and_cleans_temporary(tmp_path, monkeypatch):
    playlist = tmp_path / "Playlist.m3u"
    playlist.write_bytes(b"missing.mp3\n")
    audio = tmp_path / "Track.wav"
    audio.write_bytes(b"audio")
    def denied(*args):
        raise PermissionError("locked")
    monkeypatch.setattr("iopenpod.application.m3u_edit.os.replace", denied)
    with pytest.raises(PermissionError):
        edit_m3u(playlist, add=[audio])
    assert playlist.read_bytes() == b"missing.mp3\n"
    assert not list(tmp_path.glob(".podsync-playlist-*"))
