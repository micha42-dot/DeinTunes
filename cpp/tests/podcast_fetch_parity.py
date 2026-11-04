"""Compare feed retrieval with the retained Python reference.

Two halves: the content-encoding decoder is checked directly against
``feed_parser._decode_feed_bytes``, and ``fetch_feed`` is compared over HTTP
against a local server that reproduces the misbehaving servers the reference
was written for (gzip advertised but plain bytes sent, empty bodies, redirects).
"""

import argparse
import gzip
import json
import os
import subprocess
import sys
import threading
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))

RSS = b"""<?xml version="1.0" encoding="UTF-8"?>
<rss version="2.0" xmlns:itunes="http://www.itunes.com/dtds/podcast-1.0.dtd">
<channel>
<title>Abgleich Sendung</title>
<language>de-de</language>
<itunes:author>Redaktion</itunes:author>
<itunes:category text="Technik"/>
<itunes:image href="https://example.invalid/cover.jpg?jpg"/>
<item>
<title>Folge A</title>
<guid>fx-1</guid>
<pubDate>Mon, 05 Feb 2024 10:00:00 GMT</pubDate>
<itunes:duration>05:30</itunes:duration>
<enclosure url="https://example.invalid/fx1.mp3" type="audio/mpeg" length="4321"/>
</item>
<item>
<title>Folge B</title>
<guid>fx-2</guid>
<pubDate>Tue, 06 Feb 2024 10:00:00 GMT</pubDate>
<itunes:duration>600</itunes:duration>
<enclosure url="https://example.invalid/fx2.mp3" type="audio/mpeg" length="99"/>
</item>
</channel>
</rss>
"""

ENTRYLESS = b'<?xml version="1.0"?><rss version="2.0"><channel><title>Leer</title></channel></rss>'

ROUTES = {
    "/plain.xml": (200, RSS, "", {}),
    "/gzip.xml": (200, gzip.compress(RSS), "gzip", {}),
    "/deflate.xml": (200, zlib.compress(RSS), "deflate", {}),
    "/lying.xml": (200, RSS, "gzip", {}),
    "/multimember.xml": (200, gzip.compress(RSS[:60]) + gzip.compress(RSS[60:]), "gzip", {}),
    "/entryless.xml": (200, ENTRYLESS, "", {}),
    "/broken.xml": (200, b"not a feed <<<", "", {}),
    "/empty.xml": (200, b"", "", {}),
    "/missing": (404, b"gone", "", {}),
    "/redirect": (302, b"", "", {"Location": "/plain.xml"}),
}


class Handler(BaseHTTPRequestHandler):
    # One response per connection keeps the harness free of keep-alive races.
    protocol_version = "HTTP/1.0"

    def handle_error(self, *_args):  # clients closing early are expected
        pass

    def do_GET(self):  # noqa: N802 - http.server naming
        route = ROUTES.get(self.path.split("?")[0])
        if route is None:
            route = (404, b"unknown route", "", {})
        status, body, encoding, headers = route
        self.send_response(status)
        self.send_header("Content-Type", "application/rss+xml")
        self.send_header("Content-Length", str(len(body)))
        if encoding:
            self.send_header("Content-Encoding", encoding)
        for key, value in headers.items():
            self.send_header(key, value)
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *_args):
        pass


def run(executable: Path, *arguments) -> str:
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)  # the probe links Qt, so PATH stays inherited
    result = subprocess.run([str(executable), *map(str, arguments)], capture_output=True,
                            text=True, encoding="utf-8", env=env, timeout=180)
    assert result.returncode == 0, result.stderr
    return result.stdout.strip()


def main():
    import feedparser
    from iopenpod.podcasts.feed_parser import _decode_feed_bytes, fetch_feed

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)

    # ── Content-Encoding handling ────────────────────────────────────────
    raw_deflate = zlib.compressobj(9, zlib.DEFLATED, -15)
    raw_deflate_body = raw_deflate.compress(RSS) + raw_deflate.flush()
    decode_cases = {
        "gzip": (gzip.compress(RSS), "gzip"),
        "gzip-upper": (gzip.compress(RSS), "GZIP"),
        "gzip-plain-body": (RSS, "gzip"),
        "gzip-trailing": (gzip.compress(RSS) + b"junk", "gzip"),
        "gzip-members": (gzip.compress(RSS[:60]) + gzip.compress(RSS[60:]), "gzip"),
        "gzip-wins-over-deflate": (gzip.compress(RSS), "deflate, gzip"),
        "deflate": (zlib.compress(RSS), "deflate"),
        "deflate-trailing": (zlib.compress(RSS) + b"junk", "deflate"),
        "deflate-raw-stream": (raw_deflate_body, "deflate"),
        "identity": (RSS, ""),
        "unsupported": (RSS, "br"),
        "empty": (b"", "gzip"),
    }
    for name, (payload, encoding) in decode_cases.items():
        native = run(executable, "--decode", encoding, payload.hex())
        assert native == _decode_feed_bytes(payload, encoding).hex(), name

    # ── Parsing gate, exactly "bozo and no entries" ──────────────────────
    gate_cases = [RSS, ENTRYLESS, b"not a feed <<<", b"<rss><channel></chan", b""]
    for payload in gate_cases:
        parsed = feedparser.parse(payload)
        expected = not (parsed.bozo and not parsed.entries)
        native = json.loads(run(executable, "--body", payload.hex()))
        assert native["ok"] is expected, (payload[:32], native, parsed.bozo)

    # ── Live retrieval against the local server ──────────────────────────
    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    base = f"http://127.0.0.1:{server.server_address[1]}"
    compared = 0
    try:
        for route in ROUTES:
            url = base + route
            reference = {"ok": True}
            try:
                feed = fetch_feed(url)
            except Exception:  # noqa: BLE001 - the reference raises several types
                reference = {"ok": False}
            else:
                reference.update(title=feed.title, author=feed.author, artwork=feed.artwork_url,
                                 guids=[episode.guid for episode in feed.episodes],
                                 refreshed=feed.last_refreshed > 1.7e9)
            native = json.loads(run(executable, "--fetch", url))
            assert native["ok"] is reference["ok"], (route, native, reference)
            if reference["ok"]:
                assert native["title"] == reference["title"], (route, native, reference)
                assert native["author"] == reference["author"], (route, native, reference)
                assert native["artwork_url"] == reference["artwork"], (route, native, reference)
                assert native["guids"] == reference["guids"], (route, native, reference)
                assert native["refreshed"] is True, (route, native)
            compared += 1
    finally:
        server.shutdown()
        server.server_close()

    print(json.dumps({"ok": True, "decode_cases": len(decode_cases), "gate_cases": len(gate_cases),
                      "http_cases": compared, "reference": "feed_parser.fetch_feed",
                      "transport": "local-http", "device_writes": False}))


if __name__ == "__main__":
    main()
