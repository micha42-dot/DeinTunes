"""Verify the deployed C++ app and its SQLite driver without SDK/Python PATH entries."""

import argparse
import json
import os
import shutil
import subprocess
import tempfile
import threading
import uuid
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

FEED = b"""<?xml version="1.0" encoding="UTF-8"?>
<rss version="2.0"><channel><title>Laufzeitprobe</title>
<item><title>Folge</title><guid>runtime-1</guid>
<enclosure url="https://example.invalid/runtime.mp3" type="audio/mpeg" length="1"/></item>
</channel></rss>
"""


class FeedHandler(BaseHTTPRequestHandler):
    # One response per connection keeps the probe free of keep-alive races.
    protocol_version = "HTTP/1.0"

    def do_GET(self):  # noqa: N802 - http.server naming
        self.send_response(200)
        self.send_header("Content-Type", "application/rss+xml")
        self.send_header("Content-Length", str(len(FEED)))
        self.end_headers()
        self.wfile.write(FEED)

    def log_message(self, *_args):
        pass

    def handle_error(self, *_args):  # clients closing early are expected
        pass


def fetch_probe(executable, app, env):
    """The deployed app must reach a feed with its bundled Qt Network stack."""
    server = ThreadingHTTPServer(("127.0.0.1", 0), FeedHandler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        url = f"http://127.0.0.1:{server.server_address[1]}/feed.xml"
        process = subprocess.run([str(executable), "--fetch-feed", url], cwd=app, env=env,
                                 capture_output=True, text=True, encoding="utf-8", timeout=60,
                                 check=False, creationflags=subprocess.CREATE_NO_WINDOW)
        if process.returncode or process.stderr:
            raise RuntimeError(f"Feed probe failed: {process.returncode}: {process.stderr}")
        result = json.loads(process.stdout)
        if result.get("ok") is not True or result.get("title") != "Laufzeitprobe" \
                or result.get("guids") != ["runtime-1"]:
            raise RuntimeError(f"Feed probe reported {result}")
        return result
    finally:
        server.shutdown()
        server.server_close()


def tls_backend(app: Path) -> str:
    """Podcast feeds are HTTPS, so a TLS backend plugin must ship with the app."""
    for candidate in sorted((app / "tls").glob("q*backend.dll")):
        if "certonly" not in candidate.name:  # cannot negotiate TLS on its own
            return candidate.name
    raise RuntimeError("The deployed app has no TLS backend for HTTPS feeds")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    args = parser.parse_args()
    build = args.build_dir.resolve(strict=True)
    app = (build / "app").resolve(strict=True)
    if ROOT not in build.parents or app.parent != build or (build / "app").is_symlink():
        raise ValueError("Runtime check must stay in the project build directory")
    if os.name != "nt":
        raise ValueError("This deployment check targets Windows")
    executable = app / "DeinTunes.exe"
    probe_source = build / "host-index-tests.exe"
    if not executable.is_file() or not probe_source.is_file():
        raise ValueError("Build and deploy the C++ preview and tests first")
    temporary = Path(tempfile.mkdtemp(prefix="runtime-check-", dir=build)).resolve()
    if temporary.parent != build or temporary.is_symlink():
        raise ValueError("Unexpected runtime check directory")
    probe = app / (".deintunes-runtime-check-" + uuid.uuid4().hex + ".exe")
    env = {key: value for key, value in os.environ.items() if not key.upper().startswith(("QT_", "QML_", "PYTHON"))}
    env.update(PATH=str(Path(os.environ["SystemRoot"]) / "System32"), TEMP=str(temporary), TMP=str(temporary),
               PODSYNC_NATIVE_DATA_DIR=str(temporary))
    try:
        # A private test executable exercises the same bundled Qt Sql driver.
        # It is removed again and never becomes part of the distributed app.
        with probe.open("xb") as destination, probe_source.open("rb") as source:
            shutil.copyfileobj(source, destination)
        for binary, arguments in ((probe, []), (executable, ["--version"])):
            process = subprocess.run([str(binary), *arguments], cwd=app, env=env, capture_output=True,
                                     text=True, encoding="utf-8", timeout=30, check=False,
                                     creationflags=subprocess.CREATE_NO_WINDOW)
            if process.returncode or process.stderr:
                raise RuntimeError(f"Standalone {binary.name} failed: {process.returncode}: {process.stderr}")
            if binary == executable and not process.stdout.startswith("DeinTunes "):
                raise RuntimeError("Standalone app did not report its version")
        # A network diagnostic must leave scheduled library restores for the
        # next interactive launch. A normal launch would discard this marker
        # because its backup is deliberately absent in the isolated profile.
        with tempfile.TemporaryDirectory(dir=temporary) as profile:
            marker = Path(profile) / "settings/backups/library/.pending-restore.json"
            marker.parent.mkdir(parents=True)
            pending = b'{"id":"missing-test-backup"}'
            marker.write_bytes(pending)
            feed = fetch_probe(executable, app, dict(env, PODSYNC_NATIVE_DATA_DIR=profile))
            if not marker.is_file() or marker.read_bytes() != pending:
                raise RuntimeError("The feed probe processed a scheduled library restore")
        backend = tls_backend(app)
        print(json.dumps({"ok": True, "system32_only_path": True, "sqlite_driver": True,
                          "network": True, "tls_backend": backend, "feed_episodes": len(feed["guids"]),
                          "version": process.stdout.strip()}))
    finally:
        probe.unlink(missing_ok=True)
        # Test-created files are cleaned by the native fixture, not recursively.
        temporary.rmdir()


if __name__ == "__main__":
    main()
