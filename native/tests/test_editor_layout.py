"""Exercise actual editor geometry, including deep rules at compact widths."""
import pytest
from iopenpod.gui.styles import app_stylesheet, apply_theme_selection, build_palette
from iopenpod.gui.widgets.playlistEditor import SmartPlaylistEditor
from iopenpod.infrastructure.i18n import language, set_language
from PyQt6.QtCore import QPoint
from PyQt6.QtWidgets import QDialog, QLabel, QVBoxLayout


@pytest.mark.parametrize("mode,code", [("light", "de"), ("dark", "en")])
def test_rules_and_footer_remain_reachable(qtbot, qapp, mode, code):
    previous_language = language()
    set_language(code)
    apply_theme_selection(mode, "podsync-light", "podsync-dark")
    qapp.setPalette(build_palette())
    qapp.setStyleSheet(app_stylesheet())
    try:
        dialog = QDialog()
        qtbot.addWidget(dialog)
        layout = QVBoxLayout(dialog)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(0)
        editor = SmartPlaylistEditor(dialog)
        layout.addWidget(editor)
        preview = QLabel("Preview")
        preview.setContentsMargins(16, 0, 16, 12)
        layout.addWidget(preview)
        editor.parent_folder_label.hide()
        editor.parent_folder_combo.hide()
        editor.new_playlist()
        editor._add_group()
        dialog.resize(820, 680)
        dialog.show()
        qtbot.wait(50)
        scroll = editor._rules_scroll
        assert scroll.verticalScrollBar().maximum() == 0, "One nested group must fit in the initial editor"
        assert editor.save_btn.isVisible()
        assert dialog.rect().contains(editor.save_btn.mapTo(dialog, editor.save_btn.rect().bottomRight()))

        group = editor._rule_rows[-1]
        for _ in range(12):
            group.add_rule()
        qtbot.waitUntil(lambda: scroll.verticalScrollBar().maximum() > 0)
        last = group._items[-1]
        scroll.ensureWidgetVisible(last)
        qtbot.wait(50)
        assert scroll.viewport().rect().contains(last.remove_btn.mapTo(scroll.viewport(), QPoint(5, 5)))

        for _ in range(4):
            group = group.add_group()
        deepest = group._items[-1]
        qtbot.wait(50)
        scroll.ensureWidgetVisible(deepest.remove_btn)
        qtbot.wait(50)
        assert scroll.viewport().rect().contains(deepest.remove_btn.mapTo(scroll.viewport(), QPoint(5, 5)))
        assert scroll.horizontalScrollBar().isVisible(), "Deep groups must be horizontally reachable"
    finally:
        set_language(previous_language)
