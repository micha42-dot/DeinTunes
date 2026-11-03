import json

from iopenpod.infrastructure.theme_catalog import install_bundled_theme_files


def test_only_unchanged_stock_theme_is_upgraded(tmp_path):
    original = {"name": "PodSync Light", "type": "light", "colors": {
        "accent": "#8B17F6", "accent_light": "#A855F7", "background": "#FFFFFF", "background_alt": "#F5F7FB",
        "surface": "#F1F5F9", "surface_raised": "#FFFFFF", "text_primary": "#172238", "text_secondary": "#526581",
        "text_tertiary": "#607598", "text_disabled": "#8291A7", "border": "#CBD5E1", "danger": "#DC2626",
        "success": "#047857", "warning": "#B45309", "info": "#2563EB"}}
    path = tmp_path / "podsync-light.json"
    path.write_text(json.dumps(original), encoding="utf-8")
    install_bundled_theme_files(tmp_path)
    assert json.loads(path.read_text())["colors"]["accent"] == "#1264D1"
    original["colors"]["accent"] = "#FF5500"
    path.write_text(json.dumps(original), encoding="utf-8")
    install_bundled_theme_files(tmp_path)
    assert json.loads(path.read_text()) == original
    path.unlink()
    install_bundled_theme_files(tmp_path)
    assert not path.exists()


def test_translated_options_preserve_original_values_and_theme_ids():
    from iopenpod.gui.widgets.settingsPage import _SettingsCombo
    from PyQt6.QtWidgets import QApplication
    app = QApplication.instance() or QApplication([])
    combo = _SettingsCombo()
    combo.addItem("Auto", "theme-id")
    combo.addItem("Automatisch")
    combo.addItem("Aus")
    combo.addItem("Off")
    for index, text in enumerate(("Auto", "Automatisch", "Aus", "Off")):
        combo.setCurrentText(text)
        assert combo.currentIndex() == index
        assert combo.currentText() == text
    combo.setCurrentIndex(0)
    assert combo.itemText(0) == "Automatisch"
    assert combo.currentData() == "theme-id"
    combo.close()
    app.processEvents()
