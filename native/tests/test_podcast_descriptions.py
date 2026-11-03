import feedparser
from iopenpod.gui.widgets.podcastTree import PodcastTree
from iopenpod.podcasts.feed_parser import _parse_episode
from iopenpod.podcasts.text import description_text
from PyQt6.QtWidgets import QPlainTextEdit


def test_full_rss_content_is_used_instead_of_short_subtitle():
    parsed = feedparser.parse('''<rss version="2.0"
        xmlns:content="http://purl.org/rss/1.0/modules/content/"
        xmlns:itunes="http://www.itunes.com/dtds/podcast-1.0.dtd">
        <channel><title>Show</title><item><title>Topic</title><guid>one</guid>
        <itunes:subtitle>Short teaser</itunes:subtitle><description>Summary</description>
        <content:encoded><![CDATA[<p>Full topic &amp; details.</p><p>Second paragraph.</p>]]></content:encoded>
        <enclosure url="https://example.test/one.mp3" type="audio/mpeg"/>
        </item></channel></rss>''')
    episode = _parse_episode(parsed.entries[0])
    assert description_text(episode.description) == "Full topic & details.\nSecond paragraph."


def test_feed_markup_is_plain_text_without_active_content():
    value = '<p>Topic <b>details</b></p><script>unwanted()</script><style>body{color:red}</style><img src="https://example.test/image"/><p>More &amp; useful text.</p>'
    assert description_text(value) == "Topic details\nMore & useful text."


def test_episode_description_expands_inline_without_changing_selection(qtbot):
    tree = PodcastTree(local=True)
    qtbot.addWidget(tree)
    row = {"Title": "Actual episode", "Album": "Show", "db_id": 1,
           "_description_html": "<p>Episode topic.</p><p>Detailed contents.</p>"}
    tree.set_rows([row])
    group = tree.topLevelItem(0)
    assert group.childCount() == 0
    group.setExpanded(True)
    episode = group.child(0)
    episode.setSelected(True)
    episode.setExpanded(True)
    viewer = tree.itemWidget(episode.child(0), 0)
    assert isinstance(viewer, QPlainTextEdit)
    assert viewer.isReadOnly()
    assert viewer.toPlainText() == "Episode topic.\nDetailed contents."
    assert tree.selected_rows() == [row]
    played = []
    tree.play_requested.connect(played.append)
    tree._activate(episode.child(0), 0)
    assert played == []
    tree.set_rows([row])
    restored = tree.topLevelItem(0).child(0)
    assert restored.isExpanded()
    assert tree.itemWidget(restored.child(0), 0).toPlainText() == "Episode topic.\nDetailed contents."


def test_inline_description_fits_wrapping_and_long_notes_remain_scrollable(qtbot):
    tree = PodcastTree(local=True)
    qtbot.addWidget(tree)
    text = "Discussion of the episode and its sources. " * 12
    row = {"Title": "Episode", "Album": "Show", "db_id": 1, "Description": text}
    tree.set_rows([row])
    tree.resize(1100, 650)
    tree.show()
    group = tree.topLevelItem(0)
    group.setExpanded(True)
    episode = group.child(0)
    episode.setExpanded(True)
    viewer = tree.itemWidget(episode.child(0), 0)
    qtbot.waitUntil(lambda: viewer.isVisible() and viewer.width() > 900)
    qtbot.wait(50)
    wide_height = viewer.height()
    assert wide_height < 220, "Wrapped notes must not always occupy the maximum height"
    assert viewer.verticalScrollBar().maximum() == 0
    tree.resize(720, 650)
    qtbot.waitUntil(lambda: viewer.height() > wide_height)
    qtbot.waitUntil(lambda: viewer.verticalScrollBar().maximum() == 0)

    row["Description"] = text * 30
    tree.set_rows([row])
    viewer = tree.itemWidget(tree.topLevelItem(0).child(0).child(0), 0)
    qtbot.waitUntil(lambda: viewer.height() == 220)
    qtbot.waitUntil(lambda: viewer.verticalScrollBar().maximum() > 0)
    viewer.verticalScrollBar().setValue(viewer.verticalScrollBar().maximum())
    assert viewer.toPlainText() == description_text(row["Description"])
