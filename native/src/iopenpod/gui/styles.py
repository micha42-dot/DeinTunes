"""
Centralized style definitions for iOpenPod.

All colors, dimensions, and reusable stylesheet fragments live here so that
every widget draws from a single visual language.
"""

from __future__ import annotations

import re
import sys
from dataclasses import dataclass
from typing import TYPE_CHECKING

from PyQt6.QtGui import QColor, QPalette

from iopenpod.application.device_identity import resolve_ipod_image_color
from iopenpod.infrastructure.theme_catalog import load_theme_catalog
from iopenpod.infrastructure.theme_renderer import Color, ResolvedTheme, render_theme
from iopenpod.infrastructure.theme_runtime import ThemeRuntime

if TYPE_CHECKING:
    from PyQt6.QtWidgets import QFrame, QLabel, QScrollArea, QWidget

# ── Cross-platform font ─────────────────────────────────────────────────────

if sys.platform == "darwin":
    FONT_FAMILY = ".AppleSystemUIFont"
    MONO_FONT_FAMILY = "Menlo"
    _CSS_FONT_STACK = '".AppleSystemUIFont", "Helvetica Neue"'
elif sys.platform == "win32":
    FONT_FAMILY = "Segoe UI"
    MONO_FONT_FAMILY = "Consolas"
    _CSS_FONT_STACK = '"Segoe UI"'
else:
    FONT_FAMILY = "Noto Sans"
    MONO_FONT_FAMILY = "Noto Sans Mono"
    _CSS_FONT_STACK = (
        '"Noto Sans", "Noto Sans Symbols 2", "Noto Emoji",'
        ' "Ubuntu", "DejaVu Sans"'
    )

# ── Theme runtime ──────────────────────────────────────────────────────────
#
# The catalog owns authored JSON, the renderer owns all paint recipes, and the
# runtime holds exactly one immutable resolved result for every GUI consumer.
_INITIAL_THEME = render_theme(load_theme_catalog().get("dark"))
_THEME_RUNTIME = ThemeRuntime(_INITIAL_THEME)

# Accent and artwork colors are normalized toward these contrast targets by
# the application. Theme files intentionally never configure these mechanics.
ACCENT_CONTRAST_TARGET = 3.35
GRID_ART_CONTRAST_TARGET = 3.35
_MATCH_IPOD_NEUTRAL_PREFIX = "match-ipod-neutral:"
_MATCH_IPOD_NEUTRAL_BLEND = 0.35


def current_theme() -> ResolvedTheme:
    """Return the immutable resolved theme for shared GUI styling helpers."""

    return _THEME_RUNTIME.current


def paint_css(name: str) -> str:
    """Return one documented application paint as a Qt stylesheet color."""

    if "." not in name:
        raise ValueError(f"{name!r} is a legacy token, not an application paint")
    from iopenpod.gui.theme_refresh import ThemeColor

    return ThemeColor(current_theme().paint(name).css, name)


def paint_qcolor(name: str) -> QColor:
    """Return one documented application paint for imperative Qt painting."""

    color = current_theme().paint(name).color
    return QColor(color.red, color.green, color.blue, color.alpha)


def _detect_system_dark() -> bool:
    """Return whether the current OS appearance is dark, defaulting safely."""

    try:
        from PyQt6.QtCore import Qt
        from PyQt6.QtGui import QPalette as _QPalette
        from PyQt6.QtWidgets import QApplication

        app = QApplication.instance()
        if isinstance(app, QApplication):
            hints = app.styleHints()
            if hints is not None:
                scheme = hints.colorScheme()
                if scheme == Qt.ColorScheme.Dark:
                    return True
                if scheme == Qt.ColorScheme.Light:
                    return False
            bg = app.palette().color(_QPalette.ColorRole.Window)
            return bg.lightnessF() < 0.5
    except Exception:
        pass
    return True


def _detect_system_high_contrast() -> bool:
    """Return whether the current OS palette indicates increased contrast."""

    try:
        from PyQt6.QtGui import QPalette as _QPalette
        from PyQt6.QtWidgets import QApplication

        app = QApplication.instance()
        if isinstance(app, QApplication):
            palette = app.palette()
            background = palette.color(_QPalette.ColorRole.Window)
            foreground = palette.color(_QPalette.ColorRole.WindowText)
            return abs(foreground.lightnessF() - background.lightnessF()) > 0.9
    except Exception:
        pass
    return False


def apply_theme(
    theme: str = "dark",
    high_contrast: str = "off",
    accent_color: str = "blue",
) -> ResolvedTheme:
    """Resolve one theme preference set and replace the active runtime theme."""

    effective_theme = (
        "dark" if _detect_system_dark() else "light"
    ) if theme == "system" else theme
    definition = load_theme_catalog().get(effective_theme)
    high_contrast_enabled = (
        _detect_system_high_contrast() if high_contrast == "system" else high_contrast == "on"
    )
    accent_override = None
    if accent_color.startswith(_MATCH_IPOD_NEUTRAL_PREFIX):
        neutral_ipod = Color.try_from_hex(
            accent_color.removeprefix(_MATCH_IPOD_NEUTRAL_PREFIX)
        )
        if neutral_ipod is not None:
            accent_override = Color.from_hex(definition.colors["accent"]).mixed_with(
                neutral_ipod,
                _MATCH_IPOD_NEUTRAL_BLEND,
            )
    elif accent_color and accent_color not in ("blue", "match-ipod"):
        accent_override = Color.try_from_hex(accent_color)
    resolved_theme = render_theme(
        definition,
        high_contrast=high_contrast_enabled,
        accent_override=accent_override,
        accent_contrast_target=ACCENT_CONTRAST_TARGET,
    )
    _THEME_RUNTIME.replace(resolved_theme)
    return resolved_theme


def apply_theme_selection(
    mode: str,
    light_theme: str,
    dark_theme: str,
    high_contrast: str = "off",
    accent_color: str = "blue",
) -> bool:
    """Apply a selected theme and report whether its rendered appearance changed.

    The public seam replaces the immutable runtime consumed by all GUI code.
    """

    previous_theme = current_theme()
    if mode == "light":
        theme = light_theme
    elif mode == "dark":
        theme = dark_theme
    else:
        theme = dark_theme if _detect_system_dark() else light_theme
    resolved_theme = apply_theme(theme, high_contrast, accent_color)
    return (
        previous_theme.is_dark != resolved_theme.is_dark
        or previous_theme.high_contrast != resolved_theme.high_contrast
        or previous_theme.paints != resolved_theme.paints
    )


# Named accent color presets (settings value → hex).
ACCENT_PRESETS: dict[str, str] = {
    "blue": "",           # legacy key: use theme default
    "match-ipod": "",     # resolved at runtime from device info
    "preset-blue": "#409cff",
    "red": "#d94040",
    "orange": "#d98030",
    "gold": "#c8a840",
    "green": "#48a848",
    "teal": "#38a0a0",
    "purple": "#8040c8",
    "pink": "#d05090",
}


def resolve_accent_color(
    setting: str,
    ipod_image: str = "",
) -> str:
    """Turn an ``accent_color`` setting value into a hex string.

    Returns ``"blue"`` (meaning use theme default) when no override applies.
    Neutral Match iPod colors return an internal value that ``apply_theme``
    blends with the selected theme's accent.
    """
    if setting == "blue":
        return "blue"
    if setting == "match-ipod":
        if ipod_image:
            rgb = resolve_ipod_image_color(ipod_image)
            if rgb is not None:
                # Achromatic finishes need the selected theme to retain a
                # useful hue, so defer their blend until ``apply_theme`` has
                # the selected theme's authored accent.
                r_min, r_max = min(rgb), max(rgb)
                saturation = r_max - r_min
                # Saturation < 15 indicates grayscale (white/silver/black/gray).
                if saturation < 15:
                    return _MATCH_IPOD_NEUTRAL_PREFIX + f"#{rgb[0]:02x}{rgb[1]:02x}{rgb[2]:02x}"
                return f"#{rgb[0]:02x}{rgb[1]:02x}{rgb[2]:02x}"
        return "blue"  # no iPod connected — fall back to default
    # Named preset
    hex_val = ACCENT_PRESETS.get(setting, "")
    if hex_val:
        return hex_val
    # Might be a raw hex from a future custom picker
    if setting.startswith("#") and len(setting) == 7:
        return setting
    return "blue"


def _clamp_byte(value: float) -> int:
    return max(0, min(255, int(round(value))))


def _css_rgb_tuple(css: str) -> tuple[int, int, int] | None:
    """Parse a CSS-ish color into an RGB tuple."""
    color = QColor(css)
    if color.isValid():
        return color.red(), color.green(), color.blue()

    match = re.match(
        r"rgba?\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)",
        str(css).strip(),
    )
    if match:
        return (
            _clamp_byte(int(match.group(1))),
            _clamp_byte(int(match.group(2))),
            _clamp_byte(int(match.group(3))),
        )
    return None




def _contrast_ratio(
    a: tuple[int, int, int],
    b: tuple[int, int, int],
) -> float:
    return Color(*a).contrast_ratio(Color(*b))


def _normalize_rgb_for_contrast(
    rgb: tuple[int, int, int],
    background: tuple[int, int, int],
    target_ratio: float,
) -> tuple[int, int, int]:
    """Delegate contrast normalization to the Theme Renderer color model."""

    return Color(*rgb).normalized_for_contrast(Color(*background), target_ratio).rgb


def display_accent_rgb(
    rgb: tuple[int, int, int],
    background: str | tuple[int, int, int] | None = None,
    target_ratio: float | None = None,
) -> tuple[int, int, int]:
    """Normalize an accent/artwork RGB color for current app background."""
    if background is None:
        bg_rgb = current_theme().paint("canvas.default").color.rgb
    elif isinstance(background, tuple):
        bg_rgb = background
    else:
        bg_rgb = _css_rgb_tuple(background)

    if bg_rgb is None:
        bg_rgb = current_theme().paint("canvas.default").color.rgb

    target = target_ratio
    if target is None:
        target = GRID_ART_CONTRAST_TARGET
    if current_theme().high_contrast:
        target = max(float(target), 4.5)
    return _normalize_rgb_for_contrast(rgb, bg_rgb, float(target))




def text_rgb_for_background(rgb: tuple[int, int, int]) -> tuple[int, int, int]:
    """Pick black or white text, whichever contrasts more with ``rgb``."""
    white = (255, 255, 255)
    black = (18, 18, 24)
    return white if _contrast_ratio(white, rgb) >= _contrast_ratio(black, rgb) else black


def _parse_color(css: str) -> QColor:
    """Parse a CSS color string (hex or ``rgba(r,g,b,a)``) into a QColor."""
    c = QColor(css)
    if c.isValid():
        return c
    import re
    m = re.match(r'rgba?\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)(?:\s*,\s*(\d+))?\s*\)', css.strip())
    if m:
        r, g, b = int(m.group(1)), int(m.group(2)), int(m.group(3))
        a = int(m.group(4)) if m.group(4) else 255
        return QColor(r, g, b, a)
    return QColor("white" if current_theme().is_dark else "black")


def build_palette() -> QPalette:
    """Build a QPalette from the current resolved theme."""
    pal = QPalette()
    theme = current_theme()
    bg = QColor(paint_css("canvas.default"))
    base = bg.darker(110) if theme.is_dark else bg.lighter(105)
    alt = QColor(paint_css("canvas.inset"))
    text = _parse_color(paint_css("text.primary"))
    accent = QColor(paint_css("control.primary.fill"))
    pal.setColor(QPalette.ColorRole.Window, bg)
    pal.setColor(QPalette.ColorRole.WindowText, text)
    pal.setColor(QPalette.ColorRole.Base, base)
    pal.setColor(QPalette.ColorRole.AlternateBase, alt)
    pal.setColor(QPalette.ColorRole.Text, text)
    pal.setColor(QPalette.ColorRole.Button, alt)
    pal.setColor(QPalette.ColorRole.ButtonText, text)
    pal.setColor(QPalette.ColorRole.Highlight, accent)
    pal.setColor(QPalette.ColorRole.HighlightedText, QColor(paint_css("control.primary.text")))
    pal.setColor(QPalette.ColorRole.Mid, alt)
    pal.setColor(QPalette.ColorRole.Dark, bg.darker(130))
    pal.setColor(QPalette.ColorRole.Midlight, alt.lighter(120))
    pal.setColor(QPalette.ColorRole.Shadow, _parse_color(paint_css("effect.elevation_deep_shadow")))
    pal.setColor(QPalette.ColorRole.Light, alt.lighter(140))
    pal.setColor(QPalette.ColorRole.ToolTipBase, QColor(paint_css("tooltip.background")))
    pal.setColor(QPalette.ColorRole.ToolTipText, text)
    from iopenpod.gui.theme_refresh import populate_stylesheet_palette

    populate_stylesheet_palette(pal)
    pal.setColor(QPalette.ColorRole.Base, paint_qcolor("canvas.default"))
    pal.setColor(QPalette.ColorRole.AlternateBase, paint_qcolor("table.row.alternate_fill"))
    pal.setColor(QPalette.ColorRole.Accent, accent)
    for role in (QPalette.ColorRole.Text, QPalette.ColorRole.WindowText, QPalette.ColorRole.ButtonText):
        pal.setColor(QPalette.ColorGroup.Disabled, role, paint_qcolor("text.disabled"))
    return pal


def install_desktop_style(app) -> None:
    """One standard Qt renderer for both palettes; no full style swap on toggle.

    Windows theme-engine styles do not reliably honor an application dark
    palette. NativeMenu deliberately retains the separate Windows menu style.
    """
    from iopenpod.gui.tooltips import install_tooltips
    install_tooltips(app)
    key = "Fusion"
    if app.property("podsyncControlStyle") != key:
        app.setStyle(key)
        app.setProperty("podsyncControlStyle", key)


class Metrics:
    """Shared dimension constants ( in-place by ``apply_scaling``)."""
    BORDER_RADIUS = 10
    BORDER_RADIUS_SM = 6
    BORDER_RADIUS_MD = 10
    BORDER_RADIUS_LG = 12
    BORDER_RADIUS_XL = 16

    # Library grid cards are explicit; artwork is inset by the shared margin
    # on both sides so the card surface remains visible around the artwork.
    GRID_ITEM_W = 180
    GRID_ITEM_H = 228
    GRID_CARD_MARGIN = 5
    GRID_ART_SIZE = GRID_ITEM_W - (GRID_CARD_MARGIN * 2)
    GRID_SPACING = 18
    GRID_MARGIN_X = 28
    GRID_MARGIN_Y = 12
    GRID_CARD_SPACING = 6
    GRID_TEXT_HEIGHT = 22
    GRID_SUBTITLE_HEIGHT = 20
    GRID_CARD_RADIUS = 8
    GRID_ART_RADIUS = 6

    GRID_ITEM_PRESET_LARGE = "large"
    GRID_ITEM_PRESET_SMALL = "small"

    _GRID_ITEM_BASES = {
        "GRID_ITEM_W": 180,
        "GRID_ITEM_H": 228,
        "GRID_CARD_MARGIN": 5,
        "GRID_SPACING": 18,
        "GRID_MARGIN_X": 28,
        "GRID_MARGIN_Y": 12,
        "GRID_CARD_SPACING": 6,
        "GRID_CARD_RADIUS": 8,
        "GRID_ART_RADIUS": 6,
    }

    _GRID_ITEM_PRESET_FACTORS = {
        GRID_ITEM_PRESET_LARGE: 1.0,
        GRID_ITEM_PRESET_SMALL: 0.84,
    }

    SIDEBAR_WIDTH = 288
    SCROLLBAR_W = 8
    SCROLLBAR_MIN_H = 36

    BTN_PADDING_V = 8
    BTN_PADDING_H = 16

    # Text roles use points consistently. Icon sizes are a separate scale.
    # Keep everyday controls at the same size across library and settings views.
    FONT_XS = 9
    FONT_SM = 9
    FONT_MD = 10
    FONT_LG = 11
    FONT_XL = 11
    FONT_XXL = 12
    FONT_TITLE = 13
    FONT_PAGE_TITLE = 14
    FONT_HERO = 16
    FONT_SIDEBAR = 10
    FONT_SIDEBAR_SECTION = 9
    FONT_GRID_TITLE = 11
    FONT_GRID_SUBTITLE = 9
    FONT_BROWSER_TITLE = 12
    FONT_BROWSER_SEARCH = 10

    FONT_ICON_SM = 16
    FONT_ICON_MD = 24
    FONT_ICON_LG = 42
    FONT_ICON_XL = 52

    _FONT_BASES = {
        "FONT_XS": 9, "FONT_SM": 9, "FONT_MD": 10, "FONT_LG": 11,
        "FONT_XL": 11, "FONT_XXL": 12, "FONT_TITLE": 13,
        "FONT_PAGE_TITLE": 14, "FONT_HERO": 16,
        "FONT_SIDEBAR": 10, "FONT_SIDEBAR_SECTION": 9,
        "FONT_GRID_TITLE": 11, "FONT_GRID_SUBTITLE": 9,
        "FONT_BROWSER_TITLE": 12, "FONT_BROWSER_SEARCH": 10,
        "FONT_ICON_SM": 16, "FONT_ICON_MD": 24,
        "FONT_ICON_LG": 42, "FONT_ICON_XL": 52,
    }

    @classmethod
    def apply_font_scale(cls, scale_label: str = "100%") -> None:
        """Scale all FONT_* attributes by the given percentage label."""
        try:
            factor = int(scale_label.replace("%", "")) / 100.0
        except (ValueError, AttributeError):
            factor = 1.0
        factor = max(0.5, min(factor, 2.0))
        for attr, base in cls._FONT_BASES.items():
            setattr(cls, attr, max(6, round(base * factor)))
        # Grid captions have explicit line boxes so pooled cards retain stable
        # geometry. Scale those boxes with their fonts to avoid clipping at
        # accessibility sizes; apply_grid_item_scale() then derives card height.
        cls.GRID_TEXT_HEIGHT = max(12, round(22 * factor))
        cls.GRID_SUBTITLE_HEIGHT = max(12, round(20 * factor))

    @classmethod
    def apply_grid_item_scale(cls, preset: str = GRID_ITEM_PRESET_LARGE) -> None:
        """Scale grid card dimensions for the chosen size preset."""

        normalized = str(preset).strip().lower().replace("-", "_").replace(" ", "_")
        factor = cls._GRID_ITEM_PRESET_FACTORS.get(normalized, 1.0)

        for attr, base in cls._GRID_ITEM_BASES.items():
            value = 0 if base == 0 else max(1, round(base * factor))
            setattr(cls, attr, value)

        cls.GRID_ART_SIZE = max(1, cls.GRID_ITEM_W - (cls.GRID_CARD_MARGIN * 2))
        cls.GRID_ITEM_H = max(
            cls.GRID_ITEM_H,
            (cls.GRID_CARD_MARGIN * 2)
            + cls.GRID_ART_SIZE
            + cls.GRID_CARD_SPACING
            + cls.GRID_TEXT_HEIGHT
            + cls.GRID_SUBTITLE_HEIGHT,
        )


class Design:
    """iOpenPod design language primitives.

    Desktop-HIG baseline: restrained hierarchy, predictable control sizes,
    visible affordances, consistent state changes, and 4px-grid spacing.
    """

    GRID = 4
    PAGE_MARGIN = 16
    CONTENT_GAP = 12
    CONTROL_GAP = 8

    CONTROL_RADIUS = 6
    PANEL_RADIUS = 8
    CHIP_RADIUS = 999

    CONTROL_HEIGHT_SM = 32
    CONTROL_HEIGHT_MD = 32
    CONTROL_HEIGHT_LG = 36
    ICON_BUTTON_SIZE = 32

    FIELD_PADDING_V = 4
    FIELD_PADDING_H = 12
    SPIN_PADDING_H = 8
    FIELD_CONTENT_HEIGHT = 22

    BUTTON_WEIGHT = 500
    BUTTON_WEIGHT_STRONG = 600

    # macOS source-list geometry.
    SIDEBAR_ROW_HEIGHT = 32
    SIDEBAR_ICON_SIZE = 18
    SIDEBAR_OUTER_MARGIN = 12
    SIDEBAR_ROW_RADIUS = 3
    SIDEBAR_ROW_PADDING = 12
    SIDEBAR_SECTION_GAP = 8


# ── Custom proxy style for scrollbar painting ───────────────────────────────


@dataclass(frozen=True)
class ScrollbarAppearance:
    """Shared scrollbar contract for the proxy and the QSS fallback adapter."""

    width: int
    min_handle_extent: int
    edge_inset: int
    thumb_paint: str
    thumb_hover_paint: str
    thumb_press_paint: str


def scrollbar_appearance() -> ScrollbarAppearance:
    """Return the one theme-aware visual contract for every app scrollbar."""

    return ScrollbarAppearance(
        width=Metrics.SCROLLBAR_W,
        min_handle_extent=Metrics.SCROLLBAR_MIN_H,
        edge_inset=2,
        thumb_paint="effect.scrollbar.thumb",
        thumb_hover_paint="effect.scrollbar.thumb_hover",
        thumb_press_paint="effect.scrollbar.thumb_press",
    )




def scrollbar_css(
    *,
    owner_selector: str = "",
    orient: str = "vertical",
) -> str:
    """Return shared scrollbar styling for nested views.

    Native controls use Fusion; views needing a custom scrollbar use this helper.
    ``QScrollBar::handle:vertical`` is the Qt-required selector order.
    """

    appearance = scrollbar_appearance()
    scope = f"{owner_selector} " if owner_selector else ""
    bar = f"{scope}QScrollBar"
    oriented_bar = f"{bar}:{orient}"
    handle = f"{bar}::handle:{orient}"
    add_line = f"{bar}::add-line:{orient}"
    sub_line = f"{bar}::sub-line:{orient}"
    add_page = f"{bar}::add-page:{orient}"
    sub_page = f"{bar}::sub-page:{orient}"
    radius = max((appearance.width - appearance.edge_inset * 2) // 2, 1)
    extent = "width" if orient == "vertical" else "height"
    min_extent = "min-height" if orient == "vertical" else "min-width"
    arrows = ("up-arrow", "down-arrow") if orient == "vertical" else ("left-arrow", "right-arrow")

    return f"""
        {oriented_bar} {{
            background: transparent;
            {extent}: {appearance.width}px;
            margin: 0;
            padding: {appearance.edge_inset}px;
            border: none;
        }}
        {handle} {{
            background: {paint_css(appearance.thumb_paint)};
            border: none;
            border-radius: {radius}px;
            {min_extent}: {appearance.min_handle_extent}px;
        }}
        {handle}:hover {{ background: {paint_css(appearance.thumb_hover_paint)}; }}
        {handle}:pressed {{ background: {paint_css(appearance.thumb_press_paint)}; }}
        {add_line}, {sub_line} {{
            border: none; background: none; height: 0px; width: 0px;
        }}
        {add_page}, {sub_page} {{ background: transparent; }}
        {bar}::{arrows[0]}:{orient}, {bar}::{arrows[1]}:{orient} {{
            image: none; background: transparent; width: 0px; height: 0px;
        }}
    """


def _button_size_tokens(size: str) -> tuple[int, int, str]:
    """Return (min-height, font-size, padding) for a design-system button."""
    if size == "sm":
        return (
            Design.CONTROL_HEIGHT_SM,
            Metrics.FONT_SM,
            f"0px {Design.GRID * 3}px",
        )
    if size == "lg":
        return (
            Design.CONTROL_HEIGHT_LG,
            Metrics.FONT_LG,
            f"0px {Design.GRID * 5}px",
        )
    return (
        Design.CONTROL_HEIGHT_MD,
        Metrics.FONT_MD,
        f"0px {Design.GRID * 4}px",
    )


def btn_css(
    bg=None, bg_hover=None, bg_press=None, fg=None, border="none", radius=None,
    padding=None, bg_disabled=None, fg_disabled=None, extra="", min_height=None,
    min_width=None, font_size=None, font_weight=None,
) -> str:
    """Keep layout hints; leave control painting, focus and states to Qt."""
    rules = [f"font-size: {font_size or Metrics.FONT_MD}pt;"]
    if min_height is not None:
        rules.append(f"min-height: {min_height}px;")
    if min_width is not None:
        rules.append(f"min-width: {min_width}px;")
    if padding is not None:
        rules.append(f"padding: {padding};")
    return "QPushButton { " + " ".join(rules) + extra + " }"


def button_css(role: str = "secondary", size: str = "md", *, extra: str = "") -> str:
    """Uniform platform command buttons; destructive actions use confirmation."""
    height, font_size, _ = _button_size_tokens(size)
    return btn_css(min_height=height - 4, font_size=font_size, padding="0px 10px", extra=extra)


def accent_btn_css(size: str = "md") -> str:
    """Primary action button."""
    return button_css("primary", size)


def danger_btn_css(size: str = "md") -> str:
    """Destructive action button (red)."""
    return button_css("danger", size)


def icon_btn_css(
    size: int | None = None,
    *,
    bg: str = "transparent",
    bg_hover: str | None = None,
    bg_press: str | None = None,
    fg: str | None = None,
    border: str = "none",
    radius: int | None = None,
) -> str:
    """Square icon/symbol button with stable hit target."""
    if size is None:
        size = Design.ICON_BUTTON_SIZE
    if bg_hover is None:
        bg_hover = paint_css("control.quiet.hover_fill")
    if bg_press is None:
        bg_press = paint_css("control.quiet.pressed_fill")
    if fg is None:
        fg = paint_css("text.secondary")
    if radius is None:
        radius = Design.CONTROL_RADIUS
    return btn_css(
        bg=bg,
        bg_hover=bg_hover,
        bg_press=bg_press,
        fg=fg,
        border=border,
        radius=radius,
        padding="0px",
        bg_disabled="transparent",
        fg_disabled=paint_css("text.disabled"),
        font_size=Metrics.FONT_MD,
        font_weight=Design.BUTTON_WEIGHT,
        extra=(
            f"min-width: {size}px; max-width: {size}px; "
            f"min-height: {size}px; max-height: {size}px;"
        ),
    )


def chip_btn_css(size: str = "sm", *, checked_accent: bool = True) -> str:
    """Checkable controls retain the platform's pressed/checked appearance."""
    return button_css("secondary", size)


def back_btn_css() -> str:
    """Compact arrow-only back button used by full-page app chrome."""
    size = Design.ICON_BUTTON_SIZE
    return btn_css(
        padding="0px",
        radius=Metrics.BORDER_RADIUS_SM,
        extra=(
            f"min-width: {size}px; max-width: {size}px; "
            f"min-height: {size}px; max-height: {size}px;"
        ),
    )


def input_css(radius=None, padding=None, *, min_height=None, font_size=None, font_weight=None) -> str:
    return _field_geometry("QLineEdit, QTextEdit, QPlainTextEdit", min_height, font_size)


def combo_css(radius=None, padding=None, *, min_height=None, font_size=None, font_weight=None) -> str:
    return _field_geometry("QComboBox, QDateEdit", min_height, font_size)


def spin_css(radius=None, padding=None, *, min_height=None, font_size=None) -> str:
    return _field_geometry("QSpinBox, QDoubleSpinBox", min_height, font_size)


def _field_geometry(selector, min_height=None, font_size=None):
    height = Design.FIELD_CONTENT_HEIGHT if min_height is None else min_height
    return f"{selector} {{ min-height: {height}px; font-size: {font_size or Metrics.FONT_MD}pt; }}"


def checkbox_css(font_size: int | None = None) -> str:
    """Standard checkbox stylesheet."""
    if font_size is None:
        font_size = Metrics.FONT_MD
    font_size_rule = f"font-size: {font_size}pt;" if font_size is not None else ""
    return f"""
        QCheckBox {{
            font-family: {_CSS_FONT_STACK};
            {font_size_rule}
            spacing: 8px;
        }}
    """


def title_input_css(*, min_height: int | None = None) -> str:
    """Borderless title field with an optional QSS content-box minimum."""
    min_height_rule = (
        f"min-height: {min_height}px;" if min_height is not None else ""
    )
    return f"""
        QLineEdit {{
            background: transparent;
            border: none;
            border-bottom: 1px solid {paint_css('border.subtle')};
            color: {paint_css('text.primary')};
            font-family: {_CSS_FONT_STACK};
            font-size: {Metrics.FONT_PAGE_TITLE}pt;
            font-weight: {Design.BUTTON_WEIGHT_STRONG};
            padding: 4px 2px 4px 2px;
            {min_height_rule}
        }}
        QLineEdit:hover {{
            border-bottom-color: {paint_css('border.default')};
        }}
        QLineEdit:focus {{
            border-bottom-color: {paint_css('focus.border')};
        }}
    """


def link_btn_css() -> str:
    """Transparent text-link button (no background, accent-colored text)."""
    return f"""
        QPushButton {{
            background: transparent;
            border: none;
            color: {paint_css('control.primary.fill')};
            padding: 0;
            text-align: left;
        }}
        QPushButton:hover {{
            color: {paint_css('control.primary.hover_fill')};
            text-decoration: underline;
        }}
        QPushButton:pressed {{
            color: {paint_css('control.primary.fill')};
        }}
    """


# ── Button style presets (functions — resolved at call time so scaling applies)


@dataclass(frozen=True)
class SidebarNavState:
    """Canonical visual state shared by every sidebar navigation adapter."""

    background: str
    hover_background: str
    pressed_background: str
    text: str
    icon: str
    weight: int


def sidebar_nav_state(
    selected: bool,
    *,
    enabled: bool = True,
    dimmed: bool = False,
) -> SidebarNavState:
    """Resolve sidebar colors and weight from semantic navigation state."""

    if not enabled:
        return SidebarNavState(
            background="transparent",
            hover_background=paint_css("surface.hover"),
            pressed_background=paint_css("surface.default"),
            text=paint_css("text.disabled"),
            icon=paint_css("text.disabled"),
            weight=400,
        )
    if selected:
        return SidebarNavState(
            background=paint_css("surface.active"),
            hover_background=paint_css("surface.active"),
            pressed_background=paint_css("surface.raised"),
            text=paint_css("text.primary"),
            icon=paint_css("control.primary.fill"),
            weight=Design.BUTTON_WEIGHT_STRONG,
        )
    if dimmed:
        return SidebarNavState(
            background="transparent",
            hover_background=paint_css("surface.hover"),
            pressed_background=paint_css("surface.default"),
            text=paint_css("text.disabled"),
            icon=paint_css("text.disabled"),
            weight=400,
        )
    return SidebarNavState(
        background="transparent",
        hover_background=paint_css("surface.hover"),
        pressed_background=paint_css("surface.default"),
        text=paint_css("text.primary"),
        icon=paint_css("text.secondary"),
        weight=400,
    )


def sidebar_panel_css(object_name: str) -> str:
    """Canonical sidebar panel surface and trailing seam."""

    return f"""
        QFrame#{object_name} {{
            background: {paint_css('chrome.sidebar.fill')};
            border: none;
            border-right: 1px solid {paint_css('border.subtle')};
        }}
    """


def sidebar_item_view_css(
    selector: str = "QListWidget",
    *,
    background: str | None = None,
    outer_margin: int | None = None,
) -> str:
    """Canonical source-list styling for QListWidget-based sidebars.

    ``background="transparent"`` lets an embedded list inherit its host
    panel's surface without painting a second rectangular layer.
    """

    normal = sidebar_nav_state(False)
    selected = sidebar_nav_state(True)
    viewport_background = paint_css("chrome.sidebar.fill") if background is None else background
    margin = Design.SIDEBAR_OUTER_MARGIN if outer_margin is None else outer_margin
    return f"""
        {selector} {{
            background: {viewport_background};
            border: none;
            outline: none;
            padding: {margin}px;
        }}
        {selector}::viewport {{
            background: {viewport_background};
        }}
        {selector}::item {{
            min-height: {Design.SIDEBAR_ROW_HEIGHT}px;
            padding: 0px {Design.SIDEBAR_ROW_PADDING}px;
            margin: 0px;
            border: none;
            border-radius: {Design.SIDEBAR_ROW_RADIUS}px;
            color: {normal.text};
            font-size: {Metrics.FONT_SIDEBAR}pt;
            font-weight: {normal.weight};
        }}
        {selector}::item:selected {{
            background: {selected.background};
            color: {selected.text};
            font-weight: {selected.weight};
        }}
        {selector}::item:hover:!selected {{
            background: {normal.hover_background};
            color: {normal.text};
        }}
    """


def sidebar_nav_css(*, selected=False, enabled=True, dimmed=False) -> str:
    state = sidebar_nav_state(selected, enabled=enabled, dimmed=dimmed)
    return f"""
        QPushButton {{ background: {state.background}; color: {state.text};
            border: none; border-radius: {Design.SIDEBAR_ROW_RADIUS}px; text-align: left;
            min-height: {Design.SIDEBAR_ROW_HEIGHT}px; padding: 0px {Design.SIDEBAR_ROW_PADDING}px;
            font-size: {Metrics.FONT_SIDEBAR}pt; font-weight: {state.weight}; }}
        QPushButton:hover {{ background: {state.hover_background}; }}
        QPushButton:pressed {{ background: {state.pressed_background}; }}
        QPushButton:disabled {{ color: {paint_css('text.disabled')}; background: transparent; }}
    """






def table_css() -> str:
    """Quiet table surfaces, standard selection and native checkbox indicators."""
    return f"""
        QTableView, QTreeView {{ font-size: {Metrics.FONT_MD}pt;
            background: {paint_css('canvas.default')}; color: {paint_css('text.primary')}; border: none;
            selection-background-color: {paint_css('control.primary.fill')};
            selection-color: {paint_css('control.primary.text')}; }}
        QTableView::item, QTreeView::item {{ padding: 4px 8px; }}
        QHeaderView::section {{ padding: 5px 8px; font-size: {Metrics.FONT_SM}pt;
            background: {paint_css('surface.inset')}; color: {paint_css('text.secondary')};
            border: none; border-bottom: 1px solid {paint_css('border.default')}; }}
    """


def context_menu_css() -> str:
    """Platform menus intentionally have no application stylesheet."""
    return ""

# ── Shared label style strings ───────────────────────────────────────────────


def LABEL_PRIMARY() -> str:
    return f"color: {paint_css('text.primary')}; background: transparent; border: none;"


def LABEL_SECONDARY() -> str:
    return f"color: {paint_css('text.secondary')}; background: transparent; border: none;"


def LABEL_TERTIARY() -> str:
    return f"color: {paint_css('text.tertiary')}; background: transparent; border: none;"




def SEPARATOR_CSS() -> str:
    return f"background-color: {paint_css('border.subtle')}; border: none;"


# ── Widget factory helpers ───────────────────────────────────────────────────

def make_label(
    text: str = "",
    size: int = Metrics.FONT_MD,
    weight: int = -1,
    style: str | None = None,
    *,
    wrap: bool = False,
    mono: bool = False,
    selectable: bool = False,
) -> QLabel:
    """Create a styled QLabel. Import-safe (uses late import)."""
    from PyQt6.QtCore import Qt as _Qt
    from PyQt6.QtGui import QFont as _QFont
    from PyQt6.QtWidgets import QLabel as _QLabel

    if style is None:
        style = LABEL_PRIMARY()
    lbl = _QLabel(text)
    family = MONO_FONT_FAMILY if mono else FONT_FAMILY
    if weight >= 0:
        lbl.setFont(_QFont(family, size, weight))
    else:
        lbl.setFont(_QFont(family, size))
    lbl.setStyleSheet(style)
    if wrap:
        lbl.setWordWrap(True)
    if selectable:
        lbl.setTextInteractionFlags(_Qt.TextInteractionFlag.TextSelectableByMouse)
    return lbl


def make_separator() -> QFrame:
    """Create a 1px horizontal separator line."""
    from PyQt6.QtWidgets import QFrame as _QFrame

    sep = _QFrame()
    sep.setFixedHeight(1)
    sep.setStyleSheet(SEPARATOR_CSS())
    return sep


def make_section_header(text: str) -> QLabel:
    """Create a small uppercase section header label."""
    from PyQt6.QtGui import QFont as _QFont
    from PyQt6.QtWidgets import QLabel as _QLabel

    lbl = _QLabel(text.upper())
    lbl.setFont(_QFont(FONT_FAMILY, Metrics.FONT_XS, _QFont.Weight.Bold))
    lbl.setStyleSheet(
        f"color: {paint_css('text.tertiary')}; background: transparent;"
        f" border: none; padding-top: {(6)}px;"
        f" letter-spacing: 1.2px;"
    )
    return lbl


def make_sidebar_section_header(text: str) -> QLabel:
    """Create the canonical title-case heading used within source lists."""

    from PyQt6.QtGui import QFont as _QFont
    from PyQt6.QtWidgets import QLabel as _QLabel

    label = _QLabel(text)
    label.setObjectName("sidebarSectionLabel")
    label.setFont(
        _QFont(FONT_FAMILY, Metrics.FONT_SIDEBAR_SECTION, _QFont.Weight.DemiBold)
    )
    label.setStyleSheet(
        f"color: {paint_css('text.secondary')}; background: transparent; "
        "border: none; padding: 0 4px 2px 4px;"
    )
    return label


def make_detail_row(label: str, value: str) -> QWidget:
    """Create a key–value row: left-aligned label, right-aligned mono value."""
    from PyQt6.QtCore import Qt as _Qt
    from PyQt6.QtGui import QFont as _QFont
    from PyQt6.QtWidgets import QHBoxLayout as _QHBox
    from PyQt6.QtWidgets import QLabel as _QLabel
    from PyQt6.QtWidgets import QWidget as _QWidget

    row = _QWidget()
    row.setStyleSheet("background: transparent; border: none;")
    hl = _QHBox(row)
    hl.setContentsMargins(0, (3), 0, (3))
    hl.setSpacing(8)

    lbl = _QLabel(label)
    lbl.setFont(_QFont(FONT_FAMILY, Metrics.FONT_SM))
    lbl.setStyleSheet(LABEL_TERTIARY())
    hl.addWidget(lbl)

    hl.addStretch()

    val = _QLabel(value)
    val.setFont(_QFont(MONO_FONT_FAMILY, Metrics.FONT_SM))
    val.setStyleSheet(LABEL_SECONDARY())
    val.setTextInteractionFlags(_Qt.TextInteractionFlag.TextSelectableByMouse)
    hl.addWidget(val)

    return row


def make_scroll_area(
    *,
    horizontal_off: bool = True,
    vertical: str = "as_needed",
    transparent: bool = True,
    extra_css: str = "",
) -> QScrollArea:
    """Create a standard QScrollArea with consistent styling.

    Parameters
    ----------
    horizontal_off : bool
        Disable horizontal scrollbar (default True).
    vertical : str
        ``"as_needed"`` (default), ``"always_on"``, or ``"always_off"``.
    transparent : bool
        Use transparent background with no border.
    extra_css : str
        Additional CSS for the scroll area itself or its content. Scrollbar
        CSS is intentionally rejected: use the shared ``scrollbar_css()``
        helper for consistent scrollbar styling.
    """
    from PyQt6.QtCore import Qt as _Qt
    from PyQt6.QtWidgets import QFrame as _QFrame
    from PyQt6.QtWidgets import QScrollArea as _QScrollArea

    scroll = _QScrollArea()
    scroll.setWidgetResizable(True)
    scroll.setFrameShape(_QFrame.Shape.NoFrame)

    if horizontal_off:
        scroll.setHorizontalScrollBarPolicy(_Qt.ScrollBarPolicy.ScrollBarAlwaysOff)

    vp = {
        "always_on": _Qt.ScrollBarPolicy.ScrollBarAlwaysOn,
        "always_off": _Qt.ScrollBarPolicy.ScrollBarAlwaysOff,
    }.get(vertical)
    if vp is not None:
        scroll.setVerticalScrollBarPolicy(vp)

    if transparent:
        # Preserve opaque palette brushes for descendant native controls.
        # Transparency belongs to the viewport, not its inherited Base role.
        scroll.setAutoFillBackground(False)
        vpw = scroll.viewport()
        if vpw is not None:
            vpw.setAutoFillBackground(False)

    if re.search(r"\bQScrollBar\b", extra_css):
        raise ValueError(
            "Scrollbar styling belongs to scrollbar_css(); "
            "do not add local QScrollBar QSS."
        )
    if extra_css:
        scroll.setStyleSheet(extra_css)

    return scroll




def panel_css(
    object_name: str,
    *,
    bg: str | None = None,
    border: str | None = None,
    radius: int | None = None,
    extra: str = "",
) -> str:
    """Object-scoped QFrame panel style."""
    if bg is None:
        bg = paint_css("surface.default")
    if border is None:
        border = f"1px solid {paint_css('border.subtle')}"
    if radius is None:
        radius = Design.PANEL_RADIUS
    return f"""
        QFrame#{object_name} {{
            background: {bg};
            border: {border};
            border-radius: {radius}px;
            {extra}
        }}
    """


def progress_bar_css(
    *,
    height: int = 8,
    radius: int | None = None,
    bg: str | None = None,
    chunk: str | None = None,
) -> str:
    """Standard horizontal QProgressBar style."""
    if radius is None:
        radius = max(1, height // 2)
    if bg is None:
        bg = paint_css("surface.inset")
    if chunk is None:
        chunk = paint_css("control.primary.fill")
    return f"""
        QProgressBar {{
            background: {bg};
            border: none;
            border-radius: {radius}px;
            height: {height}px;
        }}
        QProgressBar::chunk {{
            background: {chunk};
            border-radius: {radius}px;
        }}
    """


BROWSER_SEARCH_CONTROL_SIZE = 34
BROWSER_SEARCH_FIELD_WIDTH = 190


def browser_search_field_css() -> str:
    """Shared styling for compact search fields in browser filter headers."""
    return input_css(
        radius=6,
        padding="0px 12px",
        min_height=BROWSER_SEARCH_CONTROL_SIZE - 2,
        font_size=Metrics.FONT_BROWSER_SEARCH,
    )


# ── Application-level stylesheet ────────────────────────────────────────────

def app_stylesheet() -> str:
    """Only geometry and font defaults; Qt paints standard controls."""
    return f"""
        QWidget {{ font-family: {_CSS_FONT_STACK}; }}
        QLineEdit, QComboBox, QDateEdit, QSpinBox, QDoubleSpinBox {{
            min-height: {Design.FIELD_CONTENT_HEIGHT}px;
        }}
        QDialogButtonBox QPushButton {{ min-width: 80px; min-height: 28px; }}
    """

