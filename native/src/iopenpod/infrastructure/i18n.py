"""Explicit UI translations. Library metadata and persisted identifiers stay intact."""
import json
from functools import lru_cache

from iopenpod.resources import resource_path

_language = "de"


def language():
    return _language


def set_language(code):
    global _language
    _language = code if code in ("de", "en") else "de"


def install_qt_language(app):
    from PyQt6.QtCore import QLocale, QTranslator
    if getattr(app, "_deintunes_qt_language", None) == language():
        return
    QLocale.setDefault(QLocale("de_DE" if language() == "de" else "en_GB"))
    previous = getattr(app, "_deintunes_translator", None)
    if previous:
        app.removeTranslator(previous)
    translator = QTranslator(app)
    if language() == "de" and translator.load(str(resource_path("assets", "translations", "qtbase_de.qm"))):
        app.installTranslator(translator)
    app._deintunes_translator = translator
    app._deintunes_qt_language = language()


@lru_cache(maxsize=1)
def catalog():
    return json.loads(resource_path("assets", "translations.json").read_text(encoding="utf-8"))


def tr(source, **values):
    entry = catalog().get(source)
    text = entry.get(_language, source) if entry else source
    return text.format(**values) if values else text
