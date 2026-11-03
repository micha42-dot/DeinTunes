import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import pytest
from PyQt6.QtCore import QThread
from PyQt6.QtWidgets import QApplication, QWidget

from iopenpod.gui.widgets.subscriptionImport import SubscriptionImport
from iopenpod.podcasts.local_store import LocalSubscriptionStore
from iopenpod.podcasts.models import PodcastFeed


@pytest.fixture
def feed_server():
    gate, lock = threading.Event(), threading.Lock()
    state = {"active": 0, "peak": 0, "paths": []}

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_GET(self):
            with lock:
                state["active"] += 1
                state["peak"] = max(state["peak"], state["active"])
                state["paths"].append(self.path)
            try:
                gate.wait(15)
                if self.path == "/feed/3":
                    self.send_error(503, "Feed unavailable")
                    return
                data = (f'<rss version="2.0"><channel><title>Show {self.path}</title>'
                        '<item><title>Episode</title><guid>episode</guid>'
                        '<enclosure url="http://127.0.0.1/audio.mp3" type="audio/mpeg" length="10"/>'
                        '</item></channel></rss>').encode()
                self.send_response(200)
                self.send_header("Content-Type", "application/rss+xml")
                self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                self.wfile.write(data)
            finally:
                with lock:
                    state["active"] -= 1

    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    try:
        yield f"http://127.0.0.1:{server.server_port}", gate, state
    finally:
        gate.set()
        server.shutdown()
        server.server_close()
        thread.join()


def make_import(qtbot, tmp_path, base):
    owner = QWidget()
    qtbot.addWidget(owner)
    owner._store = LocalSubscriptionStore(root=tmp_path / "store")
    owner._refresh_feed_list = lambda: None
    path = tmp_path / "feeds.opml"
    path.write_text('<opml><body>' + ''.join(
        f'<outline text="Show {i}" xmlUrl="{base}/feed/{i}"/>' for i in range(8)
    ) + '</body></opml>', encoding="utf-8")
    dialog = SubscriptionImport(owner, str(path))
    qtbot.addWidget(dialog)
    qtbot.waitUntil(lambda: not dialog._busy, timeout=10000)
    assert dialog.table.rowCount() == 8
    return dialog, owner


def test_import_fetches_concurrently_and_persists_real_feeds(qtbot, tmp_path, feed_server, monkeypatch):
    base, gate, state = feed_server
    dialog, owner = make_import(qtbot, tmp_path, base)
    saves = []
    original = owner._store.add_feeds

    def save(feeds):
        assert QThread.currentThread() is QApplication.instance().thread()
        saves.append(len(feeds))
        return original(feeds)

    monkeypatch.setattr(owner._store, "add_feeds", save)
    dialog.start_import()
    try:
        qtbot.waitUntil(lambda: state["active"] == 4, timeout=10000)
        assert dialog._busy  # GUI continues processing while all four requests wait.
    finally:
        gate.set()
    qtbot.waitUntil(lambda: not dialog._busy, timeout=15000)
    assert state["peak"] == 4
    assert len(state["paths"]) == 8
    assert dialog._added == 7
    assert len(dialog._errors) == 1 and "/feed/3" in dialog._errors[0]
    assert dialog.progress.value() == 8
    restored = LocalSubscriptionStore(root=tmp_path / "store").load()
    assert len(restored) == 7 and all(len(feed.episodes) == 1 for feed in restored)
    assert sum(saves) == 7 and len(saves) < 7


def test_cancel_stops_queue_and_does_not_persist_late_results(qtbot, tmp_path, feed_server):
    base, gate, state = feed_server
    dialog, owner = make_import(qtbot, tmp_path, base)
    owner._store.add_feed(PodcastFeed(feed_url=base + "/existing", title="Keep me"))
    dialog.start_import()
    try:
        qtbot.waitUntil(lambda: state["active"] == 4, timeout=10000)
        dialog.reject()
    finally:
        gate.set()
    qtbot.waitUntil(lambda: not dialog._busy, timeout=15000)
    assert len(state["paths"]) == 4
    assert dialog._added == 0
    assert [feed.title for feed in owner._store.get_feeds()] == ["Keep me"]


def test_batch_import_preserves_existing_and_rolls_back_failed_save(tmp_path, monkeypatch):
    store = LocalSubscriptionStore(root=tmp_path)
    existing = PodcastFeed(feed_url="https://example.test/feed", title="Keep title")
    store.add_feed(existing)
    assert store.add_feeds([PodcastFeed(feed_url="https://EXAMPLE.test/feed", title="Replacement")]) == set()
    before = (tmp_path / "subscriptions.json").read_bytes()

    def fail_save():
        raise OSError("Disk full")

    monkeypatch.setattr(store, "save", fail_save)
    with pytest.raises(OSError, match="Disk full"):
        store.add_feeds([PodcastFeed(feed_url="https://example.test/new")])
    assert store.get_feeds() == [existing]
    assert (tmp_path / "subscriptions.json").read_bytes() == before


def test_display_artwork_reuses_persistent_cache_offline(tmp_path, monkeypatch):
    import hashlib
    import io

    from PIL import Image

    from iopenpod.podcasts import artwork

    url = "https://example.test/cover.jpg"
    feed = PodcastFeed(feed_url="https://example.test/rss", artwork_url=url)
    store = LocalSubscriptionStore(root=tmp_path)
    store.add_feed(feed)
    # A real previously downloaded JPEG, found by the cache's stable URL key.
    image = io.BytesIO()
    Image.new("RGB", (64, 64), "blue").save(image, "JPEG")
    key = hashlib.sha256(f"{feed.feed_url}|{url}".encode()).hexdigest()[:24]
    cache = tmp_path / "artwork-cache" / f"{key}.jpg"
    cache.parent.mkdir()
    cache.write_bytes(image.getvalue())

    def no_network(*args, **kwargs):
        pytest.fail("Cached cover must not be fetched again")

    monkeypatch.setattr(artwork.requests, "get", no_network)
    reloaded = LocalSubscriptionStore(root=tmp_path)
    assert reloaded.load_display_artwork(url) == image.getvalue()
