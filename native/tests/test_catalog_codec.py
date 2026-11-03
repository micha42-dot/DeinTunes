"""Catalog acceleration preserves legacy values and refuses unsafe replacements."""
import json
import math

import pytest

from iopenpod.device.write_guard import DeviceWriteSafetyError
from iopenpod.podcasts.local_store import LocalSubscriptionStore
from iopenpod.podcasts.models import PodcastEpisode, PodcastFeed


def test_utf8_catalog_remains_readable_by_the_standard_json_reader(tmp_path):
    store = LocalSubscriptionStore(root=tmp_path)
    feed = PodcastFeed("https://example.invalid/feed", title="Für Michael 🎧", description="Über Technik\n& Musik", episodes=[
        PodcastEpisode("one", title="Grüße", description="A\x00B & <p>Text</p>", pub_date=1234.25, play_count=2)])
    store.add_feed(feed)
    path = tmp_path / "subscriptions.json"
    first = path.read_bytes()
    data = json.loads(first)
    assert data["version"] == 1
    assert data["feeds"][0]["description"] == feed.description
    assert data["feeds"][0]["episodes"][0] == feed.episodes[0].to_dict()
    feed.title = "Aktualisiert"
    store.update_feed(feed)
    assert (tmp_path / "subscriptions.previous.json").read_bytes() == first
    assert LocalSubscriptionStore(root=tmp_path).load()[0].title == "Aktualisiert"


@pytest.mark.parametrize("value", [float("nan"), float("inf"), -float("inf")])
def test_legacy_nonfinite_numbers_are_not_silently_changed_to_null(tmp_path, value):
    store = LocalSubscriptionStore(root=tmp_path)
    feed = PodcastFeed("https://example.invalid/feed", last_refreshed=value, episodes=[PodcastEpisode("one", pub_date=value)])
    store.add_feed(feed)
    store.save()  # Also validate the preceding legacy catalog before replacing it.
    saved = LocalSubscriptionStore(root=tmp_path).load()[0]
    if math.isnan(value):
        assert math.isnan(saved.last_refreshed) and math.isnan(saved.episodes[0].pub_date)
    else:
        assert saved.last_refreshed == saved.episodes[0].pub_date == value


def test_large_legacy_integer_is_preserved_exactly(tmp_path):
    store = LocalSubscriptionStore(root=tmp_path)
    feed = PodcastFeed("https://example.invalid/feed", episodes=[PodcastEpisode("one", size_bytes=2**80)])
    store.add_feed(feed)
    store.save()
    assert LocalSubscriptionStore(root=tmp_path).load()[0].episodes[0].size_bytes == 2**80


@pytest.mark.parametrize("corruption", [b"broken external write", b"[]", b'{"feeds":"not a list"}'])
def test_external_corruption_and_invalid_new_data_leave_both_files_unchanged(tmp_path, corruption):
    store = LocalSubscriptionStore(root=tmp_path)
    feed = PodcastFeed("https://example.invalid/feed", episodes=[PodcastEpisode("one")])
    store.add_feed(feed)
    store.save()
    path, backup = tmp_path / "subscriptions.json", tmp_path / "subscriptions.previous.json"
    initial, previous = path.read_bytes(), backup.read_bytes()
    feed.episodes[0].description = {"unsupported", "value"}
    with pytest.raises(TypeError):
        store.save()
    assert path.read_bytes() == initial and backup.read_bytes() == previous
    feed.episodes[0].description = "Restored valid data"
    path.write_bytes(corruption)
    with pytest.raises((json.JSONDecodeError, DeviceWriteSafetyError)):
        store.save()
    assert path.read_bytes() == corruption and backup.read_bytes() == previous
