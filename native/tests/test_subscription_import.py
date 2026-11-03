import hashlib
import plistlib
import struct
import zlib

import pytest
from Crypto.Cipher import AES

from iopenpod.podcasts.subscription_import import feed_key, read_subscriptions


def itl_file(url, *, little=True, version="12.13.10.3", encoding=2):
    endian = "<" if little else ">"
    text = url.encode("utf-8" if encoding == 2 else ("utf-16-le" if little else "utf-16-be"))
    record = bytearray(40)
    record[:4] = b"mhoh" if little else b"hohm"
    struct.pack_into(endian + "III", record, 4, 24, 40 + len(text), 0x131)
    struct.pack_into(endian + "II", record, 24, encoding, len(text))
    body = (b"msdh" if little else b"hdsm") + struct.pack(endian + "I", 8) + record + text
    packed = zlib.compress(body)
    n = min(102400, len(packed)) // 16 * 16
    encrypted = AES.new(b"BHUILuilfghuila3", AES.MODE_ECB).encrypt(packed[:n]) + packed[n:]
    header = bytearray(144)
    header[:4] = b"hdfm"
    struct.pack_into(">II", header, 4, len(header), len(header) + len(encrypted))
    header[16] = len(version)
    header[17:17 + len(version)] = version.encode("ascii")
    return bytes(header) + encrypted


@pytest.mark.parametrize("little", [True, False])
@pytest.mark.parametrize("encoding", [1, 2])
def test_binary_itl_feed_fields_read_without_modifying_source(tmp_path, little, encoding):
    path = tmp_path / "iTunes Library.itl"
    path.write_bytes(itl_file("https://example.test/feed.xml?token=CaseSensitive", little=little, encoding=encoding))
    before = hashlib.sha256(path.read_bytes()).digest()
    refs = read_subscriptions(path)
    assert [r.url for r in refs] == ["https://example.test/feed.xml?token=CaseSensitive"]
    assert hashlib.sha256(path.read_bytes()).digest() == before


def test_xml_uses_only_feed_fields_and_deduplicates(tmp_path):
    path = tmp_path / "library.xml"
    path.write_bytes(plistlib.dumps({"Tracks": {
        "1": {"Podcast URL": "https://EXAMPLE.test/rss", "Album": "Show"},
        "2": {"Podcast URL": "https://example.test/rss", "Name": "Another episode"},
        "3": {"Podcast": True, "Location": "https://example.test/episode.mp3"},
    }}))
    assert [(r.url, r.title) for r in read_subscriptions(path)] == [("https://example.test/rss", "Show")]


def test_nested_opml_import(tmp_path):
    path = tmp_path / "subscriptions.opml"
    path.write_text('<opml><body><outline text="Folder"><outline text="Show" xmlUrl="https://example.test/rss"/></outline></body></opml>')
    assert read_subscriptions(path)[0].title == "Show"


def test_large_xml_ignores_playlist_metadata_and_unrelated_tracks(tmp_path):
    path = tmp_path / "library.xml"
    tracks = {str(i): {"Name": f"Song {i}", "Location": "file:///song.mp3"} for i in range(2000)}
    tracks["last"] = {"Podcast Feed URL": "https://example.test/rss", "Album": "Series"}
    path.write_bytes(plistlib.dumps({"Tracks": tracks, "Playlists": [
        {"Feed URL": "https://example.test/not-a-subscription", "Name": "Playlist"}]}))
    assert [(r.url, r.title) for r in read_subscriptions(path)] == [("https://example.test/rss", "Series")]


@pytest.mark.parametrize("xml", ["<plist/>", "<plist><array/></plist>",
                                "<plist><dict><key>Tracks</key><string>bad</string></dict></plist>"])
def test_invalid_xml_library_shape_rejected(tmp_path, xml):
    path = tmp_path / "bad.xml"
    path.write_text(xml)
    with pytest.raises(ValueError):
        read_subscriptions(path)


@pytest.mark.parametrize("payload", [b"broken", b"hdfm", itl_file("https://example.test/rss")[:-1]])
def test_invalid_itl_rejected(tmp_path, payload):
    path = tmp_path / "library.itl"
    path.write_bytes(payload)
    with pytest.raises(ValueError):
        read_subscriptions(path)


def test_xml_entities_and_non_feed_urls_rejected(tmp_path):
    path = tmp_path / "subscriptions.opml"
    path.write_text('<!DOCTYPE opml [<!ENTITY x "bad">]><opml/>')
    with pytest.raises(ValueError):
        read_subscriptions(path)
    with pytest.raises(ValueError):
        feed_key("file:///private.xml")
