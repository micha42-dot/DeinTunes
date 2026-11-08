"""Compare episode downloads with the retained Python reference.

The naming helpers are checked directly against ``downloader._safe_filename``
and ``downloader._ext_from_content_type``. The transfer itself runs against a
local server for both clients: same bytes, same resume point, same refusals.
Interleaving proves the partial file and its manifest stay usable across
implementations.
"""

import argparse
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))

PAYLOAD = bytes(("abc" * 7000)[:20000], "ascii")


class Server(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"

    body = PAYLOAD
    etag = '"v1"'
    content_type = "audio/mpeg"
    content_encoding = ""
    status = 200
    truncate_at = -1
    supports_ranges = True
    requests = 0
    last_range = ""
    last_if_range = ""

    def do_GET(self):  # noqa: N802 - http.server naming
        type(self).requests += 1
        rng = self.headers.get("Range", "")
        if_range = self.headers.get("If-Range", "")
        type(self).last_range, type(self).last_if_range = rng, if_range
        body, status = self.body, self.status
        first, last = 0, len(body) - 1
        partial = False
        if status == 200 and rng.startswith("bytes=") and self.supports_ranges:
            requested = int(rng[6:].split("-")[0] or 0)
            if requested >= len(body):
                status = 416
            elif if_range in (self.etag, ""):
                # A different If-Range would mean a changed representation, and
                # then the whole body has to be sent again (first stays 0).
                status, partial, first = 206, True, requested
        chunk = body[first:last + 1] if status in (200, 206) else b""
        announced = len(chunk)
        if self.truncate_at >= 0:
            chunk = chunk[:self.truncate_at]
        self.send_response(status)
        self.send_header("Content-Type", self.content_type)
        self.send_header("ETag", self.etag)
        if self.content_encoding:
            self.send_header("Content-Encoding", self.content_encoding)
        if self.supports_ranges:
            self.send_header("Accept-Ranges", "bytes")
        if status in (206, 416):
            self.send_header("Content-Range", f"bytes {first}-{last}/{len(body)}")
        self.send_header("Content-Length", str(announced if status != 416 else 0))
        self.end_headers()
        self.wfile.write(chunk)

    def log_message(self, *_args):
        pass

    def handle_error(self, *_args):
        pass


def run(executable: Path, *arguments, stdin_text=None) -> str:
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    result = subprocess.run([str(executable), *map(str, arguments)], capture_output=True,
                            text=True, encoding="utf-8", env=env, timeout=300,
                            input=stdin_text)
    return result.stdout.strip()


CONTENT_TYPES = ["audio/mpeg", "audio/mpeg; charset=UTF-8", "AUDIO/MP4", "audio/x-m4a",
                 "audio/x-m4b", "audio/ogg", "audio/opus", "audio/aac", "audio/flac",
                 "audio/wav", "audio/x-wav", "audio/mp3", "audio/m4a", "text/html", ""]

# (guid, title, feed, url): the file is "Feed - Title"; empty titles fall
# back to the GUID. No tabs: the probe protocol is tab separated.
NAMES = [(("ep-1", "Erste Folge", "Tagesschau"), "https://example.invalid/ep-1.mp3"),
         (("guid-2", "", ""), "https://h/a/b%20c.M4A?x=1"),
         ((("x" * 130), ("y" * 130), "Show"), "https://h/a.php"),
         ((("ep.4", "", "")), ""),
         ((("a-b", "T-S-T", "S-H-O-W"), "https://h/x/a.b.C?y=1#frag")),
         (((".hidden", "", "")), "https://h/.mp3"),
         ((("gg-1", "Titel G", "Feed G"), "https://h/a.opus")),
         ((("slug_9-1.2", "Folge 9", "Reihe"), "https://h/no-extension")),
         ((("planlos?", "", "")), "https://h/"),
         ]


def naming_parity(executable: Path):
    from iopenpod.podcasts.downloader import _ext_from_content_type, _safe_filename
    from iopenpod.podcasts.models import PodcastEpisode

    requests = ["ext\t" + content_type for content_type in CONTENT_TYPES]
    requests += [f"name\t{guid}\t{title}\t{feed}\t{url}" for (guid, title, feed), url in NAMES]
    lines = run(executable, "--probe", stdin_text="\n".join(requests) + "\n").split("\n")
    assert len(lines) == len(requests), (len(lines), len(requests))

    for content_type, line in zip(CONTENT_TYPES, lines, strict=False):
        assert json.loads(line)["ext"] == _ext_from_content_type(content_type), content_type
    for (ids, url), line in zip(NAMES, lines[len(CONTENT_TYPES):], strict=True):
        guid, title, feed = ids
        answer = json.loads(line)
        episode = PodcastEpisode(guid=guid, title=title, audio_url=url)
        assert answer["filename"] == _safe_filename(episode, feed), (ids, answer, _safe_filename(episode, feed))
        expected = hashlib.sha256((guid + "\n" + url).encode()).hexdigest()[:32]
        assert answer["identity"] == expected, (guid, answer["identity"], expected)
    return len(requests)


def reference_download(guid, url, directory, title="", feed=""):
    from iopenpod.podcasts.models import PodcastEpisode
    from iopenpod.podcasts.resumable_download import download_local_episode

    episode = PodcastEpisode(guid=guid, title=title, audio_url=url)
    try:
        path = Path(download_local_episode(episode, str(directory), feed_title=feed))
    except Exception as error:  # noqa: BLE001 - the reference raises several types
        return {"ok": False, "error": str(error)}
    return {"ok": True, "name": path.name, "bytes": path.read_bytes(), "status": episode.status,
            "episode_size": episode.size_bytes}


def native_download(executable: Path, guid, url, directory, title="", feed=""):
    answer = json.loads(run(executable, "--download", url, directory, guid, title, feed) or "{}")
    if answer.get("ok"):
        path = directory / answer["name"]
        answer["bytes"] = path.read_bytes()
        assert answer["size"] == len(answer["bytes"]), answer
    return answer


def fresh(base: Path, name: str) -> Path:
    directory = base / name
    directory.mkdir(parents=True, exist_ok=True)
    return directory


def seed_resume(directory: Path, guid: str, url: str, validator: str, have: int) -> None:
    identity = hashlib.sha256((guid + "\n" + url).encode()).hexdigest()[:32]
    (directory / f".podsync-{identity}.part").write_bytes(PAYLOAD[:have])
    (directory / f".podsync-{identity}.json").write_text(json.dumps({"validator": validator}),
                                                         encoding="utf-8")


def download_parity(executable: Path, base: Path) -> int:
    from iopenpod.podcasts.models import STATUS_DOWNLOADED

    server = ThreadingHTTPServer(("127.0.0.1", 0), Server)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    url = f"http://127.0.0.1:{server.server_address[1]}/episode.mp3"
    compared = 0
    try:
        def both(guid, case, title="Folge", feed="Reihe"):
            native = native_download(executable, guid, url, fresh(base, "native-" + case), title, feed)
            reference = reference_download(guid, url, fresh(base, "python-" + case), title, feed)
            assert native["ok"] is True and reference["ok"] is True, (case, native, reference)
            assert native["name"] == reference["name"], (case, native["name"], reference["name"])
            assert native["bytes"] == reference["bytes"], case
            assert native["status"] == reference["status"] == STATUS_DOWNLOADED, case
            assert native["episode_size"] == reference["episode_size"] == len(PAYLOAD), case
            return native, reference

        both("fx-1", "fresh")
        compared += 1

        # The Content-Type decides the extension, not the URL.
        Server.content_type = "audio/mp4"
        native, reference = both("fx-2", "content-type")
        assert native["name"] == "Reihe_-_Folge.m4a" and reference["name"] == "Reihe_-_Folge.m4a", (native, reference)
        Server.content_type = "audio/mpeg"
        compared += 1

        # Resuming continues at the size of the partial file on both sides.
        for guid, case in (("fx-3", "native-resume"), ("fx-4", "python-resume")):
            directory = fresh(base, case)
            seed_resume(directory, guid, url, '"v1"', 5000)
            Server.last_range = ""
            if case.startswith("native"):
                answer = native_download(executable, guid, url, directory)
            else:
                answer = reference_download(guid, url, directory)
            assert answer["ok"] is True, (case, answer)
            assert answer["bytes"] == PAYLOAD, case
            assert Server.last_range == "bytes=5000-", (case, Server.last_range)
            compared += 1

        # A changed representation restarts instead of concatenating versions.
        for index, side in enumerate(("native", "python")):
            guid = f"fx-5{index}"
            directory = fresh(base, side + "-changed")
            seed_resume(directory, guid, url, '"old"', 5000)
            Server.etag = '"new"'
            if side == "native":
                answer = native_download(executable, guid, url, directory)
            else:
                answer = reference_download(guid, url, directory)
            Server.etag = '"v1"'
            assert answer["ok"] is True, (side, answer)
            assert answer["bytes"] == PAYLOAD, (side, len(answer.get("bytes", b"")))
            compared += 1

        # Interleaved: a native interrupted transfer is resumed by the reference.
        directory = fresh(base, "interleaved")
        Server.truncate_at = 5000
        interrupted = native_download(executable, "fx-6", url, directory)
        Server.truncate_at = -1
        assert interrupted["ok"] is False, interrupted
        assert interrupted["error"] == "Der Download ist unvollständig und kann erneut fortgesetzt werden."
        assert list(directory.glob(".podsync-*.part")) and list(directory.glob(".podsync-*.json")), \
            "The interrupted transfer must leave the partial file and its manifest"
        Server.last_range = ""
        finished = reference_download("fx-6", url, directory)
        assert finished["ok"] is True, finished
        assert finished["bytes"] == PAYLOAD
        assert Server.last_range == "bytes=5000-", Server.last_range
        compared += 1

        # Refusals.
        Server.status = 404
        native = native_download(executable, "fx-7", url, fresh(base, "native-missing"))
        reference = reference_download("fx-7", url, fresh(base, "python-missing"))
        Server.status = 200
        assert native["ok"] is False and reference["ok"] is False, (native, reference)
        compared += 1

        Server.content_encoding = "gzip"
        native = native_download(executable, "fx-8", url, fresh(base, "native-encoding"))
        reference = reference_download("fx-8", url, fresh(base, "python-encoding"))
        Server.content_encoding = ""
        assert native["ok"] is False and reference["ok"] is False, (native, reference)
        assert native["error"] == reference["error"], (native, reference)
        compared += 1
    finally:
        server.shutdown()
        server.server_close()
    return compared


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)
    naming_cases = naming_parity(executable)
    with tempfile.TemporaryDirectory(prefix="deintunes-poddownload-") as folder:
        downloads = download_parity(executable, Path(folder))
    print(json.dumps({"ok": True, "naming_cases": naming_cases, "download_cases": downloads,
                      "reference": "resumable_download.py", "transport": "local-http",
                      "interleaved_resume": True, "device_writes": False}))


if __name__ == "__main__":
    main()
