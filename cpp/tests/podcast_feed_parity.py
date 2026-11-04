"""Compare the native podcast feed parser with the retained Python reference.

Both sides parse the same bytes. The Python side uses feedparser together with
the retained helper functions, so any rule we re-implemented has to match.
"""

import argparse
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))

RSS = """<?xml version="1.0" encoding="UTF-8"?>
<rss version="2.0" xmlns:itunes="http://www.itunes.com/dtds/podcast-1.0.dtd">
<channel>
<title>T\u00e4gliche Sendung</title>
<language>de-de</language>
<description>Kanalbeschreibung</description>
<itunes:author>Netzwerk</itunes:author>
<itunes:category text="News"/>
<itunes:image href="https://example.invalid/cover.jpg?jpg"/>
<item>
<title>Folge 1</title>
<guid>ep-1</guid>
<pubDate>Mon, 05 Feb 2024 10:00:00 GMT</pubDate>
<description>Erste Folge</description>
<itunes:duration>12:34</itunes:duration>
<itunes:episode>1</itunes:episode>
<itunes:season>2</itunes:season>
<enclosure url="https://example.invalid/ep1.mp3" type="audio/mpeg" length="1234"/>
</item>
<item>
<title>Nur Shownotes</title>
<guid>ep-2</guid>
<enclosure url="https://example.invalid/ep2.html" type="text/html" length="10"/>
</item>
</channel>
</rss>
"""

ATOM = """<?xml version="1.0" encoding="UTF-8"?>
<feed xmlns="http://www.w3.org/2005/Atom" xmlns:itunes="http://www.itunes.com/dtds/podcast-1.0.dtd">
<title>Atom Sendung</title>
<author><name>Autor</name></author>
<entry>
<title>Atom Folge</title>
<id>atom-1</id>
<published>2024-03-01T08:30:00Z</published>
<summary>Kurz</summary>
<itunes:duration>01:02:03</itunes:duration>
<link rel="enclosure" type="audio/x-m4a" href="https://example.invalid/a.m4a" length="999"/>
</entry>
</feed>
"""


def main():
    from iopenpod.podcasts import feed_parser as reference
    from iopenpod.podcasts.models import normalize_artwork_url

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()

    commands, expected = [], []
    for name, xml in (("rss", RSS), ("atom", ATOM)):
        parsed = reference.feedparser.parse(xml.encode("utf-8"))
        info = parsed.feed
        episodes = []
        for entry in parsed.entries:
            episode = reference._parse_episode(entry)
            if episode is None:
                continue
            episodes.append({
                "guid": episode.guid,
                "title": episode.title,
                "description": episode.description,
                "audio": episode.audio_url,
                "pub": int(episode.pub_date),
                "duration": episode.duration_seconds,
                "size": episode.size_bytes,
                "episode": episode.episode_number,
                "season": episode.season_number,
            })
        expected.append({
            "profile": name,
            "ok": True,
            "title": reference._get_text(info, "title", "Unknown Podcast"),
            "author": reference._get_text(info, "author") or reference._get_itunes(info, "author", ""),
            "description": reference._rss_description(info),
            "artwork": normalize_artwork_url(reference._get_artwork_url(info)),
            "category": reference._get_itunes_category(info),
            "language": reference._get_text(info, "language", ""),
            "episodes": episodes,
        })
        commands.append("feed " + xml.encode("utf-8").hex())

    env = dict(os.environ)
    env.pop("PYTHONPATH", None)  # the probe links Qt, so PATH stays inherited
    run = subprocess.run([str(args.executable.resolve(strict=True)), "--probe"],
                         input="\n".join(commands) + "\n", capture_output=True, text=True,
                         encoding="utf-8", env=env, timeout=180)
    assert run.returncode == 0, run.stderr
    lines = run.stdout.removesuffix("\n").split("\n")
    assert len(lines) == len(expected), (len(lines), len(expected), run.stderr)
    for index, (line, wanted) in enumerate(zip(lines, expected, strict=True)):
        actual = json.loads(line)
        for key, value in wanted.items():
            if key == "profile":
                continue
            assert actual.get(key) == value, (wanted["profile"], key, actual.get(key), value)
    print(json.dumps({"ok": True, "feed_cases": len(expected), "reference": "feedparser",
                      "episodes": sum(len(item["episodes"]) for item in expected), "device_writes": False}))


if __name__ == "__main__":
    main()
