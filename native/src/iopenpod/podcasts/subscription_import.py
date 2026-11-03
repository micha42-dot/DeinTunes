"""Read podcast feed references from ITL, iTunes XML and OPML without writes.

Format references (independent reader, no third-party parser code bundled):
https://github.com/jeanthom/libitlp/blob/master/doc/a-primer-on-itl-format.md
https://github.com/josephw/titl (hdfm, hohm field definitions)
Only explicit feed fields are accepted, never arbitrary URLs or audio locations.
"""
import io
import struct
import xml.etree.ElementTree as ET
import zlib
from dataclasses import dataclass
from pathlib import Path
from urllib.parse import urlsplit, urlunsplit

from Crypto.Cipher import AES

MAX_INPUT = 256 * 1024 * 1024
MAX_DECODED = 512 * 1024 * 1024


@dataclass(frozen=True)
class SubscriptionReference:
    url: str
    title: str = ""


def feed_key(value):
    """Preserve path/query case and private-feed tokens; normalize scheme/host."""
    value = str(value).strip()
    parsed = urlsplit(value)
    if parsed.scheme.lower() not in ("https", "http") or not parsed.hostname or any(ord(c) < 32 for c in value):
        raise ValueError("Invalid HTTP(S) podcast feed address")
    userinfo, separator, host = parsed.netloc.rpartition("@")
    netloc = userinfo + separator + host.lower() if separator else parsed.netloc.lower()
    return urlunsplit((parsed.scheme.lower(), netloc, parsed.path or "/", parsed.query, ""))


def read_subscriptions(path):
    path = Path(path)
    with path.open("rb") as stream:
        raw = stream.read(MAX_INPUT + 1)
    if len(raw) > MAX_INPUT:
        raise ValueError("Library exceeds the 256 MiB import limit")
    if raw[:4] in (b"hdfm", b"mfdh"):
        references = _read_itl(raw)
    elif path.suffix.lower() == ".itl":
        raise ValueError("Unsupported ITL header. Export the library as XML in iTunes and select that file.")
    else:
        references = _read_xml(raw)
    unique = {}
    for reference in references:
        key = feed_key(reference.url)
        unique.setdefault(key, SubscriptionReference(key, reference.title))
    return list(unique.values())


def _read_xml(raw):
    if b"<!ENTITY" in raw.upper() or b"\x00" in raw:
        raise ValueError("Unsupported XML encoding or entity declaration")
    # One streaming pass, retaining only one track at a time. A large music
    # library must not become both an XML tree and a complete Python plist.
    result, stack = [], []
    root_kind, root_key, tracks = "", "", None
    has_library = False
    for event, element in ET.iterparse(io.BytesIO(raw), events=("start", "end")):
        if event == "start":
            if not stack:
                root_kind = element.tag
                if root_kind not in ("opml", "plist"):
                    raise ValueError("Select an iTunes library XML or OPML subscription export")
            elif root_kind == "plist":
                if len(stack) == 1 and element.tag != "dict":
                    raise ValueError("Invalid iTunes library XML")
                if len(stack) == 1:
                    has_library = True
                if len(stack) == 2 and element.tag != "key" and root_key == "Tracks":
                    if element.tag != "dict":
                        raise ValueError("Invalid iTunes track dictionary")
                    tracks = element
            stack.append(element)
            continue
        parent = stack[-2] if len(stack) > 1 else None
        if root_kind == "opml" and element.tag == "outline" and element.get("xmlUrl"):
            result.append(SubscriptionReference(element.get("xmlUrl"), element.get("title") or element.get("text", "")))
        elif root_kind == "plist" and len(stack) == 3 and element.tag == "key":
            root_key = element.text
        elif parent is tracks and element.tag == "dict":
            fields = list(element)
            values = {}
            if len(fields) % 2:
                raise ValueError("Invalid iTunes track fields")
            for key, value in zip(fields[::2], fields[1::2], strict=True):
                if key.tag != "key":
                    raise ValueError("Invalid iTunes track key")
                if value.tag == "string":
                    values[key.text] = value.text or ""
            url = values.get("Podcast URL") or values.get("Podcast Feed URL") or values.get("Feed URL")
            if url:
                result.append(SubscriptionReference(url, values.get("Album") or values.get("Name", "")))
        if parent is tracks or tracks not in stack:
            element.clear()
            if parent is not None:
                parent.remove(element)
        stack.pop()
    if root_kind == "plist" and not has_library:
        raise ValueError("Invalid iTunes library XML")
    return result


def _read_itl(raw):
    endian = ">" if raw[:4] == b"hdfm" else "<"
    if len(raw) < 32:
        raise ValueError("Truncated ITL header")
    header_size, file_size = struct.unpack_from(endian + "II", raw, 4)
    if not 32 <= header_size <= len(raw) or file_size != len(raw) or 17 + raw[16] > header_size:
        raise ValueError("Invalid ITL size. Close iTunes and select a complete library file.")
    version = raw[17:17 + raw[16]].decode("ascii")
    try:
        major = int(version.split(".")[0])
    except ValueError as exc:
        raise ValueError("Unsupported ITL version") from exc
    body = raw[header_size:]
    encrypted = min(len(body), 102400) if major >= 10 else len(body)
    encrypted -= encrypted % 16
    body = AES.new(b"BHUILuilfghuila3", AES.MODE_ECB).decrypt(body[:encrypted]) + body[encrypted:]
    if body[:4] not in (b"hdsm", b"msdh"):
        inflater = zlib.decompressobj()
        try:
            body = inflater.decompress(body, MAX_DECODED + 1)
        except zlib.error as exc:
            raise ValueError("Unsupported or damaged ITL file. Export the library as XML in iTunes.") from exc
        if len(body) > MAX_DECODED or not inflater.eof:
            raise ValueError("Incomplete or oversized ITL data")
    if body[:4] not in (b"hdsm", b"msdh"):
        raise ValueError("Unsupported ITL record layout")
    little = body[:4] == b"msdh"
    endian = "<" if little else ">"
    marker = b"mhoh" if little else b"hohm"
    result = []
    offset = 0
    while (offset := body.find(marker, offset)) >= 0:
        if offset + 16 > len(body):
            raise ValueError("Truncated ITL metadata")
        header, size, kind = struct.unpack_from(endian + "III", body, offset + 4)
        if header < 16 or size < header or offset + size > len(body):
            raise ValueError("Invalid ITL metadata record")
        record = body[offset:offset + size]
        if kind in (0x25, 0x131):
            if len(record) < 40:
                raise ValueError("Truncated ITL feed record")
            encoding = struct.unpack_from(endian + "I", record, 24)[0]
            length = struct.unpack_from(endian + "I", record, 28)[0]
            encodings = {0: "ascii", 1: "utf-16-le" if little else "utf-16-be", 2: "utf-8", 3: "cp1252"}
            if encoding not in encodings or 40 + length > len(record):
                raise ValueError("Unsupported ITL feed string")
            url = record[40:40 + length].decode(encodings[encoding]).rstrip("\x00")
            if url:
                result.append(SubscriptionReference(url))
        elif kind == 0x67:
            # Older podcast playlist records contain a typed feed-URL atom.
            tag = b" lru" if little else b"url "
            pos = record.find(tag, 16)
            if pos >= 4:
                length = struct.unpack_from(endian + "I", record, pos - 4)[0]
                start, end = pos + 16, pos - 4 + length
                if length < 20 or end > len(record):
                    raise ValueError("Invalid ITL podcast URL atom")
                url = record[start:end].rstrip(b"\x00").decode("utf-8")
                if url:
                    result.append(SubscriptionReference(url))
        offset += size
    return result
