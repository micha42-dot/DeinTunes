// SPDX-License-Identifier: MIT
#pragma once
// Shared desktop typography, geometry, palette and vector symbols.
#include <QChar>
#include <QFont>
#include <QGuiApplication>
#include <QIcon>
#include <QLatin1String>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPolygonF>
#include <QStyle>
#include <QPixmap>
#include <QString>
#include <QStyleHints>
#include <QWidget>
#include <QVariant>
#include <utility>
#include <algorithm>
#include <map>


namespace deintunes::desktop::qt::style {

QIcon cover_icon(const QPixmap& source);

// ── type and control scale (native/src/iopenpod/gui/styles.py:376-442) ──────
namespace metrics {
// Text roles use points consistently (styles.py:420-434).
// DeinTunes 2026 type scale: Display for empty states, Page for page titles,
// Section for caps headers, Body for rows, Caption for meta.
inline constexpr int FONT_XS = 9;
inline constexpr int FONT_SM = 9;
inline constexpr int FONT_MD = 10;
inline constexpr int FONT_LG = 11;
inline constexpr int FONT_XL = 11;
inline constexpr int FONT_XXL = 12;
inline constexpr int FONT_TITLE = 13;
inline constexpr int FONT_PAGE_TITLE = 17;
inline constexpr int FONT_DISPLAY = 20;
inline constexpr int FONT_SECTION = 11;
inline constexpr int FONT_SIDEBAR = 10;
inline constexpr int FONT_SIDEBAR_SECTION = 9;
inline constexpr int FONT_BROWSER_TITLE = 12;
inline constexpr int SIDEBAR_WIDTH = 256;
inline constexpr int SCROLLBAR_W = 8;       // styles.py:420
inline constexpr int SCROLLBAR_MIN_H = 36;  // styles.py:421
inline constexpr int BTN_PADDING_V = 8;     // styles.py:423
inline constexpr int BTN_PADDING_H = 16;    // styles.py:424
} // namespace metrics

// ── design primitives (styles.py:498-533) ───────────────────────────────────
// DeinTunes 2026 rhythm: generous air on a 4 px grid. Page 24 for breathing
// room, sections 20, cards 16, gaps 12/8. One control radius (8), one card
// radius (12), small chips (6) — each with exactly one job.
namespace design {
inline constexpr int GRID = 4;                // styles.py:505
inline constexpr int PAGE_MARGIN = 24;        // styles.py:506 (port: 16 -> 20 -> 24)
inline constexpr int SECTION_GAP = 20;        // breathing room between sections
inline constexpr int CARD_PADDING = 16;        // inner padding of cards
inline constexpr int CONTENT_GAP = 12;        // styles.py:507
inline constexpr int CONTROL_GAP = 8;         // styles.py:508
// One radius for controls, one for cards, one for chips.
inline constexpr int CONTROL_RADIUS = 8;      // styles.py:510 (port: 6 -> 8)
inline constexpr int PANEL_RADIUS = 12;       // styles.py:511 (port: 8 -> 12, cards)
inline constexpr int CHIP_RADIUS = 6;         // small pills, meters, badges
inline constexpr int CONTROL_HEIGHT_SM = 28;  // styles.py:514
inline constexpr int CONTROL_HEIGHT_MD = 28;  // styles.py:515
inline constexpr int CONTROL_HEIGHT_LG = 28;  // styles.py:516
inline constexpr int ICON_BUTTON_SIZE = 32;   // styles.py:517
inline constexpr int FIELD_PADDING_V = 6;     // styles.py:519 (port: 4 -> 6)
inline constexpr int FIELD_PADDING_H = 12;    // styles.py:520
inline constexpr int BUTTON_WEIGHT = 500;         // styles.py:524
inline constexpr int BUTTON_WEIGHT_STRONG = 600;  // styles.py:525
inline constexpr int SIDEBAR_ROW_HEIGHT = 34;     // styles.py:528 (port: 32 -> 36 -> 34)
inline constexpr int SIDEBAR_ICON_SIZE = 18;      // styles.py:529
inline constexpr int SIDEBAR_OUTER_MARGIN = 16;   // styles.py:530 (port: 12 -> 16)
inline constexpr int SIDEBAR_ROW_RADIUS = 8;      // styles.py:531 (port: 3 -> 8)
inline constexpr int SIDEBAR_ROW_PADDING = 12;    // styles.py:532
inline constexpr int SIDEBAR_SECTION_GAP = 12;    // styles.py:533 (port: 8 -> 12)
// The port's own quieter rhythm on a 4 px grid: a little more air than the
// reference tokens (page 16 -> 20, rows 32 -> 36), one radius family, text roles
// that separate titles from body at a glance. The list tokens retire the zebra
// stripes: the reference's table_css() has no alternate rows either.
// Buttons and list rows of the port (not reference tokens).
inline constexpr int BUTTON_MIN_HEIGHT = 28;
inline constexpr int BUTTON_PADDING_V = 4;
inline constexpr int BUTTON_PADDING_H = 10;
inline constexpr int BUTTON_FONT_SIZE = 10;   // metrics::FONT_MD
inline constexpr int LIST_ROW_HEIGHT = 28;
inline constexpr int LIST_ITEM_PADDING_V = 6;
inline constexpr int LIST_ITEM_PADDING_H = 12;
// Shell geometry: calm iTunes bar with air to breathe. Header 60 for
// playback (artwork + timeline), panes 248/288, artwork as centre.
inline constexpr int HEADER_HEIGHT = 48;
inline constexpr int HEADER_MARGIN_H = 20;       // podsyncHeader.py:22 (port: 16 -> 20)
inline constexpr int HEADER_MARGIN_V = 8;        // podsyncHeader.py:22 (port: 6 -> 8)
inline constexpr int HEADER_SPACING = 16;        // podsyncHeader.py:23 (port: 12 -> 16)
inline constexpr int LIBRARY_PANE_WIDTH = 224;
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
inline constexpr int PODCAST_FEED_ICON = 36;    // podcastBrowser.py:1837 (show list)
inline constexpr int PODCAST_FEED_ROW_HEIGHT = 48;  // the port's two-line show row (§89)
} // namespace design

// -- palette: calm, premium, restrained ─────────────────────────────────────
// DeinTunes 2026: layered neutrals with air between them, one dusty blue-grey
// accent, never glaring. Light mode is paper-like, dark mode is ink-like —
// both with the same attention to separation and quiet borders.
enum class Theme { dark, light };
inline Theme active_theme = Theme::dark;
inline const char* canvas_dark = "#181A22";          inline const char* canvas_light = "#FFFFFF";
inline const char* background_alt_dark = "#20232E";  inline const char* background_alt_light = "#F2F4F9";
inline const char* surface_dark = "#242835";         inline const char* surface_light = "#FFFFFF";
inline const char* surface_raised_dark = "#1E212B";  inline const char* surface_raised_light = "#F7F8FC";
inline const char* surface_hover_dark = "#2D3241";   inline const char* surface_hover_light = "#E7EAF4";
inline const char* border_default_dark = "#464C60";  inline const char* border_default_light = "#CBD1DF";
inline const char* border_subtle_dark = "#323644";   inline const char* border_subtle_light = "#DFE3EC";
inline const char* text_primary_dark = "#EBEDF5";    inline const char* text_primary_light = "#222536";
inline const char* text_secondary_dark = "#BDC3D3";  inline const char* text_secondary_light = "#4E566C";
inline const char* text_tertiary_dark = "#9BA3B9";   inline const char* text_tertiary_light = "#646D81";
inline const char* text_disabled_dark = "#6B7480";   inline const char* text_disabled_light = "#A6ADB6";
inline const char* accent_dark = "#A9B6FF";          inline const char* accent_light = "#4E5AB7";
inline const char* accent_soft_dark = "#C0CAFF";     inline const char* accent_soft_light = "#404D9F";
inline const char* selection_dark = "#323A57";       inline const char* selection_light = "#E4E9FB";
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

inline const char* selection() { return active_theme == Theme::light ? selection_light : selection_dark; }
inline const char* primary_text() { return active_theme == Theme::light ? "#FFFFFF" : "#101C2E"; }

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
        {"selection", QLatin1String(selection())},
        {"arrow_down", active_theme == Theme::light ? QStringLiteral(":/controls/chevron-light-down.png") : QStringLiteral(":/controls/chevron-dark-down.png")},
        {"arrow_up", active_theme == Theme::light ? QStringLiteral(":/controls/chevron-light-up.png") : QStringLiteral(":/controls/chevron-dark-up.png")},
        {"primary_text", QString::fromLatin1(primary_text())},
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
        {"font_page_title", QString::number(metrics::FONT_PAGE_TITLE)},
        {"font_sidebar", QString::number(metrics::FONT_SIDEBAR)},
        {"font_sidebar_section", QString::number(metrics::FONT_SIDEBAR_SECTION)},
        {"font_browser_title", QString::number(metrics::FONT_BROWSER_TITLE)},
        {"control_radius", QString::number(design::CONTROL_RADIUS)},
        {"panel_radius", QString::number(design::PANEL_RADIUS)},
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



// The application sheet. One calm system: layered neutrals, quiet borders,
// clear type hierarchy, generous list air, one control language.
// DeinTunes 2026 — minimal yet expressive, familiar yet fresh.
QString style_sheet();

enum class Symbol { music, podcast, audiobook, series, film, video, playlist,
                    play, pause, previous, next, back, eject, download, cloud_download, brand };

// Geometry rather than font glyphs: identical strokes at every Windows DPI.
inline QIcon symbol_icon(Symbol symbol) {
    static std::map<std::pair<Symbol, Theme>, QIcon> cache;
    const auto key = std::pair{symbol, active_theme};
    if (const auto found = cache.find(key); found != cache.end()) return found->second;
    QIcon icon;
    for (const auto mode : {QIcon::Normal, QIcon::Disabled, QIcon::Selected}) {
        const int edge = symbol == Symbol::brand ? 24 : 16;
        QPixmap pixmap(edge * 2, edge * 2); pixmap.setDevicePixelRatio(2); pixmap.fill(Qt::transparent);
        QPainter p(&pixmap); p.setRenderHint(QPainter::Antialiasing);
        const QColor ink(mode == QIcon::Disabled ? text_disabled() : mode == QIcon::Selected ? accent() : text_secondary());
        p.setPen(QPen(ink, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        switch (symbol) {
        case Symbol::cloud_download: {
            QPainterPath cloud;
            cloud.moveTo(4.5, 11.5);
            cloud.cubicTo(0.5, 11.5, 0.3, 5.6, 4.1, 5.2);
            cloud.cubicTo(5.2, 0.8, 11.7, 0.9, 12.4, 5.4);
            cloud.cubicTo(16.6, 6, 16, 11.5, 12, 11.5);
            p.drawPath(cloud);
            p.drawLine(QPointF(8, 7), QPointF(8, 14));
            p.drawPolyline(QPolygonF{QPointF(5.5, 11.5), QPointF(8, 14), QPointF(10.5, 11.5)});
            break;
        }
        case Symbol::download:
            p.drawLine(QPointF(8, 2), QPointF(8, 10));
            p.drawPolyline(QPolygonF{QPointF(4.5, 7), QPointF(8, 10.5), QPointF(11.5, 7)});
            p.drawPolyline(QPolygonF{QPointF(2, 10.5), QPointF(2, 14), QPointF(14, 14), QPointF(14, 10.5)});
            break;
        case Symbol::brand: {
            const QColor note(mode == QIcon::Disabled ? text_disabled() : accent());
            p.setPen(QPen(note, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF{QPointF(8.5, 17.5), QPointF(8.5, 7),
                                     QPointF(18.5, 4.5), QPointF(18.5, 15)});
            p.setPen(Qt::NoPen);
            p.setBrush(note);
            p.drawEllipse(QRectF(3.5, 15.9, 5.65, 3.8));
            p.drawEllipse(QRectF(13.5, 13.4, 5.65, 3.8));
            break;
        }
        case Symbol::music:
            p.drawLine(QPointF(6, 11), QPointF(6, 4)); p.drawLine(QPointF(6, 4), QPointF(13, 2.5));
            p.drawLine(QPointF(13, 2.5), QPointF(13, 9.5));
            p.drawEllipse(QRectF(2, 10, 4, 3)); p.drawEllipse(QRectF(9, 8.5, 4, 3)); break;
        case Symbol::podcast:
            p.drawEllipse(QRectF(6.5, 5, 3, 3)); p.drawRoundedRect(QRectF(6, 9.5, 4, 5), 2, 2);
            p.drawArc(QRectF(2, 1.5, 12, 12), 35 * 16, 110 * 16);
            p.drawArc(QRectF(2, 1.5, 12, 12), 145 * 16, 90 * 16);
            p.drawArc(QRectF(2, 1.5, 12, 12), -55 * 16, 90 * 16); break;
        case Symbol::audiobook: {
            QPainterPath path; path.moveTo(8, 4); path.cubicTo(5, 2, 3, 2.5, 1.5, 3);
            path.lineTo(1.5, 13); path.cubicTo(4, 12, 6, 12.5, 8, 14);
            path.cubicTo(10, 12.5, 12, 12, 14.5, 13); path.lineTo(14.5, 3);
            path.cubicTo(12, 2.5, 10, 2, 8, 4); p.drawPath(path); p.drawLine(QPointF(8, 4), QPointF(8, 14)); break;
        }
        case Symbol::series:
            p.drawRoundedRect(QRectF(1.5, 2.5, 13, 9), 1.5, 1.5);
            p.drawLine(QPointF(8, 12), QPointF(8, 14)); p.drawLine(QPointF(5, 14), QPointF(11, 14)); break;
        case Symbol::film:
            p.drawRoundedRect(QRectF(2, 2, 12, 12), 1, 1);
            for (const int x : {5, 11}) p.drawLine(QPointF(x, 2), QPointF(x, 14));
            for (const int y : {6, 10}) { p.drawLine(QPointF(2, y), QPointF(5, y)); p.drawLine(QPointF(11, y), QPointF(14, y)); } break;
        case Symbol::video:
            p.drawRoundedRect(QRectF(1.5, 2.5, 13, 11), 1.5, 1.5);
            p.drawPolygon(QPolygonF{QPointF(6.5, 5), QPointF(11, 8), QPointF(6.5, 11)}); break;
        case Symbol::playlist:
            for (const int y : {3, 7, 11}) p.drawLine(QPointF(2, y), QPointF(y == 11 ? 6 : 11, y));
            p.drawLine(QPointF(12, 8), QPointF(12, 13)); p.drawLine(QPointF(12, 8), QPointF(15, 7));
            p.drawEllipse(QRectF(8.5, 12, 3.5, 2.5)); break;
        case Symbol::play: case Symbol::previous: case Symbol::next: {
            p.setPen(Qt::NoPen); p.setBrush(ink);
            if (symbol == Symbol::previous) {
                p.drawRect(QRectF(3, 3, 2, 10)); p.drawPolygon(QPolygonF{QPointF(12, 3), QPointF(5, 8), QPointF(12, 13)});
            } else {
                p.drawPolygon(QPolygonF{QPointF(4, 3), QPointF(12, 8), QPointF(4, 13)});
                if (symbol == Symbol::next) p.drawRect(QRectF(12, 3, 2, 10));
            } break;
        }
        case Symbol::pause:
            p.setPen(Qt::NoPen); p.setBrush(ink); p.drawRect(QRectF(4, 3, 3, 10)); p.drawRect(QRectF(10, 3, 3, 10)); break;
        case Symbol::back:
            p.drawLine(QPointF(12, 8), QPointF(3, 8)); p.drawPolyline(QPolygonF{QPointF(7, 4), QPointF(3, 8), QPointF(7, 12)}); break;
        case Symbol::eject:
            p.drawPolygon(QPolygonF{QPointF(3, 9), QPointF(8, 3), QPointF(13, 9)}); p.drawLine(QPointF(3, 13), QPointF(13, 13)); break;
        }
        p.end(); icon.addPixmap(pixmap, mode);
    }
    cache.emplace(key, icon);
    return icon;
}
inline QIcon category_icon(int category) { return symbol_icon(static_cast<Symbol>(std::clamp(category, 0, 6))); }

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
    // Catalogue/language refreshes must not repolish the entire widget tree.
    if (window && window->property("deintunesTheme").isValid() &&
        window->property("deintunesTheme").toInt() == static_cast<int>(theme)) return;
    if (window) {
        auto palette = window->palette();
        palette.setColor(QPalette::Window, QColor(canvas()));
        palette.setColor(QPalette::WindowText, QColor(text_primary()));
        palette.setColor(QPalette::Base, QColor(surface()));
        palette.setColor(QPalette::Text, QColor(text_primary()));
        palette.setColor(QPalette::Button, QColor(surface()));
        palette.setColor(QPalette::ButtonText, QColor(text_primary()));
        palette.setColor(QPalette::Highlight, QColor(selection()));
        palette.setColor(QPalette::HighlightedText, QColor(text_primary()));
        palette.setColor(QPalette::Link, QColor(accent()));
        palette.setColor(QPalette::LinkVisited, QColor(accent()));
        palette.setColor(QPalette::ToolTipBase, QColor(surface()));
        palette.setColor(QPalette::ToolTipText, QColor(text_primary()));
        window->setPalette(palette);
        window->setStyleSheet(style_sheet());
        window->setProperty("deintunesTheme", static_cast<int>(theme));
    }
    // Palette/style changes already invalidate affected widgets. Updating every
    // descendant again also schedules repaints for hidden stack pages.
}

} // namespace deintunes::desktop::qt::style

