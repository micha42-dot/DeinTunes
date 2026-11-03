import string

import pytest
from PyQt6.QtCore import QPoint, Qt
from PyQt6.QtWidgets import QApplication, QToolTip

from iopenpod.infrastructure.i18n import catalog, language, set_language, tr


@pytest.fixture(autouse=True)
def restore_language():
    before = language()
    yield
    set_language(before)


def test_catalog_preserves_format_fields_and_dynamic_metadata():
    formatter = string.Formatter()
    for source, translations in catalog().items():
        expected = sorted(field for _, field, _, _ in formatter.parse(source) if field is not None)
        for code in ("de", "en"):
            assert translations[code].strip()
            actual = sorted(field for _, field, _, _ in formatter.parse(translations[code]) if field is not None)
            assert actual == expected, (source, code)
    set_language("en")
    assert tr("Musik") == "Music"
    # User values must never pass through the translation dictionary.
    assert tr("{title} · {count} ungehörte Folgen", title="Musik", count=2) == "Musik · 2 unplayed episodes"


def test_installing_same_qt_language_reuses_translator(qapp):
    from iopenpod.infrastructure.i18n import install_qt_language

    set_language("de")
    install_qt_language(qapp)
    german = qapp._deintunes_translator
    install_qt_language(qapp)
    assert qapp._deintunes_translator is german
    set_language("en")
    install_qt_language(qapp)
    assert qapp._deintunes_translator is not german
    assert qapp._deintunes_qt_language == "en"
    set_language("de")
    install_qt_language(qapp)


@pytest.mark.parametrize("code", ["de", "en"])
def test_setting_choice_keeps_persisted_value(qtbot, code):
    from iopenpod.gui.widgets.settingsPage import _SettingsCombo
    set_language(code)
    combo = _SettingsCombo()
    qtbot.addWidget(combo)
    combo.addItem("Light", "theme-id")
    combo.addItem("Dark", "other-id")
    combo.setCurrentText("Dark")
    assert combo.currentText() == "Dark"
    assert combo.currentData() == "other-id"
    assert combo.itemText(0) == ("Hell" if code == "de" else "Light")


@pytest.mark.parametrize("mode", ["light", "dark"])
def test_hover_tooltip_is_readable_in_both_themes(qtbot, mode):
    from iopenpod.gui.styles import app_stylesheet, apply_theme_selection, build_palette, install_desktop_style
    from iopenpod.gui.widgets.sidebarNavButton import SidebarNavButton
    app = QApplication.instance()
    apply_theme_selection(mode, "podsync-light", "podsync-dark")
    install_desktop_style(app)
    app.setPalette(build_palette())
    app.setStyleSheet(app_stylesheet())
    button = SidebarNavButton("Musik")
    qtbot.addWidget(button)
    button.show()
    app.processEvents()
    from PyQt6.QtTest import QTest
    QTest.mouseMove(button, QPoint(10, 10))
    QToolTip.showText(button.mapToGlobal(QPoint(10, 10)), button.toolTip(), button)
    tip = next(w for w in app.topLevelWidgets() if w.metaObject().className() == "QTipLabel" and w.isVisible())
    assert "#ffffe1" in tip.styleSheet()
    assert not tip.testAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)
    picture = tip.grab().toImage()
    color = picture.pixelColor(3, 3)
    assert color.lightness() > 190
    QToolTip.hideText()
