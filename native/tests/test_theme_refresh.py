"""Real Qt regression checks for in-place theme changes; no device or network."""
import os
import sys
import tempfile
import unittest
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))

from PyQt6.QtCore import QSize
from PyQt6.QtGui import QColor, QPalette, QPixmap, QTextDocument
from PyQt6.QtWidgets import QApplication, QLabel, QLineEdit, QMainWindow, QVBoxLayout, QWidget

from iopenpod.gui.glyphs import glyph_icon, glyph_pixmap, refresh_glyph_label, set_glyph_pixmap
from iopenpod.gui.styles import app_stylesheet, apply_theme_selection, build_palette, current_theme, paint_css
from iopenpod.gui.theme_refresh import ThemeColor, refresh_application_colors, resolve_stylesheet


class ThemeRefreshTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QApplication.instance() or QApplication([])
        cls.profile = tempfile.TemporaryDirectory(prefix="podsync-theme-test-")
        cls.previous_profile = os.environ.get("PODSYNC_NATIVE_DATA_DIR")
        os.environ["PODSYNC_NATIVE_DATA_DIR"] = cls.profile.name
        from iopenpod.infrastructure.theme_catalog import install_bundled_theme_files
        install_bundled_theme_files()

    @classmethod
    def tearDownClass(cls):
        if cls.previous_profile is None:
            os.environ.pop("PODSYNC_NATIVE_DATA_DIR", None)
        else:
            os.environ["PODSYNC_NATIVE_DATA_DIR"] = cls.previous_profile
        cls.profile.cleanup()

    def setUp(self):
        apply_theme_selection("light", "podsync-light", "podsync-dark")
        self.app.setPalette(build_palette())
        self.app.setStyleSheet(app_stylesheet())
        self.window = QMainWindow()
        self.window.resize(400, 300)

    def tearDown(self):
        self.window.close()
        self.window.deleteLater()
        self.app.processEvents()

    def switch(self):
        apply_theme_selection("dark", "podsync-light", "podsync-dark")
        refresh_application_colors()
        self.app.processEvents()

    def test_semantic_roles_are_not_guessed_from_hex_values(self):
        a = ThemeColor("#ffffff", "text.primary")
        b = ThemeColor("#ffffff", "canvas.default")
        template = f"color:{a}; background:{b}; border:1px solid #123456;"
        self.switch()
        result = resolve_stylesheet(template)
        self.assertIn(f"color:{paint_css('text.primary')}", result)
        self.assertIn(f"background:{paint_css('canvas.default')}", result)
        self.assertIn("#123456", result)
        self.assertEqual(QColor(paint_css("text.primary")).name(), current_theme().paint("text.primary").css)

    def test_concatenation_and_rich_text_retain_valid_colors(self):
        color = paint_css("text.primary")
        self.assertIn("/*theme:text.primary*/", "color:" + color + ";")
        document = QTextDocument()
        document.setHtml(f'<span style="color:{color}">Example</span>')
        fragment = document.begin().begin().fragment()
        self.assertEqual(fragment.charFormat().foreground().color().name(), str(color))

    def test_global_stylesheet_is_stable_but_background_repaints(self):
        self.window.show()
        self.app.processEvents()
        before_css = self.app.styleSheet()
        before = self.window.grab().toImage().pixelColor(200, 200)
        self.switch()
        after = self.window.grab().toImage().pixelColor(200, 200)
        self.assertEqual(before_css, self.app.styleSheet())
        self.assertGreater(before.lightness(), 200)
        self.assertLess(after.lightness(), 60)

    def test_hidden_styles_refresh_before_show_and_preserve_editing(self):
        container = QWidget()
        layout = QVBoxLayout(container)
        field = QLineEdit("Unsaved playlist name")
        label = QLabel("Hidden page")
        label.setStyleSheet(f"color:{paint_css('text.primary')};")
        layout.addWidget(field)
        layout.addWidget(label)
        self.window.setCentralWidget(container)
        self.window.show()
        label.hide()
        field.setSelection(3, 5)
        old = label.styleSheet()
        self.switch()
        self.assertEqual(label.styleSheet(), old)
        self.assertEqual(field.text(), "Unsaved playlist name")
        self.assertEqual(field.selectedText(), "aved ")
        label.show()
        self.app.processEvents()
        self.assertEqual(label.palette().color(QPalette.ColorRole.WindowText), QColor(paint_css("text.primary")))

    def test_icon_and_label_glyph_follow_theme_without_replacing_artwork(self):
        icon = glyph_icon("music", 24, paint_css("text.primary"))
        before = icon.pixmap(QSize(24, 24)).toImage()
        label = QLabel(self.window)
        set_glyph_pixmap(label, glyph_pixmap("music", 24, paint_css("text.primary")))
        old_key = label.pixmap().cacheKey()
        self.switch()
        refresh_glyph_label(label)
        self.assertNotEqual(icon.pixmap(QSize(24, 24)).toImage(), before)
        self.assertNotEqual(label.pixmap().cacheKey(), old_key)
        artwork = QPixmap(24, 24)
        artwork.fill(QColor("#987654"))
        label.setPixmap(artwork)
        refresh_glyph_label(label)
        self.assertEqual(label.pixmap().cacheKey(), artwork.cacheKey())

    def test_cached_style_reused_after_switch_resolves_current_theme(self):
        label = QLabel("Selection", self.window)
        cached_style = f"color:{paint_css('text.primary')};"
        label.setStyleSheet(cached_style)
        self.window.show()
        self.switch()
        label.setStyleSheet(cached_style)
        self.app.processEvents()
        self.assertEqual(label.palette().color(QPalette.ColorRole.WindowText), QColor(paint_css("text.primary")))

    def test_local_palette_styles_stay_stable_and_repaint_across_repeated_switches(self):
        panel = QWidget()
        panel.setObjectName("palettePanel")
        panel.setStyleSheet(f"QWidget#palettePanel {{ background:{paint_css('canvas.default')}; }}")
        self.window.setCentralWidget(panel)
        self.window.show()
        self.switch()
        stable = panel.styleSheet()
        for mode in ("light", "dark", "light"):
            apply_theme_selection(mode, "podsync-light", "podsync-dark")
            refresh_application_colors()
            self.app.processEvents()
            self.assertEqual(panel.styleSheet(), stable)
            pixel = panel.grab().toImage().pixelColor(100, 100)
            self.assertEqual(pixel, QColor(paint_css("canvas.default")))

    def test_metadata_delegate_uses_new_theme_without_reloading_rows(self):
        from PyQt6.QtCore import Qt
        from PyQt6.QtGui import QPalette
        from PyQt6.QtWidgets import QStyleOptionViewItem, QTableWidget, QTableWidgetItem

        from iopenpod.gui.widgets.MBListView import _SemanticItemDelegate
        table = QTableWidget(1, 1, self.window)
        header = QTableWidgetItem("Advisory")
        header.setData(Qt.ItemDataRole.UserRole, "explicit_flag")
        table.setHorizontalHeaderItem(0, header)
        item = QTableWidgetItem("Explicit")
        item.setData(Qt.ItemDataRole.UserRole, 1)
        table.setItem(0, 0, item)
        table.selectRow(0)
        delegate = _SemanticItemDelegate(table)
        self.switch()
        option = QStyleOptionViewItem()
        delegate.initStyleOption(option, table.model().index(0, 0))
        self.assertEqual(option.palette.color(QPalette.ColorRole.Text), QColor(paint_css("status.danger.text")))
        self.assertIs(table.item(0, 0), item)
        self.assertTrue(item.isSelected())

    def test_unchanged_theme_does_not_restyle_page_on_every_navigation(self):
        class CountingPage(QWidget):
            calls = 0
            def refresh_theme_colors(self):
                self.calls += 1
        page = CountingPage(self.window)
        self.window.show()
        self.switch()
        calls = page.calls
        page.hide()
        page.show()
        self.app.processEvents()
        self.assertEqual(page.calls, calls)

    def test_semantic_refresh_repaints_without_reapplying_unchanged_rules(self):
        from PyQt6.QtCore import QEvent

        from iopenpod.gui.theme_refresh import apply_widget_stylesheet

        class SemanticPanel(QWidget):
            style_changes = 0
            def changeEvent(self, event):
                if event.type() == QEvent.Type.StyleChange:
                    self.style_changes += 1
                super().changeEvent(event)
            def refresh_theme_colors(self):
                apply_widget_stylesheet(self, f"QWidget#semanticPanel {{ background: {paint_css('canvas.default')}; }}")

        panel = SemanticPanel()
        panel.setObjectName("semanticPanel")
        panel.refresh_theme_colors()
        self.window.setCentralWidget(panel)
        self.window.show()
        self.switch()
        previous_changes = panel.style_changes
        for mode in ("light", "dark", "light"):
            apply_theme_selection(mode, "podsync-light", "podsync-dark")
            refresh_application_colors()
            self.app.processEvents()
            self.assertEqual(panel.style_changes, previous_changes)
            self.assertEqual(panel.grab().toImage().pixelColor(100, 100), QColor(paint_css("canvas.default")))


if __name__ == "__main__":
    unittest.main()
