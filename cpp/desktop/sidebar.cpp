// SPDX-License-Identifier: MIT
#include "sidebar.hpp"
#include "design.hpp"
#include <QLabel>
#include <QPushButton>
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

// The reference formats every count in this pane with f"{value:,}"
// (sidebar.py:832, :1142); the port has to show the same text.
QString grouped(qint64 value) {
    const bool negative = value < 0;
    QString digits = QString::number(negative ? -value : value);
    for (int at = digits.size() - 3; at > 0; at -= 3) digits.insert(at, QLatin1Char(','));
    return negative ? QString(QLatin1Char('-')) + digits : digits;
}

// i18n.tr() fills {v0}, {v1}, …; the catalog keeps that spelling, so the port
// fills the same placeholders instead of translating the format string.
QString fill(QString pattern, const QStringList& values) {
    for (int index = 0; index < values.size(); ++index)
        pattern.replace(QStringLiteral("{v%1}").arg(index), values.at(index));
    return pattern;
}

} // namespace

Sidebar::Sidebar(bool english, QWidget* parent) : QWidget(parent), english_(english) {
    // sidebar.py:960-967: named frame, outer margin, control gap, fixed width.
    setObjectName(QStringLiteral("sidebar"));
    setFixedWidth(kWidth);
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
    // The technical detail card of the reference is not ported yet, so the
    // block keeps its visible headline: name, model and library summary.
    auto* device = new QWidget;
    device->setObjectName(QStringLiteral("sidebarDevice"));
    auto* device_layout = new QVBoxLayout(device);
    device_layout->setContentsMargins(0, 0, 0, 0);
    device_layout->setSpacing(2);
    device_name_label_ = make_label("sidebarDeviceName", true);        // sidebar.py:170 name_label
    device_detail_label_ = make_label("sidebarDeviceDetail", false);   // sidebar.py:181 model_label
    device_summary_label_ = make_label("sidebarDeviceSummary", false); // sidebar.py:205 library_summary_label
    device_layout->addWidget(device_name_label_);
    device_layout->addWidget(device_detail_label_);
    device_layout->addWidget(device_summary_label_);
    layout->addWidget(device);

    // ── library categories (sidebar.py:1060-1074) ─────────────────────────
    // Checkable buttons with stable object names instead of list items, so a
    // missing row can never be dereferenced by accident.
    for (int index = 0; index < kSidebarCategoryCount; ++index) {
        auto* button = new QPushButton;
        button->setObjectName(QStringLiteral("sidebarCategory%1").arg(index));
        button->setCheckable(true);
        button->setAutoExclusive(false);
        button->setCursor(Qt::PointingHandCursor);
        connect(button, &QPushButton::clicked, this, [this, index] { selectCategory(index); });
        layout->addWidget(button);
        categories_[index] = button;
    }

    // ── state lines: eject (sidebar.py:190), tag fixes (:1032), save (:446) ─
    eject_label_ = make_label("sidebarEject", false);
    tag_fixes_label_ = make_label("sidebarTagFixes", false);
    save_label_ = make_label("sidebarSave", false);
    save_label_->hide();
    layout->addWidget(eject_label_);
    layout->addWidget(tag_fixes_label_);
    layout->addWidget(save_label_);
    layout->addStretch(1);

    setEjectAvailable(false);
    setTagFixesAvailable(false);
    setTagFixCount(0);
    applySelection();
    retranslate(english);
}

void Sidebar::retranslate(bool english) {
    english_ = english;
    static const char* const german[kSidebarCategoryCount] = {"Gerät", "Musik", "Videos", "Podcasts", "Fotos"};
    static const char* const english_names[kSidebarCategoryCount] = {"Device", "Music", "Videos", "Podcasts", "Photos"};
    for (int index = 0; index < kSidebarCategoryCount; ++index) {
        if (!categories_[index]) continue;
        categories_[index]->setText(text(german[index], english_names[index]));
        // SidebarNavButton keeps the full text as tooltip so an elided row
        // stays readable (sidebarNavButton.py setText).
        categories_[index]->setToolTip(categories_[index]->text());
    }
    refreshDeviceLabels();
    // sidebar.py:190-200: the eject control keeps its label and its hint.
    eject_label_->setText(text("Auswerfen", "Eject"));
    eject_label_->setToolTip(text("iPod sicher auswerfen", "Safely eject iPod"));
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
        applySelection();
        if (force_emit && category_changed) category_changed(category);
        return;
    }
    selected_ = category;
    applySelection();
    if (category_changed) category_changed(category);
}

void Sidebar::applySelection() {
    for (int index = 0; index < kSidebarCategoryCount; ++index)
        if (categories_[index]) categories_[index]->setChecked(index == selected_);
}

bool Sidebar::categoryShown(int category) const {
    return category >= 0 && category < kSidebarCategoryCount && categories_[category] &&
           !categories_[category]->isHidden();
}

bool Sidebar::categoryUsable(int category) const {
    return categoryShown(category) && categories_[category]->isEnabled();
}

int Sidebar::firstVisibleCategory() const {
    // sidebar.py:1145: "Tracks" (the music category) is preferred, then the
    // first visible row in reference order.
    if (categoryShown(kSidebarMusicCategory)) return kSidebarMusicCategory;
    for (int index = 0; index < kSidebarCategoryCount; ++index)
        if (categoryShown(index)) return index;
    return -1;
}

void Sidebar::ensureSelectedVisible() {
    // sidebar.py:1154 _ensure_selected_category_visible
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
    // A disabled row must not stay selected (sidebar.py:1225 rejects it).
    if (selected_ == category && !categoryUsable(category)) selectCategory(category);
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

void Sidebar::setPhotoVisible(bool visible) {
    // sidebar.py:1206
    photo_visible_ = visible;
    if (categories_[kSidebarPhotoCategory]) categories_[kSidebarPhotoCategory]->setVisible(visible);
    ensureSelectedVisible();
}

void Sidebar::setEjectAvailable(bool available) {
    // sidebar.py:1120-1122 enables the eject button; the state itself lives in
    // the "available" property so retranslate() needs no extra member.
    eject_label_->setProperty("available", available);
    eject_label_->setEnabled(available);
}

bool Sidebar::ejectAvailable() const { return eject_label_->property("available").toBool(); }

void Sidebar::setTagFixesAvailable(bool available) {
    // sidebar.py:1124-1125
    tag_fixes_label_->setProperty("available", available);
    tag_fixes_label_->setEnabled(available);
}

bool Sidebar::tagFixesAvailable() const { return tag_fixes_label_->property("available").toBool(); }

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
    // sidebar.py:562: a present name enables eject; app.py:1229 overrides that
    // for an eject-only device through setEjectAvailable().
    setEjectAvailable(!name.isEmpty());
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
    setPhotoVisible(true);
    refreshDeviceLabels();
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

QString Sidebar::summaryText() const {
    // sidebar.py:205: the summary line without a device.
    if (device_name_.isEmpty()) return text("— Titel · — Stunden", "— tracks · — hours");
    // sidebar.py:832-846 converts the playtime into hours.
    const double hours = static_cast<double>(duration_ms_) / 3600000.0;
    QString hours_text;
    if (hours >= 100.0) hours_text = grouped(static_cast<qint64>(std::llround(hours)));
    else if (hours >= 10.0) hours_text = QString::number(static_cast<qint64>(std::llround(hours)));
    else if (hours >= 1.0) hours_text = QString::number(hours, 'f', 1);
    else hours_text = QStringLiteral("0");
    const QString songs = tracks_ != 0 ? grouped(tracks_) : QStringLiteral("0");
    return fill(text("{v0} Titel · {v1} Stunden", "{v0} tracks · {v1} hours"), {songs, hours_text});
}

QString Sidebar::tagFixText() const {
    // sidebar.py:1032 passes this label without tr(); the catalog has no entry,
    // so the row keeps the German spelling in both languages. The reference
    // shows the field count in a badge (SidebarNavButton.setBadgeCount); the
    // port appends it to the label because it has no badge widget.
    const int fields = tagFixCount();
    if (fields <= 0) return QStringLiteral("Tags vereinheitlichen");
    const QString badge = fields > kBadgeLimit ? QStringLiteral("999+") : grouped(fields);
    return QStringLiteral("Tags vereinheitlichen (") + badge + QLatin1Char(')');
}

QString Sidebar::tagFixTooltip() const {
    // sidebar.py:1134-1143
    const int fields = tagFixCount();
    if (fields <= 0)
        return text("iPod-kompatible Tag-Korrekturen für die gesamte Mediathek prüfen und anwenden.",
                    "Preview and apply iPod-friendly tag fixes across the whole library.");
    // The reference builds these words in English and translates the sentence
    // around them (sidebar.py:1139-1142), so they stay English in both.
    const QString field_word = fields == 1 ? QStringLiteral("field") : QStringLiteral("fields");
    const QString track_word = tag_fix_tracks_ == 1 ? QStringLiteral("track") : QStringLiteral("tracks");
    return fill(text("Normalisierbare Tag-Änderungen: {v0} {v1} bei {v2} {v3}.",
                     "{v0} tag {v1} can be normalized across {v2} {v3}."),
                {grouped(fields), field_word, grouped(tag_fix_tracks_), track_word});
}

void Sidebar::refreshTagFixes() {
    tag_fixes_label_->setText(tagFixText());
    tag_fixes_label_->setToolTip(tagFixTooltip());
}

void Sidebar::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    refreshDeviceLabels(); // re-elide against the new width (sidebar.py:531)
}

QString Sidebar::text(const char* german, const char* english) const {
    return QString::fromUtf8(english_ ? english : german);
}

} // namespace deintunes::desktop::qt


