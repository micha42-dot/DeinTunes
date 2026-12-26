// SPDX-License-Identifier: MIT
#include "design.hpp"
#include <QAbstractSpinBox>
#include <QApplication>
#include <QEvent>
#include <QIconEngine>
#include <QLineEdit>
#include <QPixmapCache>

int qInitResources_deintunes_controls();

namespace deintunes::desktop::qt::style {
namespace {
// Render at the requested display size so a 32 px thumbnail and a 72 px
// cover share the same corner radius. Qt bounds the cache across all covers.
class CoverIconEngine final : public QIconEngine {
public:
    explicit CoverIconEngine(const QPixmap& source) : source_(source) {}

    QIconEngine* clone() const override { return new CoverIconEngine(source_); }

    QSize actualSize(const QSize& size, QIcon::Mode, QIcon::State) override {
        return source_.size().scaled(size, Qt::KeepAspectRatio);
    }

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override {
        const auto cover = scaledPixmap(rect.size(), mode, state, painter->device()->devicePixelRatioF());
        if (cover.isNull()) return;
        QRectF target(QPointF{}, cover.deviceIndependentSize());
        target.moveCenter(QRectF(rect).center());
        painter->drawPixmap(target, cover, cover.rect());
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        return scaledPixmap(size, mode, state, 1.0);
    }

    QPixmap scaledPixmap(const QSize& size, QIcon::Mode, QIcon::State, qreal scale) override {
        const auto pixels = source_.size().scaled(size * scale, Qt::KeepAspectRatio);
        if (pixels.isEmpty()) return {};
        const auto key = QStringLiteral("deintunes-cover:%1:%2x%3@%4")
            .arg(source_.cacheKey()).arg(pixels.width()).arg(pixels.height()).arg(scale, 0, 'g', 12);
        QPixmap cover;
        if (QPixmapCache::find(key, &cover)) return cover;

        cover = QPixmap(pixels);
        cover.fill(Qt::transparent);
        QPainter painter(&cover);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const qreal radius = design::CHIP_RADIUS * scale;
        QPainterPath clip;
        clip.addRoundedRect(QRectF(cover.rect()), radius, radius);
        painter.setClipPath(clip);
        painter.drawPixmap(cover.rect(), source_);
        painter.end();
        cover.setDevicePixelRatio(scale);
        QPixmapCache::insert(key, cover);
        return cover;
    }

private:
    QPixmap source_;
};

// QSpinBox places its internal editor at x=0 on Windows. Its QSS padding
// does not consistently become a text inset, unlike an ordinary QLineEdit.
class NumericInputInsets final : public QObject {
public:
    using QObject::QObject;
protected:
    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() == QEvent::Show || event->type() == QEvent::Resize) {
            auto* editor = qobject_cast<QLineEdit*>(object);
            if (editor && qobject_cast<QAbstractSpinBox*>(editor->parentWidget()) &&
                editor->textMargins() != QMargins(8, 0, 0, 0))
                editor->setTextMargins(8, 0, 0, 0);
        }
        return false;
    }
};
}

QIcon cover_icon(const QPixmap& source) {
    return source.isNull() ? QIcon{} : QIcon(new CoverIconEngine(source));
}

bool apply_theme(QWidget* window, Theme theme) {
    active_theme = theme;
    if (!window) return false;
    const auto previous = window->property("deintunesTheme");
    if (previous.isValid() && previous.toInt() == static_cast<int>(theme)) return false;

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
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        palette.setColor(QPalette::Disabled, role, QColor(text_disabled()));
    window->setPalette(palette);
    window->setStyleSheet(style_sheet());
    window->setProperty("deintunesTheme", static_cast<int>(theme));
    return true;
}

QString style_sheet() {
    static const auto resources = ::qInitResources_deintunes_controls();
    (void)resources;
    static const auto insets = [] {
        auto* filter = new NumericInputInsets(qApp);
        qApp->installEventFilter(filter);
        return filter;
    }();
    (void)insets;
    // Restrict typography to text controls. A QWidget rule also restyles
    // every internal viewport and container on each switch.
    static QString sheets[2];
    auto& sheet = sheets[active_theme == Theme::light ? 1 : 0];
    if (!sheet.isEmpty()) return sheet;
    sheet = expand_tokens(QStringLiteral(R"qss(
QMainWindow, QDialog { background: {canvas}; }
QAbstractItemView, QAbstractButton, QLabel, QLineEdit, QComboBox, QAbstractSpinBox,
QMenuBar, QMenu, QGroupBox, QTabBar, QPlainTextEdit, QTextEdit { font-size: {font_md}pt; }
QLabel, QCheckBox, QRadioButton, QGroupBox, QTabBar, QPlainTextEdit, QTextEdit { color: {text_primary}; }
QLabel:disabled, QCheckBox:disabled, QRadioButton:disabled, QGroupBox:disabled, QTabBar:disabled { color: {text_disabled}; }
#podsyncHeader { background: {surface_raised}; border-bottom: 1px solid {border_subtle}; }
#headerBrand { font-size: 13pt; font-weight: 400; background: transparent; border: none; padding: 2px 6px; min-height: 24px; max-height: 24px; }
#headerBrand:enabled:hover, #headerBrand:focus { color: {accent}; }
#headerBrand:focus { text-decoration: underline; }
#headerConnection { color: {text_tertiary}; font-size: 9pt; }
#podsyncLibrary, #sidebar { background: {background_alt}; }
#podsyncLibrary { border-right: 1px solid {border_subtle}; }
#sidebar { border-left: 1px solid {border_subtle}; }
#sidebarDownloads { background: transparent; }
#sidebarDownloadCounts { color: {text_secondary}; font-size: 9pt; padding: 0 8px; }
#librarySectionLocal, #sidebarSectionDevice, #sidebarSectionMaintenance, #sidebarSectionDownloads, #libraryPodcastSection {
 color: {text_secondary}; font-size: {font_sidebar_section}pt; font-weight: 600; padding: 4px 8px 2px; }
QScrollArea#podsyncDevicePane { background: {background_alt}; border: none; }
QScrollArea { border: none; }
QLineEdit, QComboBox, QSpinBox, QDateTimeEdit {
 background: {surface}; border: 1px solid {border_default}; border-radius: 5px;
 min-height: 18px; max-height: 18px; padding: 2px 7px; color: {text_primary};
 selection-background-color: {selection}; selection-color: {text_primary}; }
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDateTimeEdit:focus { border-color: {accent}; }
QLineEdit[searchField="true"] { background: {surface_raised}; border-color: {border_subtle}; }
QLineEdit[searchField="true"]:focus { background: {surface}; border-color: {accent}; }
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDateTimeEdit:disabled {
 background: {background_alt}; color: {text_disabled}; border-color: {border_subtle}; }
QLineEdit#qt_spinbox_lineedit { min-height: 0; max-height: 16777215px; padding: 0; border: none; border-radius: 0; background: transparent; }
QComboBox { padding-right: 28px; }
QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: top right; width: 24px; border: none; border-left: 1px solid {border_subtle}; border-top-right-radius: 4px; border-bottom-right-radius: 4px; background: transparent; }
QComboBox::drop-down:hover { background: {selection}; }
QComboBox::down-arrow, QDateTimeEdit::down-arrow { image: url({arrow_down}); width: 10px; height: 10px; }
QSpinBox, QDateTimeEdit { padding-right: 22px; }
QSpinBox::up-button, QDateTimeEdit::up-button { subcontrol-origin: border; subcontrol-position: top right; width: 20px; height: 12px; border: none; border-top-right-radius: 5px; background: transparent; }
QSpinBox::down-button, QDateTimeEdit::down-button { subcontrol-origin: border; subcontrol-position: bottom right; width: 20px; height: 12px; border: none; border-bottom-right-radius: 5px; background: transparent; }
QSpinBox::up-button:hover, QSpinBox::down-button:hover, QDateTimeEdit::up-button:hover, QDateTimeEdit::down-button:hover { background: {selection}; }
QSpinBox::up-arrow, QDateTimeEdit::up-arrow { image: url({arrow_up}); width: 9px; height: 9px; }
QSpinBox::down-arrow { image: url({arrow_down}); width: 9px; height: 9px; }
QPlainTextEdit, QTextEdit { background: {surface}; border: 1px solid {border_default}; border-radius: 5px; padding: 8px; }
QPlainTextEdit[readOnly="true"] { background: {canvas}; border: none; padding: 0; }
QComboBox QAbstractItemView { background: {surface}; border: 1px solid {border_default}; selection-background-color: {selection}; selection-color: {text_primary}; }
QPushButton, QToolButton {
 min-height: 18px; max-height: 18px; padding: 2px 9px; min-width: 0;
 border: 1px solid {border_default}; border-radius: 5px; background: {surface}; color: {text_primary}; }
QPushButton:hover, QToolButton:hover { background: {surface_hover}; }
QPushButton:pressed, QToolButton:pressed { background: {selection}; }
QPushButton:focus, QToolButton:focus { border-color: {accent}; }
QPushButton:checked, QToolButton:checked { background: {selection}; border-color: {accent}; }
QPushButton:disabled, QToolButton:disabled { background: {background_alt}; color: {text_disabled}; border-color: {border_subtle}; }
QPushButton[primary="true"] { background: {accent}; color: {primary_text}; border-color: {accent}; font-weight: 600; }
QPushButton[primary="true"]:hover { background: {accent_light}; border-color: {accent_light}; }
QPushButton[primary="true"]:disabled { background: {background_alt}; color: {text_disabled}; border-color: {border_subtle}; }
#smartPlaylistAccept:enabled, #syncSettingsAccept:enabled { background: {accent}; color: {primary_text}; border-color: {accent}; font-weight: 600; }
#smartPlaylistAccept:enabled:hover, #syncSettingsAccept:enabled:hover { background: {accent_light}; border-color: {accent_light}; }
QPushButton[danger="true"] { color: {danger}; }
QDialogButtonBox QPushButton { min-width: 72px; }
#podsyncLibrary QPushButton, #sidebar QPushButton {
 text-align: left; min-height: 20px; max-height: 20px; padding: 2px 8px;
 border: 1px solid transparent; background: transparent; border-radius: 5px; }
#podsyncLibrary QPushButton[checkable="true"], #sidebar QPushButton[checkable="true"] { padding: 2px 15px; }
#podsyncLibrary QPushButton:hover, #sidebar QPushButton:hover { background: {surface_hover}; }
#podsyncLibrary QPushButton:checked, #sidebar QPushButton:checked { background: {selection}; border-color: transparent; font-weight: 600; }
#podsyncLibrary QPushButton:focus, #sidebar QPushButton:focus { border-color: {accent}; }
#podsyncLibrary QPushButton:disabled, #sidebar QPushButton:disabled { background: transparent; color: {text_disabled}; }
#sidebar QPushButton[podsyncDropActive="true"] { background: {selection}; border: 1px solid {accent}; border-left: 2px solid {accent}; }
#sidebarDeviceActions QPushButton, #podsyncLibrary #podcastPageRefresh {
 text-align: center; min-height: 18px; max-height: 18px; padding: 2px 7px;
 border: 1px solid {border_default}; background: {surface}; }
#sidebarDeviceActions QPushButton:disabled { background: transparent; color: {text_disabled}; border-color: {border_subtle}; }
#sidebarDeviceActions QPushButton:enabled:hover, #podsyncLibrary #podcastPageRefresh:enabled:hover { background: {surface_hover}; }
#sidebarDevice { background: transparent; border: none; }
#sidebarDeviceName { font-size: 11pt; font-weight: 600; }
#sidebarStorageLabel, #sidebarDatabaseLabel { font-size: 9pt; font-weight: 500; color: {text_secondary}; }
#sidebar QToolButton#sidebarTechToggle { border: none; padding-left: 0; background: transparent; }
#sidebar QToolButton#sidebarTechToggle:hover { color: {accent}; }
#sidebarDeviceDetail, #sidebarDeviceSummary, #sidebarTechToggle { color: {text_secondary}; font-size: 9pt; }
#sidebar QProgressBar { background: {border_subtle}; border: none; border-radius: 3px; min-height: 6px; max-height: 6px; }
#sidebar QProgressBar::chunk { background: {accent}; border-radius: 3px; }
#sidebar QPushButton#storageManageButton { min-height: 0; max-height: 16777215px; padding: 8px 0; border: none; background: transparent; }
#libraryPageTitle, #podcastPageTitle, #photoPageTitle, #settingsPageTitle, #syncPageTitle, #deviceTitle, #viewTitle, #photoViewerTitle { font-size: {font_page_title}pt; font-weight: 600; }
#libraryEmpty, #podcastEmpty { background: transparent; }
#libraryEmptyTitle, #podcastEmptyTitle { font-size: 20pt; font-weight: 600; }
#libraryNoMatches { font-size: 14pt; font-weight: 600; }
#albumHeading { font-size: 19pt; font-weight: 600; }
#albumArtist { font-size: 11pt; font-weight: 500; }
#albumDetails { font-size: 9pt; color: {text_secondary}; }
#albumPlay { padding: 3px 12px; }
#albumPlay:focus { border-color: {primary_text}; }
#albumBack, #photoBack, #podcastLibraryBack { color: {text_secondary}; background: transparent; border: 1px solid transparent; padding: 2px 6px; }
#albumBack:hover, #photoBack:hover, #podcastLibraryBack:hover { background: {surface_hover}; color: {text_primary}; }
#albumBack:focus, #photoBack:focus, #podcastLibraryBack:focus { border-color: {accent}; }
#photoEmpty, #photoViewerSummary, #librarySyncHint, #playlistSyncHint { color: {text_secondary}; }
#podcastSeriesByline, #libraryEmptyHint, #libraryStatus { color: {text_secondary}; font-size: 9pt; }
#settingsScroll, #settingsContent { background: {canvas}; }
QLabel[sectionHeading="true"] { font-size: 12pt; font-weight: 600; }
#settingsPath { color: {text_secondary}; font-size: 9pt; }
#libraryPlaylists, #libraryGroups, #devicePlaylists, #libraryPodcastShows { background: transparent; border: none; }
#libraryPlaylists, #libraryGroups, #devicePlaylists { padding-left: 12px; }
#libraryPlaylists::item, #devicePlaylists::item { min-height: 20px; }
#podcastModeRow QPushButton { padding: 2px 8px; background: transparent; border-color: transparent; color: {text_secondary}; }
#podcastModeRow QPushButton:hover { background: {surface_hover}; color: {text_primary}; }
#podcastModeRow QPushButton:checked { background: {selection}; color: {accent}; font-weight: 600; }
#podcastModeRow QPushButton:focus { border-color: {accent}; }
#playbackBar { background: {surface_raised}; border-top: 1px solid {border_default}; }
#playbackPrevious, #playbackToggle, #playbackNext, #playbackQueueButton {
 min-width: 26px; max-width: 26px; min-height: 26px; max-height: 26px;
 padding: 0; border: 1px solid transparent; background: transparent; border-radius: 5px; }
#playbackPrevious:hover, #playbackToggle:hover, #playbackNext:hover, #playbackQueueButton:hover { background: {surface_hover}; }
#playbackArtwork { background: {background_alt}; border: 1px solid {border_subtle}; border-radius: 6px; color: {text_tertiary}; }
#playbackTitle { font-size: 10pt; font-weight: 600; }
#playbackArtist, #playbackPosition, #playbackDuration { color: {text_secondary}; font-size: 9pt; }
QSlider#playbackTimeline::groove:horizontal, QSlider#playbackVolume::groove:horizontal { height: 3px; background: {border_default}; border-radius: 1px; }
QSlider#playbackTimeline::handle:horizontal, QSlider#playbackVolume::handle:horizontal { width: 10px; margin: -4px 0; border-radius: 5px; background: {text_secondary}; }
QSlider#playbackTimeline::sub-page:horizontal { background: {accent}; border-radius: 1px; }
QSlider#playbackTimeline::handle:disabled, QSlider#playbackVolume::handle:disabled { background: {text_disabled}; }
QTableView, QTreeView, QListView { background: {canvas}; border: none; alternate-background-color: {canvas}; color: {text_primary}; outline: 0; }
QTableView::item { padding: 0 6px; border: none; }
QTreeView::item, QListView::item { padding: 2px 6px; border: none; }
QTableView::item:hover, QTreeView::item:hover, QListView::item:hover { background: {surface_hover}; }
QTableView::item:selected, QTreeView::item:selected, QListView::item:selected { background: {selection}; color: {text_primary}; }
QListView::item:selected { border-left: 2px solid {accent}; }
QTreeView::branch:selected { background: {selection}; }
QHeaderView::section { background: {canvas}; color: {text_secondary}; border: none; border-bottom: 1px solid {border_subtle}; padding: 3px 6px; font-size: 9pt; font-weight: 600; }
#trackTable QHeaderView::up-arrow, #libraryTable QHeaderView::up-arrow { image: url({arrow_up}); width: 10px; height: 10px; }
#trackTable QHeaderView::down-arrow, #libraryTable QHeaderView::down-arrow { image: url({arrow_down}); width: 10px; height: 10px; }
QTableCornerButton::section { background: {canvas}; border: none; }
QMenuBar { background: transparent; color: {text_secondary}; }
QMenuBar::item { padding: 4px 6px; background: transparent; }
QMenuBar::item:selected { background: {selection}; color: {text_primary}; border-radius: 4px; }
QMenu { background: {surface}; color: {text_primary}; border: 1px solid {border_default}; padding: 4px; }
QMenu::item { padding: 5px 24px; border-radius: 4px; }
QMenu::item:selected { background: {selection}; color: {text_primary}; }
QMenu::item:disabled { color: {text_disabled}; }
QMenu::separator { height: 1px; background: {border_subtle}; margin: 4px 6px; }
QSplitter::handle { background: {border_subtle}; width: 1px; }
QStatusBar { background: {surface_raised}; color: {text_tertiary}; border-top: 1px solid {border_subtle}; font-size: 9pt; }
QStatusBar::item { border: none; }
QScrollBar:vertical { background: transparent; width: 8px; }
QScrollBar:horizontal { background: transparent; height: 8px; }
QScrollBar::handle { background: {border_default}; border-radius: 4px; min-height: 32px; min-width: 32px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
QTabBar::tab { background: {background_alt}; color: {text_secondary}; padding: 6px 12px; }
QTabBar::tab:selected { background: {selection}; color: {text_primary}; }
#smartRulesScroll, #syncFolders { border: none; background: {canvas}; }
#syncFoldersLabel { font-weight: 600; }
#smartRulesRoot, #smartRuleItems, #smartRuleRow { background: transparent; border: none; }
#smartRuleGroup { background: transparent; border-left: 2px solid {border_subtle}; }
#smartRuleAddRow, #smartRuleRemove, #smartRuleAdd, #smartRuleAddNested, #smartRuleRemoveGroup {
 min-width: 24px; max-width: 24px; min-height: 24px; max-height: 24px; padding: 1px; }
QToolTip { background: {surface}; color: {text_primary}; border: 1px solid {border_default}; padding: 2px 6px; }
)qss"));
    return sheet;
}
} // namespace deintunes::desktop::qt::style
