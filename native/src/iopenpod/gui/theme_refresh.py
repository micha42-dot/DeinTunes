"""Retain semantic QSS colors so a palette change need not rebuild the UI.

Comments survive Qt's stylesheet storage, but have no visual effect. Keeping
the role (rather than reverse-mapping hex values) also handles equal colors
that resolve differently in another theme.
"""
from __future__ import annotations

import re
from weakref import WeakKeyDictionary

from PyQt6.QtCore import QEvent, QObject
from PyQt6.QtWidgets import QApplication, QLabel, QWidget

# Global QSS uses palette roles, so Qt need not reparse and repolish the entire
# application on every color change. Local styles retain their exact paints.
GLOBAL_PAINT_ROLES = {
    "canvas.default": "window", "canvas.inset": "dark",
    "border.subtle": "mid", "border.default": "shadow",
    "control.primary.fill": "highlight", "control.primary.hover_fill": "link",
    "control.primary.text": "highlighted-text", "focus.border": "link-visited",
    "text.primary": "text", "text.disabled": "placeholder-text",
    "surface.default": "alternate-base", "surface.inset": "base",
    "surface.raised": "button", "surface.hover": "midlight",
    "modal.background": "light", "menu.background": "tooltip-base",
}


def palette_stylesheet(template: str) -> str:
    return _TOKEN.sub(lambda match: f"palette({GLOBAL_PAINT_ROLES[match[1]]})", template)


def populate_stylesheet_palette(palette) -> None:
    from PyQt6.QtGui import QPalette

    from iopenpod.gui.styles import paint_qcolor

    names = {role.name.lower(): role for role in QPalette.ColorRole}
    for paint, role in GLOBAL_PAINT_ROLES.items():
        palette.setColor(names[role.replace("-", "")], paint_qcolor(paint))


class ThemeColor(str):
    def __new__(cls, value: str, role: str):
        instance = super().__new__(cls, value)
        instance.role = role
        return instance

    def __format__(self, spec: str) -> str:
        from iopenpod.gui.styles import current_theme

        return format(current_theme().paint(self.role).css, spec) + f"/*theme:{self.role}*/"

    def __add__(self, other):
        return f"{self}" + other

    def __radd__(self, other):
        return other + f"{self}"


_TOKEN = re.compile(r"(?:#[a-fA-F0-9]{3,8}|rgba?\([^)]*\)|palette\([^)]*\))/\*theme:([\w.]+)\*/")


def resolve_stylesheet(template: str, *, use_palette: bool = False) -> str:
    from iopenpod.gui.styles import current_theme

    theme = current_theme()
    def resolve(match):
        role = match[1]
        if use_palette and role in GLOBAL_PAINT_ROLES:
            color = f"palette({GLOBAL_PAINT_ROLES[role]})"
        else:
            color = theme.paint(role).css
        return f"{color}/*theme:{role}*/"

    return _TOKEN.sub(resolve, template)


def apply_widget_stylesheet(widget: QWidget, template: str) -> bool:
    """Keep semantic palette rules stable and avoid unnecessary subtree restyles."""
    stylesheet = resolve_stylesheet(template, use_palette=True)
    if widget.styleSheet() == stylesheet:
        return False
    widget.setStyleSheet(stylesheet)
    return True


def refresh_widget_colors(widget: QWidget) -> None:
    """Recolor one widget without touching models, selection or workers."""
    old = widget.styleSheet()
    repolished = False
    if "/*theme:" in old:
        # Stable palette references avoid reparsing ancestor stylesheets (and
        # all their child controls) on every subsequent theme change. Rich text
        # below still needs concrete colors; it cannot interpret QSS palettes.
        new = resolve_stylesheet(old, use_palette=True)
        if new != old:
            widget.setStyleSheet(new)
            repolished = True
    if isinstance(widget, QLabel) and "/*theme:" in widget.text():
        widget.setText(resolve_stylesheet(widget.text()))
    if isinstance(widget, QLabel):
        from iopenpod.gui.glyphs import refresh_glyph_label

        refresh_glyph_label(widget)
    refresh = getattr(widget, "refresh_theme_colors", None)
    if refresh is not None:
        refresh()
    # Qt caches palette(...) brushes in stylesheet render rules. Changing the
    # application palette alone does not invalidate those per-widget rules.
    if not repolished:
        widget.style().unpolish(widget)
        widget.style().polish(widget)
    widget.update()


class _ThemeRefreshFilter(QObject):
    def __init__(self, parent):
        super().__init__(parent)
        self.revision = 0
        self.applied = WeakKeyDictionary()
        self.refreshing = False

    def refresh(self, widget):
        if self.applied.get(widget) == self.revision:
            return
        self.applied[widget] = self.revision
        refresh_widget_colors(widget)

    def eventFilter(self, watched, event):
        # Hidden pages are updated before they first paint, not on the user's
        # critical theme-toggle path. No timers or background UI mutations.
        if self.refreshing:
            return False
        if event.type() == QEvent.Type.Show and isinstance(watched, QWidget):
            self.refresh(watched)
        elif event.type() == QEvent.Type.StyleChange and isinstance(watched, QWidget) and watched.isVisible():
            # A control may reuse a cached stylesheet when selection changes.
            # Resolve only its own tokens; do not recurse into hidden pages.
            old = watched.styleSheet()
            if "/*theme:" in old:
                new = resolve_stylesheet(old, use_palette=True)
                if new != old:
                    watched.setStyleSheet(new)
        return False


def refresh_application_colors() -> None:
    from iopenpod.gui.styles import app_stylesheet, build_palette, install_desktop_style

    app = QApplication.instance()
    if not isinstance(app, QApplication):
        return
    if not hasattr(app, "_podsync_theme_filter"):
        app._podsync_theme_filter = _ThemeRefreshFilter(app)
        app.installEventFilter(app._podsync_theme_filter)
    refresh_filter = app._podsync_theme_filter
    refresh_filter.revision += 1
    refresh_filter.refreshing = True
    try:
        install_desktop_style(app)
        app.setPalette(build_palette())
        stylesheet = app_stylesheet()
        if app.styleSheet() != stylesheet:
            app.setStyleSheet(stylesheet)
        for widget in app.allWidgets():
            if widget.isVisible():
                refresh_filter.refresh(widget)
    finally:
        refresh_filter.refreshing = False
