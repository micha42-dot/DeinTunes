// SPDX-License-Identifier: MIT
#include "sidebar.hpp"
#include "sidebar_button.hpp"
#include "cover_art.hpp"
#include "design.hpp"
#include "storage_report.hpp"
#include <QFontDatabase>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPixmap>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QListWidget>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>
#include <QFont>
#include <QFontMetrics>
#include <QResizeEvent>
#include <QStringList>
#include <QTimer>
#include <algorithm>
#include <cmath>

namespace deintunes::desktop::qt {
namespace {

// styles.py:419 Metrics.SIDEBAR_WIDTH, :530 Design.SIDEBAR_OUTER_MARGIN and
// :508 Design.CONTROL_GAP; design.hpp keeps the numbers.
constexpr int kWidth = style::metrics::SIDEBAR_WIDTH;
constexpr int kMargin = style::design::SIDEBAR_OUTER_MARGIN;
constexpr int kGap = style::design::CONTROL_GAP;
// sidebar.py:874 / :881 hide delays of the reference save indicator.
constexpr int kSavedHideMs = 2500;
constexpr int kErrorHideMs = 4000;
// SidebarNavButton.setBadgeCount caps its badge text at "999+".
constexpr int kBadgeLimit = 999;

QLocale number_locale(bool english) {
    return QLocale(english ? QLocale::English : QLocale::German,
                   english ? QLocale::UnitedStates : QLocale::Germany);
}
QString grouped(qint64 value, bool english) {
    return number_locale(english).toString(value);
}

class DownloadRow final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {100, 30}; }
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        painter->save();
        const auto area = option.rect.adjusted(8, 0, -8, -5);
        const auto status = index.data(Qt::UserRole + 1).toString();
        const int value = index.data(Qt::UserRole + 2).toInt();
        painter->setFont(option.font);
        painter->setPen(QColor(value == -3 ? style::text_secondary() : style::text_primary()));
        const auto title = option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight,
            std::max(0, area.width() - option.fontMetrics.horizontalAdvance(status) - 7));
        painter->drawText(area, Qt::AlignVCenter | Qt::AlignLeft, title);
        painter->setPen(QColor(value == -3 ? style::text_secondary() : style::accent()));
        painter->drawText(area, Qt::AlignVCenter | Qt::AlignRight, status);
        if (value != -3) {
            painter->fillRect(area.left(), area.bottom(), area.width(), 2, QColor(style::border_subtle()));
            if (value >= 0)
                painter->fillRect(area.left(), area.bottom(), area.width() * value / 1000, 2, QColor(style::accent()));
        }
        painter->restore();
    }
};

// QPushButton's default hint measures its label, not a layout of child meters.
// A stylesheet refresh must not shrink this composite control to toolbar height.
class StorageManageButton final : public QPushButton {
public:
    using QPushButton::QPushButton;
    QSize sizeHint() const override {
        auto size = QPushButton::sizeHint();
        if (layout()) size = size.expandedTo(layout()->sizeHint());
        return size;
    }
    QSize minimumSizeHint() const override { return sizeHint(); }
};

// i18n.tr() fills {v0}, {v1}, …; the catalog keeps that spelling, so the port
// fills the same placeholders instead of translating the format string.
QString fill(QString pattern, const QStringList& values) {
    for (int index = 0; index < values.size(); ++index)
        pattern.replace(QStringLiteral("{v%1}").arg(index), values.at(index));
    return pattern;
}

// ipodIllustration.ipod_placeholder(): the neutral drawing the reference falls
// back to when no product photo is known. Same box, colours and geometry; the
// card scales it into its 64x88 slot (sidebar.py:161-163, :462-463).
QPixmap ipodPlaceholder() {
    QPixmap pixmap(96, 136);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(QStringLiteral("#BAC6D6")), 1));
    painter.setBrush(QColor(QStringLiteral("#E1E7EF")));
    painter.drawRoundedRect(QRectF(9, 3, 78, 128), 10, 10);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(QStringLiteral("#142033")));
    painter.drawRoundedRect(QRectF(16, 11, 64, 49), 3, 3);
    painter.setPen(QColor(QStringLiteral("#F1F5F9")));
    QFont screen_font(QStringLiteral("Segoe UI"));
    screen_font.setPointSize(8);
    painter.setFont(screen_font);
    painter.drawText(QRectF(16, 11, 64, 49), Qt::AlignCenter, QStringLiteral("iPod"));
    painter.setPen(QPen(QColor(QStringLiteral("#BAC6D6")), 1));
    painter.setBrush(QColor(QStringLiteral("#C9D4E0")));
    painter.drawEllipse(QRectF(25, 75, 46, 46));
    painter.setBrush(QColor(QStringLiteral("#F8FAFC")));
    painter.drawEllipse(QRectF(40, 90, 16, 16));
    painter.end();
    return pixmap;
}

double gigabyte(quint64 bytes) {
    return static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
}

// The value beside a meter reserves room for the widest number the reference shows
// (three digits). A fixed pixel width clipped "124 GB frei" to 88px (the tool
// ui-shots reported it as CUT-HORIZONTAL); sizing from the sample keeps the bar
// steady while the free space drops from 124 to 9 GB and follows the language.
void reserve_value_width(QLabel* label, const QString& sample) {
    if (!label) return;
    label->setMinimumWidth(label->fontMetrics().horizontalAdvance(sample) + 4);
}

// The pane's plain labels (sidebar.py:101 label_widget / :581): plain text, no
// minimum width, optional bold face.
QLabel* makeSidebarLabel(const char* name, bool bold) {
    auto* label = new QLabel;
    label->setObjectName(QString::fromLatin1(name));
    label->setTextFormat(Qt::PlainText);
    label->setMinimumWidth(0);
    if (bold) {
        QFont font = label->font();
        font.setBold(true);
        label->setFont(font);
    }
    return label;
}

// TechInfoRow of sidebar.py:91-128: a maximum-width label and a selectable,
// right-aligned value in the monospace face.
class TechRow final : public QWidget {
public:
    explicit TechRow(const QString& label, QWidget* parent = nullptr) : QWidget(parent) {
        auto* layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 3, 0, 3);
        layout->setSpacing(6);
        auto* label_widget = new QLabel(label);
        label_widget->setTextFormat(Qt::PlainText);
        QFont label_font = label_widget->font();
        if (label_font.pointSizeF() > 0) label_font.setPointSizeF(label_font.pointSizeF() * 0.9);
        label_widget->setFont(label_font);
        label_widget->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
        layout->addWidget(label_widget);
        value_ = new QLabel(QStringLiteral("—"));
        value_->setTextFormat(Qt::PlainText);
        value_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        value_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        value_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        value_->setMinimumWidth(0);
        value_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        layout->addWidget(value_, 1);
    }
    void setValue(const QString& value, const QString& tooltip) {
        const QString shown = value.isEmpty() ? QStringLiteral("—") : value;
        value_->setText(shown);
        value_->setToolTip(tooltip.isEmpty() ? shown : tooltip);
    }
    QString value() const { return value_->text(); }

private:
    QLabel* value_ = nullptr;
};

} // namespace

Sidebar::Sidebar(bool english, QWidget* parent) : QWidget(parent), english_(english) {
    // sidebar.py:960-967: named frame, outer margin, control gap, fixed width.
    setObjectName(QStringLiteral("sidebar"));
    setFixedWidth(kWidth);
    // The pane is the drop target of the reference (window_layout.py:72-81); the window
    // installs its filter and resolves the row under the cursor (podcastDrag.py:11-18).
    setAcceptDrops(true);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(kMargin, kMargin, kMargin, kMargin);
    layout->setSpacing(kGap);

    const auto make_label = [](const char* name, bool bold) {
        auto* label = new QLabel;
        label->setObjectName(QString::fromLatin1(name));
        label->setTextFormat(Qt::PlainText);
        label->setMinimumWidth(0);
        if (bold) {
            QFont font = label->font();
            font.setBold(true);
            label->setFont(font);
        }
        return label;
    };

    // ── device block (sidebar.py:970 DeviceInfoCard) ──────────────────────
    auto* device = new QWidget;
    device->setObjectName(QStringLiteral("sidebarDevice"));
    auto* device_layout = new QVBoxLayout(device);
    constexpr int device_inset = style::design::CONTENT_GAP;
    device_layout->setContentsMargins(device_inset, device_inset, device_inset, style::design::CONTROL_GAP);
    device_layout->setSpacing(4);
    buildDeviceCard(device_layout);
    layout->addWidget(device);

    // ── command group (sidebar.py:976-1021) ───────────────────────────────
    buildDeviceActions(layout);

    const auto make_row_button = [&](const QString& name) {
        auto* button = new SidebarButton;
        button->setObjectName(name);
        button->setFixedHeight(style::design::SIDEBAR_ROW_HEIGHT);
        button->setCursor(Qt::PointingHandCursor);
        return button;
    };

    // ── "AUF DIESEM IPOD": the seven categories of the reference ───────────
    // sidebar.py:1044-1074 puts them under their own section header; the device root
    // is reached through the card/breadcrumb, not through a row.
    device_section_label_ = make_label("sidebarSectionDevice", true);
    layout->addWidget(device_section_label_);
    // Checkable buttons with stable object names instead of list items, so a
    // missing row can never be dereferenced by accident.
    auto* category_rows = new QVBoxLayout;
    category_rows->setSpacing(1);
    for (int index = 0; index < kSidebarCategoryCount; ++index) {
        auto* button = make_row_button(QStringLiteral("sidebarCategory%1").arg(index));
        button->setIcon(style::category_icon(index));
        button->setIconSize(QSize(style::design::SIDEBAR_ICON_SIZE, style::design::SIDEBAR_ICON_SIZE));
        button->setCheckable(true);
        button->setAutoExclusive(false);
        connect(button, &QPushButton::clicked, this, [this, index] { selectCategory(index); });
        category_rows->addWidget(button);
        categories_[index] = button;
    }
    playlist_list_ = new QListWidget(this);
    playlist_list_->setObjectName(QStringLiteral("devicePlaylists"));
    playlist_list_->hide();
    category_rows->addWidget(playlist_list_);
    layout->addLayout(category_rows);

    // ── "VERWALTUNG": backups, then the tag-fix row (sidebar.py:1027-1039) ──
    maintenance_section_label_ = make_label("sidebarSectionMaintenance", true);
    layout->addWidget(maintenance_section_label_);
    backup_button_ = make_row_button(QStringLiteral("sidebarBackups"));
    connect(backup_button_, &QPushButton::clicked, this, [this] {
        if (backups_activated) backups_activated();
    });
    layout->addWidget(backup_button_);

    // ── state lines: tag fixes (sidebar.py:1032) and the save indicator (:446) ─
    // The reference's tag-fix row is a SidebarNavButton whose badge carries the
    // field count (:1128 setBadgeCount). The port keeps the row as labels and puts
    // the count into a second label on its right: appended to one label it ran
    // past the sidebar width and lost its end.
    auto* tag_row = new QWidget;
    tag_row->setObjectName(QStringLiteral("sidebarTagFixesRow"));
    tag_row->setContentsMargins(style::design::SIDEBAR_ROW_PADDING, 0, style::design::SIDEBAR_ROW_PADDING, 0);
    auto* tag_row_layout = new QHBoxLayout(tag_row);
    tag_row_layout->setContentsMargins(0, 0, 0, 0);
    tag_row_layout->setSpacing(0);
    tag_fixes_label_ = make_label("sidebarTagFixes", false);
    tag_fixes_badge_ = make_label("sidebarTagFixesBadge", false);
    tag_fixes_badge_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    tag_fixes_badge_->hide();
    tag_row_layout->addWidget(tag_fixes_label_, 1);
    tag_row_layout->addWidget(tag_fixes_badge_, 0);
    // Both parts are the click target of sidebar.py:1032, because a click lands on
    // the label under the cursor. A QLabel has no signal, hence the event filter.
    for (auto* target : {tag_fixes_label_, tag_fixes_badge_}) {
        target->installEventFilter(this);
        target->setCursor(Qt::PointingHandCursor);
    }
    save_label_ = make_label("sidebarSave", false);
    save_label_->hide();
    layout->addWidget(tag_row);
    layout->addWidget(save_label_);
    download_heading_ = make_label("sidebarSectionDownloads", true);
    download_counts_ = make_label("sidebarDownloadCounts", false);
    downloads_ = new QListWidget(this);
    downloads_->setObjectName("sidebarDownloads");
    downloads_->setItemDelegate(new DownloadRow(downloads_));
    downloads_->setUniformItemSizes(true);
    downloads_->setSelectionMode(QAbstractItemView::NoSelection);
    downloads_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    downloads_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    downloads_->setFrameShape(QFrame::NoFrame);
    layout->addWidget(download_heading_);
    layout->addWidget(download_counts_);
    layout->addWidget(downloads_);
    setDownloadCounts(0, 0);
    layout->addStretch(1);

    setEjectAvailable(false);
    setTagFixesAvailable(false);
    setTagFixCount(0);
    applySelection();
    retranslate(english);
}

void Sidebar::setDownloadCounts(int active, int waiting) {
    const bool show = active + waiting > 0;
    download_heading_->setVisible(show);
    download_counts_->setVisible(show);
    downloads_->setVisible(show);
    if (!show) { downloads_->clear(); return; }
    download_heading_->setText(QStringLiteral("DOWNLOADS"));
    download_counts_->setText(text("%1 aktiv · %2 warten", "%1 active · %2 queued").arg(active).arg(waiting));
    const auto height = 30 * std::min(active + waiting, 5);
    if (downloads_->minimumHeight() != height) downloads_->setFixedHeight(height);
}

// ── builders of the device card (sidebar.py:970-1021) ────────────────────────

void Sidebar::buildDeviceCard(QVBoxLayout* device_layout) {
    auto* identity = new QHBoxLayout;
    identity->setSpacing(8);
    auto* details = new QVBoxLayout;
    details->setSpacing(4);
    details->addStretch();
    device_name_label_ = makeSidebarLabel("sidebarDeviceName", true);        // :170 name_label
    device_name_label_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    // The name elides against its own width (sidebar.py:539-553); the label reports
    // every width change so the elided text never outgrows its row.
    device_name_label_->installEventFilter(this);
    details->addWidget(device_name_label_);
    device_detail_label_ = makeSidebarLabel("sidebarDeviceDetail", false);   // :181 model_label
    device_detail_label_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    details->addWidget(device_detail_label_);
    device_cover_ = new QLabel;
    device_cover_->setObjectName(QStringLiteral("sidebarCover"));
    device_cover_->setFixedSize(40, 54);
    device_cover_->setAlignment(Qt::AlignCenter);
    device_cover_->setPixmap(ipodPlaceholder().scaled(device_cover_->size(), Qt::KeepAspectRatio,
                                                      Qt::SmoothTransformation));
    identity->addWidget(device_cover_);
    device_summary_label_ = makeSidebarLabel("sidebarDeviceSummary", false); // :205
    device_summary_label_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    device_summary_label_->setWordWrap(true);
    details->addWidget(device_summary_label_);
    details->addStretch();
    identity->addLayout(details, 1);
    device_layout->addLayout(identity);
    device_layout->addSpacing(2);
    buildCapacityBlock(device_layout);
    buildTechnicalDetails(device_layout);
}

void Sidebar::buildCapacityBlock(QVBoxLayout* device_layout) {
    // sidebar.py:211-320: "Speicher" and "Datenbank" share one clickable block
    // (storageManageButton), each with its own bar and value on the right.
    capacity_widget_ = new QWidget;
    capacity_widget_->setObjectName(QStringLiteral("sidebarCapacity"));
    auto* capacity_layout = new QVBoxLayout(capacity_widget_);
    capacity_layout->setContentsMargins(0, 0, 0, 0);
    capacity_layout->setSpacing(0);
    storage_manage_button_ = new StorageManageButton;
    storage_manage_button_->setObjectName(QStringLiteral("storageManageButton"));
    storage_manage_button_->setFocusPolicy(Qt::NoFocus);
    storage_manage_button_->setCursor(Qt::PointingHandCursor);
    storage_manage_button_->setEnabled(false);
    connect(storage_manage_button_, &QPushButton::clicked, this, [this] {
        if (storage_manage_activated) storage_manage_activated();
    });
    auto* meter_layout = new QVBoxLayout(storage_manage_button_);
    meter_layout->setContentsMargins(0, 0, 0, 0);
    meter_layout->setSpacing(4);
    auto* storage_heading = new QHBoxLayout;
    storage_heading->setContentsMargins(0, 0, 0, 0);
    storage_heading->setSpacing(6);
    storage_label_ = makeSidebarLabel("sidebarStorageLabel", true);          // :249
    storage_heading->addWidget(storage_label_);
    storage_heading->addStretch(1);
    storage_value_ = makeSidebarLabel("sidebarStorageValue", false);         // :254
    storage_value_->setText(QStringLiteral("—"));
    storage_value_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    storage_heading->addWidget(storage_value_);
    meter_layout->addLayout(storage_heading);
    storage_bar_ = new QProgressBar;                                        // :264-277
    storage_bar_->setObjectName(QStringLiteral("sidebarStorageBar"));
    storage_bar_->setFixedHeight(6);
    storage_bar_->setRange(0, 100);
    storage_bar_->setTextVisible(false);
    storage_bar_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    meter_layout->addWidget(storage_bar_);
    database_storage_widget_ = new QWidget;                                 // :279-316
    database_storage_widget_->setObjectName(QStringLiteral("sidebarDatabaseStorage"));
    auto* database_layout = new QVBoxLayout(database_storage_widget_);
    database_layout->setContentsMargins(0, 2, 0, 0);
    database_layout->setSpacing(4);
    auto* database_heading = new QHBoxLayout;
    database_heading->setContentsMargins(0, 0, 0, 0);
    database_heading->setSpacing(6);
    database_label_ = makeSidebarLabel("sidebarDatabaseLabel", true);        // :287
    database_heading->addWidget(database_label_);
    database_heading->addStretch(1);
    database_value_ = makeSidebarLabel("sidebarDatabaseValue", false);       // :292
    database_value_->setText(QStringLiteral("—"));
    database_value_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    database_heading->addWidget(database_value_);
    database_layout->addLayout(database_heading);
    database_bar_ = new QProgressBar;                                       // :302-313
    database_bar_->setObjectName(QStringLiteral("sidebarDatabaseBar"));
    database_bar_->setFixedHeight(6);
    database_bar_->setRange(0, 100);
    database_bar_->setTextVisible(false);
    database_bar_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    database_bar_->hide();
    database_layout->addWidget(database_bar_);
    database_storage_widget_->hide();
    meter_layout->addWidget(database_storage_widget_);
    capacity_layout->addWidget(storage_manage_button_);
    capacity_widget_->hide(); // shown once disk info arrives (sidebar.py:319)
    device_layout->addWidget(capacity_widget_);
}

void Sidebar::buildTechnicalDetails(QVBoxLayout* device_layout) {
    // sidebar.py:322-336: collapsible technical details.
    tech_toggle_ = new QToolButton;
    tech_toggle_->setObjectName(QStringLiteral("sidebarTechToggle"));
    tech_toggle_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    tech_toggle_->setArrowType(Qt::RightArrow);
    tech_toggle_->setAutoRaise(true);
    tech_toggle_->setCheckable(true);
    tech_toggle_->setEnabled(false);
    tech_toggle_->setFixedHeight(24);
    tech_toggle_->setCursor(Qt::PointingHandCursor);
    {
        // The reference sets FONT_SM for this control (sidebar.py:334).
        QFont font = tech_toggle_->font();
        font.setPointSize(style::metrics::FONT_SM);
        tech_toggle_->setFont(font);
    }
    connect(tech_toggle_, &QToolButton::clicked, this,
            [this] { setTechnicalDetailsExpanded(!tech_expanded_); });
    device_layout->addWidget(tech_toggle_, 0, Qt::AlignLeft);
    // sidebar.py:338-443: the rows live in a scroll area capped at 260 px.
    tech_container_ = new QScrollArea;
    tech_container_->setObjectName(QStringLiteral("sidebarTechDetails"));
    tech_container_->setWidgetResizable(true);
    tech_container_->setMaximumHeight(260);
    tech_container_->setFrameShape(QFrame::NoFrame);
    tech_container_->hide();
    tech_content_ = new QWidget;
    tech_content_->setObjectName(QStringLiteral("deviceTechnicalContent"));
    auto* tech_layout = new QVBoxLayout(tech_content_);
    tech_layout->setContentsMargins(0, 4, 0, 0);
    tech_layout->setSpacing(0);
    const auto add_section = [&](const char* title) {
        // sidebar.py:399-441 pass these headings without tr(): they stay English.
        auto* header = new QLabel(QString::fromLatin1(title));
        header->setTextFormat(Qt::PlainText);
        QFont font = header->font();
        font.setBold(true);
        header->setFont(font);
        tech_layout->addWidget(header);
    };
    const auto add_row = [&](const char* label) {
        auto* row = new TechRow(QString::fromLatin1(label));
        tech_rows_.insert(QString::fromLatin1(label), row);
        tech_layout->addWidget(row);
    };
    const auto add_separator = [&] {
        auto* line = new QFrame;
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        tech_layout->addWidget(line);
    };
    add_section("Identity");
    for (const char* label : {"Model #", "Serial", "Firmware", "Board", "Family ID",
                              "Updater ID", "Product", "FW GUID", "ID Method", "Conflicts"})
        add_row(label);
    add_separator();
    add_section("USB / SCSI");
    for (const char* label : {"USB VID", "USB PID", "USB Serial", "SCSI", "Bus/Format",
                              "USBSTOR", "USB Parent"})
        add_row(label);
    add_separator();
    add_section("Database");
    for (const char* label : {"Database", "DB Limit", "Device DB", "Shadow DB", "SQLite",
                              "DB ID", "Checksum", "Hash Scheme"})
        add_row(label);
    add_separator();
    add_section("Capabilities");
    for (const char* label : {"Podcasts", "Voice Memos", "Sparse Art", "Max Transfer",
                              "Max File", "Audio"})
        add_row(label);
    add_separator();
    add_section("Storage");
    for (const char* label : {"Disk Size", "Free Space", "Art Formats", "Photo Formats",
                              "Chapter Img"})
        add_row(label);
    // sidebar.py:1009 puts "Neu einlesen" into the technical content. It keeps
    // the pane's quiet centred button style (no local font or padding tweaks).
    rescan_button_ = new QPushButton;
    rescan_button_->setObjectName(QStringLiteral("sidebarRescan"));
    rescan_button_->setCursor(Qt::PointingHandCursor);
    rescan_button_->setEnabled(false);
    connect(rescan_button_, &QPushButton::clicked, this, [this] {
        if (rescan_available_ && rescan_device_activated) rescan_device_activated();
    });
    tech_layout->addWidget(rescan_button_);
    tech_container_->setWidget(tech_content_);
    device_layout->addWidget(tech_container_);
}

void Sidebar::buildDeviceActions(QVBoxLayout* layout) {
    // sidebar.py:976-1021: one compact command group below the card. The buttons
    // keep the pane's quiet centred style from the sheet; nothing here tweaks
    // their font or padding on top of it.
    auto* actions = new QWidget;
    actions->setObjectName(QStringLiteral("sidebarDeviceActions"));
    auto* actions_layout = new QVBoxLayout(actions);
    actions_layout->setContentsMargins(0, 0, 0, 0);
    actions_layout->setSpacing(kGap);
    auto* select_row = new QHBoxLayout;
    select_row->setContentsMargins(0, 0, 0, 0);
    select_row->setSpacing(kGap);
    // "iPod auswählen" and "Auswerfen" share one row: both keep their natural
    // width so no label gets squeezed below its hint (the layout gate flags
    // CUT-HORIZONTAL when the hint is wider than the box). The row stretches
    // the wider button, not both equally.
    select_device_button_ = new QPushButton;                        // sidebar.py:988
    select_device_button_->setObjectName(QStringLiteral("sidebarSelectDevice"));
    select_device_button_->setProperty("primary", false);
    select_device_button_->setCursor(Qt::PointingHandCursor);
    connect(select_device_button_, &QPushButton::clicked, this, [this] {
        if (select_device_activated) select_device_activated();
    });
    eject_button_ = new QPushButton;                                // sidebar.py:190
    eject_button_->setObjectName(QStringLiteral("sidebarEject"));
    eject_button_->setCursor(Qt::PointingHandCursor);
    eject_button_->setEnabled(false);
    connect(eject_button_, &QPushButton::clicked, this, [this] {
        if (eject_activated) eject_activated();
    });
    select_row->addWidget(select_device_button_, 1);
    select_row->addWidget(eject_button_, 0);
    // The row's free space goes to the wider button alone; sharing it equally
    // squeezed both labels below their hints (ui-shots CUT-HORIZONTAL).
    actions_layout->addLayout(select_row);
    sync_settings_button_ = new QPushButton;                        // sidebar.py:1013
    sync_settings_button_->setObjectName(QStringLiteral("sidebarSyncSettings"));
    sync_settings_button_->setCursor(Qt::PointingHandCursor);
    // library_navigation.py:13 enables it with a device only.
    sync_settings_button_->setEnabled(false);
    connect(sync_settings_button_, &QPushButton::clicked, this, [this] {
        if (sync_settings_activated) sync_settings_activated();
    });
    actions_layout->addWidget(sync_settings_button_);
    layout->addWidget(actions);
}

void Sidebar::retranslate(bool english) {
    english_ = english;
    for (int i = 0; i < downloads_->count(); ++i) {
        auto* item = downloads_->item(i);
        if (item->data(Qt::UserRole + 2).toInt() == -3)
            item->setData(Qt::UserRole + 1, text("Wartet", "Queued"));
    }
    static const char* const german[kSidebarCategoryCount] = {
        "Musik", "Podcasts", "Hörbücher", "Serien", "Filme", "Videos", "Playlists"};
    static const char* const english_names[kSidebarCategoryCount] = {
        "Music", "Podcasts", "Audiobooks", "TV Shows", "Movies", "Videos", "Playlists"};
    for (int index = 0; index < kSidebarCategoryCount; ++index) {
        if (!categories_[index]) continue;
        categories_[index]->setText(text(german[index], english_names[index]));
        // SidebarNavButton keeps the full text as tooltip so an elided row
        // stays readable (sidebarNavButton.py setText).
        categories_[index]->setToolTip(categories_[index]->text());
    }
    refreshDeviceLabels();
    // Section headers of the reference (sidebar.py:1027, podsyncShell.py).
    if (device_section_label_) {
        device_section_label_->setText(text("AUF DIESEM IPOD", "ON THIS IPOD"));
        device_section_label_->setToolTip(QString{});
    }
    if (maintenance_section_label_) maintenance_section_label_->setText(text("VERWALTUNG", "MAINTENANCE"));
    if (backup_button_) {
        backup_button_->setText(text("Backups", "Backups"));
        backup_button_->setToolTip(text("Sicherungen des iPods ansehen", "View the iPod's backups"));
    }
    // sidebar.py:190-200, :988-1020: the command group keeps its labels and hints.
    refreshDeviceActions();
    // The two meters of the card (sidebar.py:249, :287); the values quote words
    // ("frei", "belegt"), so they are re-rendered from the stored numbers.
    if (storage_label_) storage_label_->setText(text("Speicher", "Storage"));
    if (database_label_) database_label_->setText(text("Datenbank", "Database"));
    refreshCapacity();
    refreshTagFixes();
    save_label_->setText(saveText());
}

void Sidebar::selectCategory(int category, bool force_emit) {
    if (!categoryUsable(category)) {
        const int fallback = firstVisibleCategory();
        if (fallback < 0) return;
        category = fallback;
    }
    if (category == selected_) {
        const bool activate_device = !navigation_active_;
        applySelection();
        if ((force_emit || activate_device) && category_changed) category_changed(category);
        return;
    }
    selected_ = category;
    applySelection();
    if (category_changed) category_changed(category);
}

void Sidebar::applySelection() {
    for (int index = 0; index < kSidebarCategoryCount; ++index)
        if (categories_[index]) categories_[index]->setChecked(navigation_active_ && index == selected_);
}

void Sidebar::setNavigationActive(bool active) {
    if (navigation_active_ == active) return;
    navigation_active_ = active;
    applySelection();
}

void Sidebar::markCategory(int category) {
    // library_navigation.py:75-76: display_category sets the reference button's
    // selected state; the port marks the same row without reporting the change, so a
    // View-menu jump cannot re-enter showCategory().
    if (category < 0 || category >= kSidebarCategoryCount) return;
    selected_ = category;
    applySelection();
}

void Sidebar::setSyncSettingsAvailable(bool available) {
    if (sync_settings_button_) sync_settings_button_->setEnabled(available);
}

void Sidebar::setDropTarget(int category) {
    // podcastDrag.py:31-36: only the row under the cursor carries podsyncDropActive;
    // the stylesheet paints the accent frame of window_layout.py:76-78.
    for (int index = 0; index < kSidebarCategoryCount; ++index) {
        auto* row = categories_[index];
        if (!row) continue;
        const bool active = index == category;
        if (row->property("podsyncDropActive").toBool() == active) continue;
        row->setProperty("podsyncDropActive", active);
        row->style()->unpolish(row);
        row->style()->polish(row);
        row->update();
    }
}

bool Sidebar::categoryShown(int category) const {
    return category >= 0 && category < kSidebarCategoryCount && categories_[category] &&
           !categories_[category]->isHidden();
}

bool Sidebar::categoryUsable(int category) const {
    return categoryShown(category) && categories_[category]->isEnabled();
}

int Sidebar::firstVisibleCategory() const {
    // sidebar.py:1145: "Tracks" (the music category) is preferred, then the first
    // visible row in reference order. Only visibility counts here - an enabled-state
    // check would switch the page whenever a running task greys the rows for a moment.
    if (categoryShown(kSidebarMusicCategory)) return kSidebarMusicCategory;
    for (int index = 0; index < kSidebarCategoryCount; ++index)
        if (categoryShown(index)) return index;
    return -1;
}

void Sidebar::ensureSelectedVisible() {
    // sidebar.py:1154 _ensure_selected_category_visible
    // kSidebarDeviceCategory is the reference's "device card" state: no row is
    // checked, so nothing has to be brought into view.
    if (selected_ == kSidebarDeviceCategory) {
        applySelection();
        return;
    }
    // A row that is not shown any more must not stay selected (sidebar.py:1225).
    if (categoryShown(selected_)) {
        applySelection();
        return;
    }
    const int fallback = firstVisibleCategory();
    if (fallback < 0) return;
    selectCategory(fallback);
}

void Sidebar::setCategoryEnabled(int category, bool enabled) {
    if (category < 0 || category >= kSidebarCategoryCount || !categories_[category]) return;
    categories_[category]->setEnabled(enabled);
    // sidebar.py:1216-1240 refuses a *click* on a disabled row; greying a row - for a
    // moment, while a task runs - must not move the selection or the page in front. Only
    // a hidden row re-homes the selection (sidebar.py:1154).
}

void Sidebar::setVideoVisible(bool visible) {
    // sidebar.py:1179
    video_visible_ = visible;
    if (categories_[kSidebarVideoCategory]) categories_[kSidebarVideoCategory]->setVisible(visible);
    ensureSelectedVisible();
}

void Sidebar::setPodcastVisible(bool visible) {
    // sidebar.py:1193
    podcast_visible_ = visible;
    if (categories_[kSidebarPodcastCategory]) categories_[kSidebarPodcastCategory]->setVisible(visible);
    ensureSelectedVisible();
}

void Sidebar::clearCategory() {
    // The reference has no device row: its card returns to the device root and no
    // library row is checked (sidebar.py:1214 resetLibraryCategory does the same for
    // the category that is reported).
    selected_ = kSidebarDeviceCategory;
    applySelection();
}

void Sidebar::setBackupsAvailable(bool available) {
    // sidebar.py:1029-1031: the row exists, its click is gated by the device.
    backups_available_ = available;
    if (backup_button_) backup_button_->setEnabled(available);
}

void Sidebar::setEjectAvailable(bool available) {
    // sidebar.py:1120-1122 enables the eject button; the state itself lives in
    // the "available" property so retranslate() needs no extra member.
    eject_button_->setProperty("available", available);
    eject_button_->setEnabled(available);
}

bool Sidebar::ejectAvailable() const { return eject_button_->property("available").toBool(); }

void Sidebar::setTagFixesAvailable(bool available) {
    // sidebar.py:1124-1125. The badge belongs to the row, so it follows the state.
    tag_fixes_label_->setProperty("available", available);
    tag_fixes_label_->setEnabled(available);
    tag_fixes_badge_->setEnabled(available);
}

bool Sidebar::tagFixesAvailable() const { return tag_fixes_label_->property("available").toBool(); }

bool Sidebar::eventFilter(QObject* watched, QEvent* event) {
    // Only an available row reacts, like the reference's guarded slot
    // (sidebar.py:1032 checks the count before opening the dialog). The badge is
    // part of the row, so a click on it counts as well.
    if (watched == device_name_label_ && event->type() == QEvent::Resize) {
        // The elided name follows its own width (sidebar.py:539-553): the layout
        // gives it the room beside the illustration after the sidebar's resize.
        refreshDeviceLabels();
        return QWidget::eventFilter(watched, event);
    }
    const bool on_row = watched == tag_fixes_label_ || watched == tag_fixes_badge_;
    if (on_row && event->type() == QEvent::MouseButtonRelease &&
        tagFixesAvailable() && tag_fixes_activated) {
        tag_fixes_activated();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void Sidebar::setTagFixCount(int field_count, int track_count) {
    // sidebar.py:1131-1133 clamps both counts before showing the badge.
    const int fields = std::max(0, field_count);
    tag_fix_tracks_ = std::max(0, track_count);
    tag_fixes_label_->setProperty("count", fields);
    refreshTagFixes();
}

int Sidebar::tagFixCount() const { return tag_fixes_label_->property("count").toInt(); }

void Sidebar::show_save_indicator(const QString& state) {
    save_state_ = state;
    save_label_->setProperty("state", state);
    // sidebar.py:861-881: unknown states change nothing.
    if (state != QStringLiteral("saving") && state != QStringLiteral("saved") &&
        state != QStringLiteral("error")) return;
    save_label_->setText(saveText());
    save_label_->show();
    const int token = ++save_token_;
    if (state == QStringLiteral("saving")) return; // stays until the next state
    // sidebar.py:874 starts a 2500 ms timer, :881 a 4000 ms one.
    const int delay = state == QStringLiteral("saved") ? kSavedHideMs : kErrorHideMs;
    QTimer::singleShot(delay, this, [this, token] {
        if (token != save_token_) return; // a newer state owns the label
        save_state_.clear();
        save_label_->setProperty("state", QString());
        save_label_->hide();
    });
}

QString Sidebar::saveText() const {
    // sidebar.py:866 / :872 / :879
    if (save_state_ == QStringLiteral("saving")) return text("Wird gespeichert…", "Saving…");
    if (save_state_ == QStringLiteral("saved")) return text("✓ Gespeichert", "✓ Saved");
    if (save_state_ == QStringLiteral("error")) return text("⚠ Speichern fehlgeschlagen", "⚠ Save failed");
    return QString();
}

void Sidebar::updateDeviceInfo(const QString& name, const QString& model, int tracks, int /*albums*/,
                               qint64 size_bytes, qint64 duration_ms) {
    device_name_ = name;
    device_model_ = model;
    tracks_ = tracks;
    size_bytes_ = size_bytes;
    duration_ms_ = duration_ms;
    refreshDeviceLabels();
    refreshDeviceImage();
    // sidebar.py:562-564: a present name also unlocks eject, the technical card and
    // the library summary.
    setEjectAvailable(!name.isEmpty());
    if (tech_toggle_) tech_toggle_->setEnabled(!name.isEmpty());
    if (name.isEmpty()) setTechnicalDetailsExpanded(false);
    setRescanAvailable(!name.isEmpty() && rescan_available_);
}

void Sidebar::clearDeviceInfo() {
    // sidebar.py:1110-1118
    device_name_.clear();
    device_model_.clear();
    tracks_ = 0;
    size_bytes_ = 0;
    duration_ms_ = 0;
    save_state_.clear();
    save_label_->setProperty("state", QString());
    save_label_->hide();
    setEjectAvailable(false);
    setTagFixesAvailable(false);
    setTagFixCount(0);
    setVideoVisible(true);
    setPodcastVisible(true);
    setBackupsAvailable(false);
    // The card returns to its empty state: no meters (sidebar.py:886-894), no
    // technical rows (sidebar.py:1110-1118) and the neutral illustration (:459-463).
    capacity_bytes_ = 0;
    free_bytes_ = 0;
    database_bytes_ = 0;
    database_limit_bytes_ = 0;
    database_path_.clear();
    if (capacity_widget_) capacity_widget_->hide();
    if (storage_manage_button_) {
        storage_manage_button_->setEnabled(false);
        storage_manage_button_->setToolTip(QString{});
        storage_manage_button_->setMinimumHeight(0);
    }
    if (storage_bar_) storage_bar_->setValue(0);
    if (storage_value_) storage_value_->setText(QStringLiteral("—"));
    if (database_bar_) {
        database_bar_->setValue(0);
        database_bar_->hide();
    }
    if (database_value_) database_value_->setText(QStringLiteral("—"));
    if (database_storage_widget_) database_storage_widget_->hide();
    refreshDeviceImage();
    if (tech_toggle_) tech_toggle_->setEnabled(false);
    clearTechnicalDetails();
    setTechnicalDetailsExpanded(false);
    rescan_available_ = false;
    if (rescan_button_) rescan_button_->setEnabled(false);
    refreshDeviceLabels();
}

void Sidebar::setDeviceStorage(quint64 capacity_bytes, quint64 free_bytes) {
    // sidebar.py:723-735: the bar shows the used share, the value the free space.
    capacity_bytes_ = capacity_bytes;
    free_bytes_ = free_bytes;
    refreshCapacity();
}

void Sidebar::setDatabaseStorage(quint64 size_bytes, quint64 limit_bytes,
                                 const QString& database_path) {
    // sidebar.py:777-827: the meter needs a device-specific database limit; without
    // one the row stays hidden and the value keeps the reference's dash.
    database_bytes_ = size_bytes;
    database_limit_bytes_ = limit_bytes;
    database_path_ = database_path;
    refreshDatabase();
}

void Sidebar::refreshCapacity() {
    if (!capacity_widget_ || !storage_bar_ || !storage_value_) return;
    if (capacity_bytes_ == 0) {
        capacity_widget_->hide();
        return;
    }
    const quint64 used = capacity_bytes_ > free_bytes_ ? capacity_bytes_ - free_bytes_ : 0;
    const auto percent = static_cast<int>(static_cast<double>(used) * 100.0 /
                                          static_cast<double>(capacity_bytes_));
    storage_bar_->setValue(std::clamp(percent, 0, 100));
    // i18n: "{v0:.0f} GB frei" / "{v0:.0f} GB free" (sidebar.py:731).
    storage_value_->setText(fill(text("{v0} GB frei", "{v0} GB free"),
                                 {QString::number(gigabyte(free_bytes_), 'f', 0)}));
    reserve_value_width(storage_value_,
                        fill(text("{v0} GB frei", "{v0} GB free"), {QStringLiteral("000")}));
    const QString detail = fill(text("Gerätespeicher: {v0} GB von {v1} GB frei",
                                     "Device storage: {v0} GB free of {v1} GB"),
                                {number_locale(english_).toString(gigabyte(free_bytes_), 'f', 1),
                                 number_locale(english_).toString(gigabyte(capacity_bytes_), 'f', 1)});
    capacity_widget_->setToolTip(detail);
    if (storage_manage_button_) {
        storage_manage_button_->setToolTip(detail);
        storage_manage_button_->setEnabled(true);
    }
    capacity_widget_->show();
    refreshDatabase(); // the database row shares the block and the tooltip
}

void Sidebar::refreshDatabase() {
    if (!database_storage_widget_ || !database_bar_ || !database_value_) return;
    if (database_limit_bytes_ == 0) {
        database_bar_->setValue(0);
        database_value_->setText(QStringLiteral("—"));
        database_bar_->hide();
        database_storage_widget_->hide();
        if (storage_manage_button_) {
            storage_manage_button_->setMinimumHeight(28);
            storage_manage_button_->updateGeometry();
        }
        return;
    }
    const auto percent = static_cast<int>(static_cast<double>(database_bytes_) * 100.0 /
                                          static_cast<double>(database_limit_bytes_));
    database_bar_->setValue(std::clamp(percent, 0, 100));
    const QString size_text = format_storage_size(database_bytes_);
    const QString limit_text = format_storage_size(database_limit_bytes_);
    const QString name = database_path_.isEmpty()
                             ? text("Datenbank", "Database")
                             : QFileInfo(database_path_).fileName();
    const QString status = database_bytes_ > database_limit_bytes_
                               ? text("überschritten", "over limit")
                               : text("belegt", "used");
    // i18n: "{v0}: {v1} von {v2} Datenbanklimit {v3}" (sidebar.py:813).
    const QString detail = fill(text("{v0}: {v1} von {v2} Datenbanklimit {v3}",
                                     "{v0}: {v1} of {v2} database limit {v3}"),
                                {name, size_text, limit_text, status});
    database_bar_->setToolTip(detail);
    // i18n: "{v0}% belegt" / "{v0}% used" (sidebar.py:815).
    database_value_->setText(fill(text("{v0}% belegt", "{v0}% used"),
                                  {QString::number(percent)}));
    reserve_value_width(database_value_,
                        fill(text("{v0}% belegt", "{v0}% used"), {QStringLiteral("000")}));
    if (storage_manage_button_) {
        storage_manage_button_->setToolTip(fill(
            text("Datenbankspeicher verwalten\n{v0}: {v1} von {v2} Datenbanklimit {v3}",
                 "Manage database storage\n{v0}: {v1} of {v2} database limit {v3}"),
            {name, size_text, limit_text, status}));
        storage_manage_button_->setEnabled(true);
        // QPushButton computes its size hint from its own label, so both meters
        // need the reference's reserved height (sidebar.py:820-824).
        storage_manage_button_->setMinimumHeight(68);
        storage_manage_button_->updateGeometry();
    }
    database_storage_widget_->show();
    database_bar_->show();
    if (capacity_widget_) capacity_widget_->show();
}

void Sidebar::refreshDeviceActions() {
    // sidebar.py:988-1020 and the technical toggle (:324), with the catalog's own
    // wording: "Auswählen…" / "Choose…", "Auswerfen" / "Eject", "Sync-Einstellungen…"
    // / "Sync settings…", "Technische Details" / "Technical details", "Neu einlesen"
    // / "Rescan".
    if (select_device_button_) {
        select_device_button_->setText(text("Auswählen…", "Choose…"));
        select_device_button_->setToolTip(text("iPod auswählen oder wechseln",
                                               "Choose or switch the iPod"));
    }
    if (eject_button_) {
        eject_button_->setText(text("Auswerfen", "Eject"));
        eject_button_->setToolTip(text("iPod sicher auswerfen", "Safely eject iPod"));
    }
    if (sync_settings_button_) {
        sync_settings_button_->setText(text("Sync-Einstellungen…", "Sync settings…"));
        sync_settings_button_->setToolTip(text("Synchronisierungsregeln des iPods bearbeiten",
                                               "Edit the iPod's synchronization rules"));
    }
    if (tech_toggle_) tech_toggle_->setText(text("Technische Details", "Technical details"));
    if (rescan_button_) {
        rescan_button_->setText(text("Neu einlesen", "Rescan"));
        rescan_button_->setToolTip(text("Die Gerätedatenbank neu einlesen",
                                        "Read the device database again"));
    }
}

void Sidebar::setTechnicalValue(const QString& label, const QString& value,
                                const QString& tooltip) {
    // sidebar.py:596-745: the row is addressed by the reference's own label; an
    // unknown label is ignored instead of creating a row the reference lacks.
    const auto found = tech_rows_.find(label);
    if (found == tech_rows_.end()) return;
    static_cast<TechRow*>(found.value())->setValue(value, tooltip);
}

QString Sidebar::technicalValue(const QString& label) const {
    const auto found = tech_rows_.find(label);
    return found == tech_rows_.end() ? QString{} : static_cast<TechRow*>(found.value())->value();
}

void Sidebar::clearTechnicalDetails() {
    // sidebar.py:596-745 falls back to "—" for every value it does not know.
    for (auto* row : tech_rows_) static_cast<TechRow*>(row)->setValue(QString{}, QString{});
}

void Sidebar::setTechnicalDetailsExpanded(bool expanded) {
    // sidebar.py:521-529: the container follows the toggle, the chevron turns.
    tech_expanded_ = expanded;
    if (tech_toggle_) {
        tech_toggle_->setChecked(expanded);
        tech_toggle_->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
    }
    if (tech_container_) tech_container_->setVisible(expanded);
}

void Sidebar::setRescanAvailable(bool available) {
    // sidebar.py:990/1009: "Neu einlesen" mirrors the device action.
    rescan_available_ = available && !device_name_.isEmpty();
    if (rescan_button_) rescan_button_->setEnabled(rescan_available_);
}

void Sidebar::resetLibraryCategory() {
    // sidebar.py:1214-1221 always reports the default category, even when it is
    // already selected.
    selected_ = kSidebarMusicCategory;
    applySelection();
    if (category_changed) category_changed(selected_);
}

QPushButton* Sidebar::categoryButton(int category) const {
    if (category < 0 || category >= kSidebarCategoryCount) return nullptr;
    return categories_[category];
}

void Sidebar::refreshDeviceLabels() {
    const bool connected = !device_name_.isEmpty();
    const QString name = connected ? device_name_ : text("Kein Gerät verbunden", "No device connected");
    // sidebar.py:539-553 elides against the label width and keeps the full name
    // in the tooltip. The reference appends a rename hint; renaming is not
    // ported, so the tooltip stays the plain name.
    const QFontMetrics metrics(device_name_label_->font());
    device_name_label_->setText(
        metrics.elidedText(name, Qt::ElideRight, std::max(80, device_name_label_->width())));
    device_name_label_->setToolTip(name);
    device_detail_label_->setText(device_model_);
    device_detail_label_->setVisible(!device_model_.isEmpty()); // sidebar.py:561
    device_summary_label_->setText(summaryText());
    device_summary_label_->setVisible(connected); // sidebar.py:564
}

QString Sidebar::deviceImageName() const {
    if (device_name_.isEmpty()) return QStringLiteral("iPodGeneric.png");
    return QString::fromStdString(ipod_model_image_name(device_model_.toStdString()));
}

void Sidebar::refreshDeviceImage() {
    if (!device_cover_) return;
    // No binary assets are shipped, so the card keeps the painted placeholder
    // (sidebar.py:161-163, :462-463) and records the resolved file name for
    // the tests. A missing asset can never leave the cover blank.
    device_cover_->setPixmap(ipodPlaceholder().scaled(device_cover_->size(), Qt::KeepAspectRatio,
                                                      Qt::SmoothTransformation));
    device_cover_->setProperty("ipodImage", deviceImageName());
}

QString Sidebar::summaryText() const {
    // sidebar.py:205: the summary line without a device.
    if (device_name_.isEmpty()) return text("— Titel · — Stunden", "— tracks · — hours");
    const auto songs = grouped(tracks_, english_);
    const auto count = english_ && tracks_ == 1 ? QStringLiteral("1 track")
                                                : songs + text(" Titel", " tracks");
    if (duration_ms_ <= 0) return count;
    if (duration_ms_ < 60000) return count + text(" · < 1 Min.", " · < 1 min");
    if (duration_ms_ < 3600000)
        return count + text(" · %1 Min.", " · %1 min").arg(duration_ms_ / 60000);
    if (duration_ms_ == 3600000) return count + text(" · 1 Stunde", " · 1 hour");
    const double hours = static_cast<double>(duration_ms_) / 3600000.0;
    QString hours_text;
    if (hours >= 100.0) hours_text = grouped(static_cast<qint64>(std::llround(hours)), english_);
    else if (hours >= 10.0) hours_text = QString::number(static_cast<qint64>(std::llround(hours)));
    else hours_text = number_locale(english_).toString(hours, 'f', 1);
    return count + text(" · %1 Stunden", " · %1 hours").arg(hours_text);
}

QString Sidebar::tagFixText() const {
    return text("Tags vereinheitlichen", "Normalize tags");
}

QString Sidebar::tagFixBadge() const {
    // SidebarNavButton.setBadgeCount caps its badge text at "999+".
    const int fields = tagFixCount();
    if (fields <= 0) return QString{};
    const QString value = fields > kBadgeLimit ? QStringLiteral("999+") : grouped(fields, english_);
    return QStringLiteral("(") + value + QStringLiteral(")");
}

QString Sidebar::tagFixTooltip() const {
    // sidebar.py:1134-1143
    const int fields = tagFixCount();
    if (fields <= 0)
        return text("iPod-kompatible Tag-Korrekturen für die gesamte Mediathek prüfen und anwenden.",
                    "Preview and apply iPod-friendly tag fixes across the whole library.");
    const QString field_word = fields == 1 ? text("Feld", "field") : text("Felder", "fields");
    const QString track_word = tag_fix_tracks_ == 1 ? text("Titel", "track") : text("Titeln", "tracks");
    return fill(text("Normalisierbare Tag-Änderungen: {v0} {v1} bei {v2} {v3}.",
                     "{v0} tag {v1} can be normalized across {v2} {v3}."),
                {grouped(fields, english_), field_word, grouped(tag_fix_tracks_, english_), track_word});
}

void Sidebar::refreshTagFixes() {
    // The wording elides against the room the badge leaves, and keeps its full
    // text in the tooltip (the device name does the same, sidebar.py:539-553). The
    // badge never elides: as part of one appended string its end was cut by the
    // sidebar width. The badge is measured before the wording, because showing it
    // takes the room away from the wording in the same pass.
    const QString badge = tagFixBadge();
    tag_fixes_badge_->setText(badge);
    tag_fixes_badge_->setVisible(!badge.isEmpty());
    const QFontMetrics metrics(tag_fixes_label_->font());
    const int badge_room = badge.isEmpty() ? 0 : tag_fixes_badge_->sizeHint().width();
    // The room comes from the row, not from the label: while the badge appears or
    // disappears the label still has its old width, and would then elide against a
    // width that no longer applies.
    const QWidget* row = tag_fixes_label_->parentWidget();
    const int row_width = row != nullptr ? row->contentsRect().width() : tag_fixes_label_->width();
    const int room = std::max(80, row_width - badge_room);
    tag_fixes_label_->setText(metrics.elidedText(tagFixText(), Qt::ElideRight, room));
    const QString tooltip = tagFixTooltip();
    tag_fixes_label_->setToolTip(tooltip);
    tag_fixes_badge_->setToolTip(tooltip);
}

void Sidebar::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    refreshDeviceLabels(); // re-elide against the new width (sidebar.py:531)
    refreshTagFixes();     // the badge shares the row, so the wording re-elides too
}

QString Sidebar::text(const char* german, const char* english) const {
    return QString::fromUtf8(english_ ? english : german);
}

} // namespace deintunes::desktop::qt


