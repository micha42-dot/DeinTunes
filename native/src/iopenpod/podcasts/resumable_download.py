"""Resumable, host-only downloads. Device writes use the guarded downloader."""
from __future__ import annotations

import hashlib
import json
import os
import re
from pathlib import Path

import requests

from .downloader import _ext_from_content_type, _safe_filename
from .models import STATUS_DOWNLOADED


def download_local_episode(episode, dest_dir, progress_cb=None, cancel_token=None, feed_title=""):
    if not episode.audio_url:
        raise ValueError("Die Folge hat keine Downloadadresse.")
    directory = Path(dest_dir)
    directory.mkdir(parents=True, exist_ok=True)
    identity = hashlib.sha256((episode.guid + "\n" + episode.audio_url).encode()).hexdigest()[:32]
    partial = directory / f".podsync-{identity}.part"
    manifest = directory / f".podsync-{identity}.json"
    temporary = manifest.with_suffix(".tmp")
    for path in (partial, manifest, temporary):
        if path.is_symlink():
            raise ValueError("Download-Zwischendatei ist eine Verknüpfung.")
    try:
        state = json.loads(manifest.read_text(encoding="utf-8"))
        if not isinstance(state, dict):
            state = {}
    except (OSError, ValueError):
        state = {}
    validator = state.get("validator", "")
    offset = partial.stat().st_size if partial.exists() and validator else 0
    headers = {"User-Agent": "DeinTunes (Podcast Manager)", "Accept-Encoding": "identity"}
    if offset:
        headers.update(Range=f"bytes={offset}-", **{"If-Range": validator})

    def cancelled():
        if cancel_token and cancel_token.is_cancelled():
            raise RuntimeError("Abgebrochen")

    cancelled()
    # Retry once without Range when the representation changed or the server
    # cannot satisfy it. Never concatenate unrelated versions of an episode.
    for _attempt in range(2):
        with requests.get(episode.audio_url, headers=headers, stream=True, timeout=(15, 30)) as response:
            if offset and response.status_code == 416:
                offset = 0
                headers.pop("Range", None)
                headers.pop("If-Range", None)
                continue
            response.raise_for_status()
            if response.headers.get("Content-Encoding", "identity").lower() not in ("", "identity"):
                raise ValueError("Der Server liefert keine sicher fortsetzbare Dateiübertragung.")
            etag = response.headers.get("ETag", "")
            current_validator = etag if etag and not etag.startswith("W/") else response.headers.get("Last-Modified", "")
            total = int(response.headers.get("Content-Length", 0))
            if response.status_code == 206:
                match = re.fullmatch(r"bytes (\d+)-(\d+)/(\d+)", response.headers.get("Content-Range", ""))
                if not match or int(match[1]) != offset or int(match[2]) + 1 != int(match[3]):
                    raise ValueError("Ungültiger Fortsetzungsbereich vom Downloadserver.")
                if offset and current_validator != validator:
                    offset = 0
                    headers.pop("Range", None)
                    headers.pop("If-Range", None)
                    continue
                total = int(match[3])
            elif response.status_code == 200:
                offset = 0
            else:
                raise ValueError(f"Unerwartete Downloadantwort: {response.status_code}")

            extension = _ext_from_content_type(response.headers.get("Content-Type", ""))
            destination = directory / _safe_filename(episode, feed_title)
            if extension:
                destination = destination.with_suffix(extension)
            if destination.is_symlink():
                raise ValueError("Die Zieldatei ist eine Verknüpfung.")
            # Reuse only when the finished file has exactly the announced size.
            if total and destination.exists() and destination.stat().st_size == total:
                episode.downloaded_path, episode.status = str(destination), STATUS_DOWNLOADED
                return str(destination)
            # Same show+episode twice: never overwrite, count up instead.
            # An empty target is a leftover partial and gets refilled.
            if destination.exists() and destination.stat().st_size > 0:
                stem, suffix = destination.stem, destination.suffix
                for counter in range(2, 1000):
                    candidate = directory / f"{stem} ({counter}){suffix}"
                    if not candidate.exists() or candidate.stat().st_size == 0:
                        destination = candidate
                        break
            # Truncate before publishing a new validator, so an interrupted
            # restart cannot leave old bytes paired with a new ETag.
            with partial.open("ab" if offset else "wb") as output:
                temporary.write_text(json.dumps({"validator": current_validator}), encoding="utf-8")
                os.replace(temporary, manifest)
                done = offset
                if progress_cb:
                    progress_cb(done, total)
                for chunk in response.iter_content(64 * 1024):
                    cancelled()
                    if total and done + len(chunk) > total:
                        raise ValueError("Die Downloadgröße stimmt nicht mit der Serverantwort überein.")
                    output.write(chunk)
                    done += len(chunk)
                    if progress_cb:
                        progress_cb(done, total)
                cancelled()
                if not done or (total and done != total):
                    raise ValueError("Der Download ist unvollständig und kann erneut fortgesetzt werden.")
                output.flush()
                os.fsync(output.fileno())
            os.replace(partial, destination)
            manifest.unlink(missing_ok=True)
            episode.downloaded_path, episode.status = str(destination), STATUS_DOWNLOADED
            episode.size_bytes = done
            return str(destination)
    raise ValueError("Der Server hat die Datei während des Downloads verändert. Bitte erneut versuchen.")
