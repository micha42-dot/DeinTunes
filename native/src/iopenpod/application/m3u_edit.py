"""Edit local M3U membership without discarding unrelated or missing entries."""
from __future__ import annotations

import os
import tempfile
from pathlib import Path

from iopenpod.sync.path_identity import stable_path_key
from iopenpod.sync.playlist_parser import _resolve_path, parse_playlist


def edit_m3u(path: str | Path, *, add=(), remove=()) -> list[str]:
    path = Path(path)
    if path.suffix.lower() not in {".m3u", ".m3u8"}:
        raise ValueError("Nur M3U- und M3U8-Dateien können direkt bearbeitet werden.")
    original = path.read_bytes()
    encoding = "utf-8-sig" if original.startswith(b"\xef\xbb\xbf") else "utf-8"
    try:
        content = original.decode(encoding)
    except UnicodeDecodeError:
        encoding = "latin-1"
        content = original.decode(encoding)
    newline = "\r\n" if "\r\n" in content else "\n"
    removed = {stable_path_key(value) for value in remove}
    result, pending, existing = [], [], set()
    for line in content.splitlines(keepends=True):
        value = line.strip()
        if value.upper().startswith(("#EXTINF:", "#EXTGRP:", "#EXTVLCOPT:")):
            pending.append(line)
            continue
        if value and not value.startswith("#"):
            resolved = _resolve_path(value, path.parent)
            key = stable_path_key(resolved) if resolved else None
            if key in removed:
                pending.clear()
                continue
            if key:
                existing.add(key)
        result.extend(pending)
        pending.clear()
        result.append(line)
    result.extend(pending)
    for value in add:
        local = Path(value).resolve(strict=True)
        if not local.is_file() or any(character in str(local) for character in "\r\n"):
            raise ValueError("Ungültiger Dateipfad für diese Playlist.")
        key = stable_path_key(local)
        if key in existing:
            continue
        if result and not result[-1].endswith(("\n", "\r")):
            result.append(newline)
        result.append(str(local) + newline)
        existing.add(key)
    try:
        updated = "".join(result).encode(encoding)
    except UnicodeEncodeError as exc:
        raise ValueError("Der Dateiname passt nicht zur Zeichenkodierung der M3U-Datei. Bitte die Playlist zuerst als UTF-8/M3U8 speichern.") from exc
    if updated == original:
        return parse_playlist(path)[0]
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(dir=path.parent, prefix=".podsync-playlist-", suffix=".tmp", delete=False) as stream:
            temporary = Path(stream.name)
            stream.write(updated)
            stream.flush()
            os.fsync(stream.fileno())
        if path.read_bytes() != original:
            raise ValueError("Die Playlist wurde zwischenzeitlich geändert. Bitte neu einlesen und erneut versuchen.")
        os.replace(temporary, path)
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)
    return parse_playlist(path)[0]
