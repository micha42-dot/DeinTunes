// SPDX-License-Identifier: MIT
#pragma once
// Token layer of the desktop shell.
//
// Every measurement and colour the port draws with comes from one place here
// instead of a literal at the call site: gui/styles.py owns ``Metrics`` and
// ``Design``, the palette comes from themes/podsync-dark.json. Nothing in this
// header invents a value; each constant keeps the reference location it was
// taken from so a later reference change can be traced.
#include <QChar>
#include <QFont>
#include <QGuiApplication>
#include <QIcon>
#include <QLatin1String>
#include <QPainter>
#include <QPixmap>
#include <QString>
#include <QStyleHints>
#include <QWidget>
#include <utility>

namespace deintunes::desktop::qt::style {

// ── type and control scale (native/src/iopenpod/gui/styles.py:376-442) ──────
namespace metrics {
// Text roles use points consistently (styles.py:420-434).
inline constexpr int FONT_XS = 9;
inline constexpr int FONT_SM = 9;
inline constexpr int FONT_MD = 10;
inline constexpr int FONT_LG = 11;
inline constexpr int FONT_XL = 11;
inline constexpr int FONT_XXL = 12;
inline constexpr int FONT_TITLE = 13;
inline constexpr int FONT_PAGE_TITLE = 14;
inline constexpr int FONT_SIDEBAR = 10;
inline constexpr int FONT_SIDEBAR_SECTION = 9;
inline constexpr int FONT_BROWSER_TITLE = 12;
inline constexpr int SIDEBAR_WIDTH = 288;   // styles.py:419
inline constexpr int SCROLLBAR_W = 8;       // styles.py:420
inline constexpr int SCROLLBAR_MIN_H = 36;  // styles.py:421
inline constexpr int BTN_PADDING_V = 8;     // styles.py:423
inline constexpr int BTN_PADDING_H = 16;    // styles.py:424
} // namespace metrics

// ── design primitives (styles.py:498-533) ───────────────────────────────────
namespace design {
inline constexpr int GRID = 4;                // styles.py:505
inline constexpr int PAGE_MARGIN = 20;        // styles.py:506 (port: 16 -> 20)
inline constexpr int CONTENT_GAP = 12;        // styles.py:507
inline constexpr int CONTROL_GAP = 8;         // styles.py:508
// One radius for the whole shell: every button, row, field, menu and bar uses
// CONTROL_RADIUS (styles.py:510, port: 6 -> 8). No second family, no pills.
inline constexpr int CONTROL_RADIUS = 8;      // styles.py:510 (port: 6 -> 8)
inline constexpr int PANEL_RADIUS = 8;        // styles.py:511 (port: 8 -> 8, one radius)
inline constexpr int CONTROL_HEIGHT_SM = 32;  // styles.py:514
inline constexpr int CONTROL_HEIGHT_MD = 32;  // styles.py:515
inline constexpr int CONTROL_HEIGHT_LG = 36;  // styles.py:516
inline constexpr int ICON_BUTTON_SIZE = 32;   // styles.py:517
inline constexpr int FIELD_PADDING_V = 6;     // styles.py:519 (port: 4 -> 6)
inline constexpr int FIELD_PADDING_H = 12;    // styles.py:520
inline constexpr int BUTTON_WEIGHT = 500;         // styles.py:524
inline constexpr int BUTTON_WEIGHT_STRONG = 600;  // styles.py:525
inline constexpr int SIDEBAR_ROW_HEIGHT = 36;     // styles.py:528 (port: 32 -> 36)
inline constexpr int SIDEBAR_ICON_SIZE = 18;      // styles.py:529
inline constexpr int SIDEBAR_OUTER_MARGIN = 12;   // styles.py:530
inline constexpr int SIDEBAR_ROW_RADIUS = 8;      // styles.py:531 (port: 3 -> 8, one radius)
inline constexpr int SIDEBAR_ROW_PADDING = 12;    // styles.py:532
inline constexpr int SIDEBAR_SECTION_GAP = 8;     // styles.py:533
// The port's own quieter rhythm on a 4 px grid: a little more air than the
// reference tokens (page 16 -> 20, rows 32 -> 36), one radius family, text roles
// that separate titles from body at a glance. The list tokens retire the zebra
// stripes: the reference's table_css() has no alternate rows either.
// Buttons and list rows of the port (not reference tokens).
inline constexpr int BUTTON_MIN_HEIGHT = 32;
inline constexpr int BUTTON_PADDING_V = 6;
inline constexpr int BUTTON_PADDING_H = 16;
inline constexpr int BUTTON_FONT_SIZE = 10;   // metrics::FONT_MD
inline constexpr int LIST_ROW_HEIGHT = 28;
inline constexpr int LIST_ITEM_PADDING_V = 6;
inline constexpr int LIST_ITEM_PADDING_H = 12;
// Shell geometry the reference fixes at the widget instead of in styles.py.
inline constexpr int HEADER_HEIGHT = 48;         // podsyncHeader.py:19
inline constexpr int HEADER_MARGIN_H = 16;       // podsyncHeader.py:22
inline constexpr int HEADER_MARGIN_V = 6;        // podsyncHeader.py:22
inline constexpr int HEADER_SPACING = 12;        // podsyncHeader.py:23
inline constexpr int LIBRARY_PANE_WIDTH = 248;   // podsyncShell.py:15
inline constexpr int CONNECTION_PADDING_V = 5;   // podsyncHeader.py:317
inline constexpr int CONNECTION_PADDING_H = 10;  // podsyncHeader.py:317
// Artwork sizes of the lists. Each is a pixel value the reference fixes at its widget or
// delegate; the port carried them as raw numbers in three files and they drifted apart
// (§99: a 64 px icon in a 40 px show row, a 32 px cover in a 28 px track row).
inline constexpr int ART_THUMB_SIZE = 32;       // MBListView.py:635 (track list column)
inline constexpr int ART_ROW_HEIGHT = 36;       // MBListView.py:2025 (ART_THUMB_SIZE + 4)
inline constexpr int TEXT_ROW_HEIGHT = 28;      // the list without the artwork column
inline constexpr int PODCAST_TREE_ICON = 32;    // podcastTree.py:81
inline constexpr int PODCAST_ROW_ICON = 32;     // podcastShowDelegate.py:49 (episode row)
inline constexpr int PODCAST_CARD_ICON = 44;    // the port's card (podcastShowDelegate.py:62: 40)
inline constexpr int PODCAST_FEED_ICON = 36;    // podcastBrowser.py:1837 (show list)
inline constexpr int PODCAST_FEED_ROW_HEIGHT = 48;  // the port's two-line show row (§89)
} // namespace design

// -- palette: two restrained sets, dark and light ──────────────────────────
// One dusty blue-grey accent per mode, no pure white, no pure black. Primary
// actions stay quiet: muted fills in both modes, the accent only for focus,
// hover and selection - never a glaring full-bleed button.
enum class Theme { dark, light };
inline Theme active_theme = Theme::dark;
inline const char* canvas_dark = "#1C1D20";          inline const char* canvas_light = "#EDEEF0";
inline const char* background_alt_dark = "#222428";  inline const char* background_alt_light = "#E2E4E8";
inline const char* surface_dark = "#292C31";         inline const char* surface_light = "#D8DBDF";
inline const char* surface_raised_dark = "#33373D";  inline const char* surface_raised_light = "#CCCFD4";
inline const char* surface_hover_dark = "#454C57";   inline const char* surface_hover_light = "#BFC4CB";
inline const char* border_default_dark = "#454C57";  inline const char* border_default_light = "#A9B0B9";
inline const char* border_subtle_dark = "#33373D";   inline const char* border_subtle_light = "#C6CBD1";
inline const char* text_primary_dark = "#F1F2F4";    inline const char* text_primary_light = "#24272B";
inline const char* text_secondary_dark = "#C3C8D0";  inline const char* text_secondary_light = "#4A5058";
inline const char* text_tertiary_dark = "#A0A8B4";   inline const char* text_tertiary_light = "#6B7280";
inline const char* text_disabled_dark = "#7D8794";   inline const char* text_disabled_light = "#9AA1AB";
inline const char* accent_dark = "#6E9BD8";          inline const char* accent_light = "#4A7196";
inline const char* accent_soft_dark = "#8FB4E2";     inline const char* accent_soft_light = "#7FA0BC";
inline const char* success_dark = "#5FAE85";         inline const char* success_light = "#4A7F62";
inline const char* danger_dark = "#D97A84";          inline const char* danger_light = "#9E4F58";
inline const char* warning_dark = "#D3A85E";         inline const char* warning_light = "#8A6E33";
inline const char* canvas() { return active_theme == Theme::light ? canvas_light : canvas_dark; }           // background      → canvas.default
inline const char* background_alt() { return active_theme == Theme::light ? background_alt_light : background_alt_dark; } // background_alt  → surface.inset
inline const char* surface() { return active_theme == Theme::light ? surface_light : surface_dark; }         // surface         → surface.default
inline const char* surface_raised() { return active_theme == Theme::light ? surface_raised_light : surface_raised_dark; } // surface_raised  → surface.raised
inline const char* surface_hover() { return active_theme == Theme::light ? surface_hover_light : surface_hover_dark; }   //                 → surface.hover
inline const char* border_default() { return active_theme == Theme::light ? border_default_light : border_default_dark; } // border          → border.default
inline const char* border_subtle() { return active_theme == Theme::light ? border_subtle_light : border_subtle_dark; }   //                 → border.subtle
inline const char* text_primary() { return active_theme == Theme::light ? text_primary_light : text_primary_dark; }    // text_primary    → text.primary
inline const char* text_secondary() { return active_theme == Theme::light ? text_secondary_light : text_secondary_dark; } // text_secondary  → text.secondary
inline const char* text_tertiary() { return active_theme == Theme::light ? text_tertiary_light : text_tertiary_dark; }   // text_tertiary   → text.tertiary
inline const char* text_disabled() { return active_theme == Theme::light ? text_disabled_light : text_disabled_dark; }  // text_disabled   → text.disabled
inline const char* accent() { return active_theme == Theme::light ? accent_light : accent_dark; }          // accent          → control.primary.fill
inline const char* accent_soft() { return active_theme == Theme::light ? accent_soft_light : accent_soft_dark; } // → control.primary.hover_fill
inline const char* danger() { return active_theme == Theme::light ? danger_light : danger_dark; }          // danger
inline const char* success() { return active_theme == Theme::light ? success_light : success_dark; }         // success         → status.success.text
inline const char* warning() { return active_theme == Theme::light ? warning_light : warning_dark; }         // warning

// One table for the {token} placeholders of the sheet below: colours call the
// theme functions, measurements their constant, so the sheet cannot drift away
// from the two lists above and follows the active theme.
inline QString expand_tokens(QString css) {
    const std::pair<const char*, QString> tokens[] = {
        {"canvas", QLatin1String(canvas())},
        {"background_alt", QLatin1String(background_alt())},
        {"surface", QLatin1String(surface())},
        {"surface_raised", QLatin1String(surface_raised())},
        {"surface_hover", QLatin1String(surface_hover())},
        {"border_default", QLatin1String(border_default())},
        {"border_subtle", QLatin1String(border_subtle())},
        {"text_primary", QLatin1String(text_primary())},
        {"text_secondary", QLatin1String(text_secondary())},
        {"text_tertiary", QLatin1String(text_tertiary())},
        {"text_disabled", QLatin1String(text_disabled())},
        {"accent", QLatin1String(accent())},
        {"accent_light", QLatin1String(accent_soft())},
        {"danger", QLatin1String(danger())},
        {"success", QLatin1String(success())},
        {"warning", QLatin1String(warning())},
        {"font_xs", QString::number(metrics::FONT_XS)},
        {"font_sm", QString::number(metrics::FONT_SM)},
        {"font_md", QString::number(metrics::FONT_MD)},
        {"font_lg", QString::number(metrics::FONT_LG)},
        {"font_xl", QString::number(metrics::FONT_XL)},
        {"font_xxl", QString::number(metrics::FONT_XXL)},
        {"font_title", QString::number(metrics::FONT_TITLE)},
        {"font_sidebar", QString::number(metrics::FONT_SIDEBAR)},
        {"font_sidebar_section", QString::number(metrics::FONT_SIDEBAR_SECTION)},
        {"font_browser_title", QString::number(metrics::FONT_BROWSER_TITLE)},
        {"control_radius", QString::number(design::CONTROL_RADIUS)},
        {"panel_radius", QString::number(design::CONTROL_RADIUS)},
        {"sidebar_row_radius", QString::number(design::CONTROL_RADIUS)},
        {"sidebar_row_padding", QString::number(design::SIDEBAR_ROW_PADDING)},
        {"scrollbar_w", QString::number(metrics::SCROLLBAR_W)},
        {"scrollbar_min_h", QString::number(metrics::SCROLLBAR_MIN_H)},
        {"field_padding_v", QString::number(design::FIELD_PADDING_V)},
        {"field_padding_h", QString::number(design::FIELD_PADDING_H)},
    };
    for (const auto& token : tokens)
        css.replace(QLatin1Char('{') + QLatin1String(token.first) + QLatin1Char('}'), token.second);
    return css;
}



// The application sheet. Only standard widgets are styled; nothing paints
// itself in this port.
inline QString style_sheet() {
    return expand_tokens(QStringLiteral(R"qss(
QMainWindow, QDialog { background: {canvas}; }
QWidget { color: {text_primary}; }
/* Disabled controls must read as disabled: the sheet's QWidget colour would
   otherwise keep their text at the normal colour. Menu items are drawn by the
   style, so they need their own disabled rule. */
QWidget:disabled { color: {text_disabled}; }
#podsyncHeader { background: {canvas}; border-bottom: 1px solid {border_subtle}; }
#headerBrand { color: {text_primary}; font-size: {font_xl}pt; font-weight: 700; }
#headerConnection { color: {text_tertiary}; font-size: {font_xs}pt; font-weight: 600; padding: 5px 10px; }
#podsyncLibrary { background: {background_alt}; border: none; border-right: 1px solid {border_subtle}; }
#librarySectionLocal { color: {text_secondary}; font-size: 9pt; font-weight: 600; background: transparent; border: none; padding: 0 4px 2px 4px; }
#podsyncLibrary QPushButton { text-align: left; padding: 0px 12px; min-height: 36px; border: 1px solid transparent; border-radius: {control_radius}px; background: transparent; color: {text_primary}; font-size: 10pt; }
#podsyncLibrary QPushButton:hover { background: {surface_hover}; border-color: transparent; }
#podsyncLibrary QPushButton:pressed { background: {surface}; border-color: transparent; }
#podsyncLibrary QPushButton:checked { background: {surface_hover}; color: {text_primary}; border-color: {accent}; }
#podsyncLibrary QPushButton:disabled { color: {text_disabled}; background: transparent; border-color: transparent; }
#sidebar { background: {canvas}; border: none; border-left: 1px solid {border_subtle}; }
/* device pane: transparent frame that turns accent while a drop is over it
   (window_layout.py:72-81 podsyncDropActive) */
QScrollArea#podsyncDevicePane { background: {canvas}; border: 2px solid transparent; }
QScrollArea#podsyncDevicePane[podsyncDropActive="true"] { border: 2px solid {accent}; }
#sidebar QPushButton { text-align: left; padding: 0px 12px; min-height: 36px; border: 1px solid transparent; border-radius: {control_radius}px; background: transparent; color: {text_primary}; font-size: 10pt; font-weight: 400; }
#sidebar QPushButton:hover { background: {surface_hover}; border-color: transparent; }
#sidebar QPushButton:checked { background: {surface_hover}; color: {text_primary}; border-color: {accent}; }
#sidebar QPushButton:disabled { color: {text_disabled}; background: transparent; border-color: transparent; }
/* a drop over a category row marks that row (podcastDrag.py:31-36) */
#sidebar QPushButton[podsyncDropActive="true"] { border: 2px solid {accent}; }
#sidebar QLabel { background: transparent; border: none; }
/* Empty states of the local pages: a page without content names what it lacks and
   offers the action that fills it instead of staying a blank list. */
#libraryEmpty, #podcastEmpty { background: transparent; }
#libraryEmptyTitle, #podcastEmptyTitle { color: {text_primary}; font-size: {font_browser_title}pt; font-weight: 600; }
#libraryEmptyHint, #podcastEmptyHint { color: {text_secondary}; }
QLineEdit, QComboBox, QSpinBox, QPlainTextEdit, QTextEdit { background: {surface}; border: 1px solid {border_subtle}; border-radius: {control_radius}px; padding: 4px 8px; color: {text_primary}; selection-background-color: {surface_hover}; selection-color: {text_primary}; }
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QPlainTextEdit:focus, QTextEdit:focus { border: 2px solid {accent}; padding: 3px 7px; }
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QPlainTextEdit:disabled, QTextEdit:disabled { background: {background_alt}; color: {text_disabled}; border-color: {border_subtle}; }
QComboBox QAbstractItemView { background: {surface}; border: 1px solid {border_subtle}; selection-background-color: {surface_hover}; selection-color: {text_primary}; }
/* The port's buttons stay native: the sheet only fixes their geometry (min-height,
   padding, size), the style paints the surface, hover, pressed and focus states.
   Reference: styles.py:643 keeps layout hints and leaves painting to Qt. */
/* Buttons keep the sheet's geometry (padding, size); the style paints the surface,
   hover and pressed states. The sync rows of pageSync shrink their action to 9 pt
   so their long labels fit; the two compact rows of the command group below the
   device card shrink to 9 pt with a slimmer frame so their labels fit side by side.
   Focus never paints a hard dotted rectangle: buttons keep NoFocus and show the
   hover wash instead; inputs get a calm 2 px accent ring. Views never paint a
   focus frame either — selection is the state, not a dotted outline. */
QWidget { outline: 0; }
QTreeView:focus, QTableView:focus, QListView:focus { outline: 0; }
/* One focus language, no hard rectangles: no outline anywhere, keyboard focus
   shows only the soft accent ring on inputs, mouse users see hover only. */
* { outline: 0; }
QWidget:focus { outline: 0; border: none; }
QPushButton:focus, QToolButton:focus { outline: 0; border: none; }
QPushButton { padding: 6px 16px; font-size: 10pt; text-align: center; min-height: 32px; min-width: 96px; border-radius: {control_radius}px; }
QPushButton[compact="true"] { min-width: 0; min-height: 28px; padding: 4px 12px; border-radius: {control_radius}px; }
QPushButton[compact="true"]:checked { background: {surface_hover}; border-color: {accent}; color: {text_primary}; }
QToolButton { border-radius: {control_radius}px; }
QPushButton:disabled { color: {text_disabled}; background: {background_alt}; border-color: {border_subtle}; }
QPushButton:disabled { color: {text_disabled}; background: {background_alt}; border-color: {border_subtle}; }
QPushButton:checked { background: {surface_hover}; }
#pageSync QPushButton { font-size: 9pt; min-width: 88px; }
#sidebarDeviceActions QPushButton { font-size: 9pt; padding: 3px 4px; min-height: 28px; min-width: 0; }
/* Primary buttons stay calm: muted surface fill plus accent text/border, never a
   glaring full-bleed face. Hover deepens the wash, pressed stays put. */
QPushButton[primary="true"] { background: {surface_raised}; color: {text_primary}; border: 1px solid {accent}; font-weight: 600; }
QPushButton[primary="true"]:hover { background: {surface_hover}; border-color: {accent_light}; color: {text_primary}; }
QPushButton[primary="true"]:pressed { background: {surface}; border-color: {accent}; color: {text_primary}; }
QPushButton[primary="true"]:checked { background: {surface_hover}; border-color: {accent_light}; }
QPushButton[primary="true"]:disabled { background: {surface}; border-color: {border_subtle}; color: {text_disabled}; }
QPushButton[danger="true"] { background: {surface}; color: {danger}; border: 1px solid {border_default}; font-weight: 600; }
QPushButton[danger="true"]:hover { border-color: {danger}; color: {danger}; background: {surface_hover}; }
QPushButton[danger="true"]:disabled { background: {surface}; border-color: {border_subtle}; color: {text_disabled}; }
#sidebarSelectDevice { min-width: 0; }
#sidebarEject { min-width: 0; }
QDialogButtonBox QPushButton { min-width: 96px; }
QPushButton:disabled { color: {text_disabled}; background: {background_alt}; border-color: {border_subtle}; }
/* The feed poll under the subscription list is the pane's one action, so it carries
   the calm primary treatment (muted fill, accent border) instead of a glaring
   face (control.primary.fill, styles.py:517).
   The pane's `#podsyncLibrary QPushButton` rule sets text-align: left; the selector here
   repeats that ID so the label really sits in the middle of the button. */
#podsyncLibrary #podcastPageRefresh { background: {surface_raised}; border: 1px solid {accent}; border-radius: {control_radius}px; color: {text_primary}; padding: 6px 16px; min-width: 128px; font-weight: 600; text-align: center; }
#podsyncLibrary #podcastPageRefresh:hover { background: {surface_hover}; border-color: {accent_light}; color: {text_primary}; }
#podsyncLibrary #podcastPageRefresh:pressed { background: {surface}; border-color: {accent}; }
#podsyncLibrary #podcastPageRefresh:disabled { background: {background_alt}; border-color: {border_subtle}; color: {text_disabled}; }
/* A calm list instead of zebra stripes: no alternate rows, generous item padding,
   hover as a light wash, selection as a wash plus accent border - never a hard
   full-bleed face (the reference table_css() paints its selection with
   control.primary.fill too). */
QTableView, QTreeView, QListView, QListWidget { background: {canvas}; border: none; color: {text_primary}; selection-background-color: {surface_hover}; selection-color: {text_primary}; }
QTableView::item, QListView::item, QListWidget::item, QTreeView::item { padding: 6px 12px; border: none; }
QTableView::item:hover, QListView::item:hover, QListWidget::item:hover, QTreeView::item:hover { background: {surface_hover}; }
QTableView::item:selected, QListView::item:selected, QListWidget::item:selected, QTreeView::item:selected { background: {surface_hover}; color: {text_primary}; border: none; }
QTableView::item:selected:!active, QListView::item:selected:!active, QListWidget::item:selected:!active, QTreeView::item:selected:!active { background: {surface}; color: {text_primary}; }
QHeaderView::section { background: {canvas}; color: {text_secondary}; border: none; border-bottom: 1px solid {border_subtle}; padding: 8px 12px; font-size: {font_sm}pt; font-weight: 600; }
QTableCornerButton::section { background: {background_alt}; border: none; }
QMenuBar { background: transparent; color: {text_secondary}; }
QMenuBar::item { background: transparent; padding: 8px 12px; border-radius: {control_radius}px; }
QMenuBar::item:selected { background: {surface_hover}; color: {text_primary}; }
QMenuBar::item:disabled { color: {text_disabled}; }
QMenu { background: {surface}; border: 1px solid {border_subtle}; border-radius: {control_radius}px; padding: 4px; }
QMenu::item { padding: 6px 24px 6px 28px; border-radius: {control_radius}px; }
QMenu::icon { width: 16px; height: 16px; }
QMenu::item:selected { background: {surface_hover}; color: {text_primary}; }
QMenu::item:disabled { color: {text_disabled}; }
QMenu::item:disabled:selected { background: transparent; color: {text_disabled}; }
QMenu::separator { height: 1px; background: {border_subtle}; margin: 4px 8px; }
QSplitter::handle { background: {border_subtle}; }
QSplitter::handle:hover { background: {surface_hover}; }
#browserTrack { background: {background_alt}; border-left: 1px solid {border_subtle}; }
#browserTrack QLabel { color: {text_secondary}; }
QStatusBar { background: {background_alt}; color: {text_tertiary}; }
QStatusBar::item { border: none; }
QScrollBar:vertical { background: transparent; width: {scrollbar_w}px; margin: 0; }
QScrollBar::handle:vertical { background: {surface_raised}; border-radius: {control_radius}px; min-height: {scrollbar_min_h}px; }
QScrollBar::handle:vertical:hover { background: {surface_hover}; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
QScrollBar:horizontal { background: transparent; height: {scrollbar_w}px; margin: 0; }
QScrollBar::handle:horizontal { background: {surface_raised}; border-radius: {control_radius}px; min-width: {scrollbar_min_h}px; }
QScrollBar::handle:horizontal:hover { background: {surface_hover}; }
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }
QTabBar::tab { background: {background_alt}; color: {text_tertiary}; padding: 6px 12px; border: none; }
QTabBar::tab:selected { background: {surface}; color: {text_primary}; }
)qss"));
}

// Menu and button icons: first the desktop theme, then a painted glyph so no menu
// ever ships a blank slot. The theme path checks the actual pixels: on Windows
// QIcon::hasThemeIcon() reports a name as available and still hands back an empty
// icon, which left every menu entry blank.
inline QIcon theme_icon(const char* theme_name, QChar fallback_glyph) {
    if (theme_name) {
        const auto name = QString::fromLatin1(theme_name);
        if (QIcon::hasThemeIcon(name)) {
            const auto themed = QIcon::fromTheme(name);
            if (!themed.isNull() && !themed.pixmap(16, 16).isNull()) return themed;
        }
    }
    constexpr int kSize = 16;
    QPixmap pixmap(kSize, kSize);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QFont font = painter.font();
    font.setPixelSize(14);
    painter.setFont(font);
    painter.setPen(QColor(QLatin1String(text_primary())));
    painter.drawText(pixmap.rect(), Qt::AlignCenter, QString(fallback_glyph));
    painter.end();
    return QIcon(pixmap);
}

// Style of the "● VERBUNDEN" / "● GETRENNT" indicator of the header
// (podsyncHeader.py:313-317).
inline QString connection_style(bool connected) {
    return QStringLiteral("font-size: %1pt; font-weight: 600; color: %2; padding: %3px %4px;")
        .arg(metrics::FONT_XS)
        .arg(QLatin1String(connected ? success() : text_tertiary()))
        .arg(design::CONNECTION_PADDING_V)
        .arg(design::CONNECTION_PADDING_H);
}

// The theme switch: pick the palette, then repaint the whole window from it.
inline void apply_theme(QWidget* window, Theme theme) {
    active_theme = theme;
    if (window) window->setStyleSheet(style_sheet());
    if (window) {
        for (auto* list : window->findChildren<QWidget*>()) {
            if (list) list->update();
        }
    }
    QGuiApplication::styleHints()->setColorScheme(
        theme == Theme::light ? Qt::ColorScheme::Light : Qt::ColorScheme::Dark);
}

} // namespace deintunes::desktop::qt::style

