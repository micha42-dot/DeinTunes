"""Real HTTP streams and disk partials; no device access."""
import threading
from contextlib import contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import pytest

from iopenpod.podcasts.models import PodcastEpisode
from iopenpod.podcasts.resumable_download import download_local_episode


@contextmanager
def server(mode="range"):
    body = bytes(range(256)) * 2048
    requests = []

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_GET(self):
            offset = int(self.headers.get("Range", "bytes=0-")[6:-1])
            requests.append((offset, self.headers.get("If-Range")))
            changed = mode == "changed" and len(requests) > 1
            data = body[::-1] if changed else body
            etag = '"two"' if changed else '"one"'
            if offset and mode == "416":
                self.send_response(416)
                self.end_headers()
                return
            if mode == "ignore":
                offset = 0
            self.send_response(206 if offset else 200)
            if mode != "no-validator":
                self.send_header("ETag", etag)
            self.send_header("Content-Type", "audio/mpeg")
            self.send_header("Content-Length", str(len(data) - offset))
            if offset:
                start = offset + 1 if mode == "bad-range" else offset
                self.send_header("Content-Range", f"bytes {start}-{len(data)-1}/{len(data)}")
            self.end_headers()
            try:
                self.wfile.write(data[:131072] if mode == "truncated" and len(requests) == 1 else data[offset:])
            except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
                pass

    httpd = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    thread = threading.Thread(target=httpd.serve_forever, daemon=True)
    thread.start()
    try:
        yield f"http://127.0.0.1:{httpd.server_port}/episode.mp3", body, requests
    finally:
        httpd.shutdown()
        httpd.server_close()
        thread.join()


@pytest.mark.parametrize("mode", ["range", "ignore", "changed", "416", "no-validator"])
def test_cancel_restart_reuses_only_matching_representation(tmp_path, mode):
    with server(mode) as (url, data, requests):
        episode = PodcastEpisode(guid="resume", audio_url=url)
        token = threading.Event()
        token.is_cancelled = token.is_set

        def progress(done, total):
            if done >= 65536:
                token.set()

        with pytest.raises(RuntimeError, match="Abgebrochen"):
            download_local_episode(episode, str(tmp_path), progress, token)
        assert not list(tmp_path.glob("*.mp3"))
        partial = next(tmp_path.glob("*.part"))
        offset = partial.stat().st_size
        assert offset == 65536
        seen = []
        path = download_local_episode(episode, str(tmp_path), lambda done, total: seen.append((done, total)))
        from pathlib import Path
        assert Path(path).read_bytes() == (data[::-1] if mode == "changed" else data)
        assert requests[1] == ((0, None) if mode == "no-validator" else (offset, '"one"'))
        assert seen[0][0] == (offset if mode == "range" else 0)
        assert not list(tmp_path.glob("*.part"))
        assert episode.size_bytes == len(data)


def test_invalid_range_never_appends_to_partial(tmp_path):
    with server("bad-range") as (url, data, requests):
        episode = PodcastEpisode(guid="resume", audio_url=url)
        def interrupt(done, total):
            if done >= 65536:
                raise RuntimeError("interrupted")
        with pytest.raises(RuntimeError):
            download_local_episode(episode, str(tmp_path), interrupt)
        partial = next(tmp_path.glob("*.part"))
        before = partial.read_bytes()
        with pytest.raises(ValueError, match="Fortsetzungsbereich"):
            download_local_episode(episode, str(tmp_path))
        assert partial.read_bytes() == before
        assert not list(tmp_path.glob("*.mp3"))


def test_network_disconnect_keeps_partial_but_never_publishes_truncated_audio(tmp_path):
    import requests as http
    from pathlib import Path
    with server("truncated") as (url, data, requests):
        episode = PodcastEpisode(guid="disconnect", audio_url=url)
        with pytest.raises(http.RequestException):
            download_local_episode(episode, str(tmp_path))
        assert not list(tmp_path.glob("*.mp3"))
        offset = next(tmp_path.glob("*.part")).stat().st_size
        assert offset == 131072
        path = download_local_episode(episode, str(tmp_path))
        assert requests[1][0] == offset
        assert Path(path).read_bytes() == data
