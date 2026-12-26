// SPDX-License-Identifier: MIT
// The settings strip of one selected show.
//
// Reference: gui/widgets/podcastBrowser.py:1984-2021 - a frame of label+control pairs
// (episode slots, fill mode, clearing) in the feed header, hidden until
// "Podcast-Reiheneinstellungen" toggles it (podsyncHeader.py:54-55, :198-199), saving on
// every change (:2012-2017). The reference has one strip per browser; the port has two
// browsers (the podcast page shows the PC catalogue, the dock the device's), so each
// surface owns one instance.
#pragma once
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QString>
#include <QTableView>
#include <algorithm>
#include <exception>
#include <functional>
#include <initializer_list>
#include <tuple>
#include <utility>

#include "flow_layout.hpp"
#include "podcast_catalog.hpp"
#include "podcast_feed.hpp"

namespace deintunes::desktop::qt {

class PodcastFeedSettings final : public QFrame {
public:
    // `selected_row` names the show of this browser (the page and the dock share one
    // selection, the catalogue follows the active surface). `text_for` translates the
    // labels and messages with the window's language.
    PodcastFeedSettings(PodcastCatalog* catalogue, std::function<int()> selected_row,
                        const QString& object_name,
                        std::function<QString(const char*, const char*)> text_for,
                        QWidget* parent = nullptr)
        : QFrame(parent), catalogue_(catalogue), selected_row_(std::move(selected_row)),
          text_(std::move(text_for)) {
        setObjectName(object_name);
        setFrameShape(QFrame::NoFrame);
        // The reference puts the pairs into a flow layout (podcastBrowser.py:1984-1988),
        // so a narrow window wraps them instead of squeezing the captions.
        auto* row = new FlowLayout(this, 12);
        auto policy = sizePolicy();
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
        const auto pair = [row](const QString& caption, QWidget* control) {
            auto* holder = new QWidget;
            auto* pair_layout = new QHBoxLayout(holder);
            pair_layout->setContentsMargins(0, 0, 0, 0);
            pair_layout->setSpacing(6);
            auto* label = new QLabel(caption);
            label->setTextFormat(Qt::PlainText);
            pair_layout->addWidget(label);
            pair_layout->addWidget(control);
            row->addWidget(holder);
        };
        slots_ = new QSpinBox;
        slots_->setObjectName(object_name + QStringLiteral("/slots"));
        slots_->setRange(1, 50);                      // :1991
        slots_->setValue(3);                          // :1992
        slots_->setFixedWidth(60);                    // :1993
        pair(text_("Folgen:", "Episodes:"), slots_);   // :2006
        fill_ = new QComboBox;
        fill_->setObjectName(object_name + QStringLiteral("/fill"));
        fill_->addItem(text_("Neueste Folge", "Newest Episode"), QStringLiteral("newest")); // :1997
        fill_->addItem(text_("Nächste Folge", "Next Episode"), QStringLiteral("next"));
        pair(text_("Füllen mit:", "Fill with:"), fill_);                                     // :2007
        method_ = new QComboBox;
        method_->setObjectName(object_name + QStringLiteral("/clearMethod"));
        method_->addItem(text_("Bei bestätigtem Sync entfernen", "Remove on confirmed sync"),
                         QStringLiteral("remove"));                                        // :1998-1999
        method_->addItem(text_("Zum Ersetzen markieren", "Mark for replacement"),
                         QStringLiteral("replace"));
        method_->setFixedWidth(205);
        pair(text_("Entfernen:", "Remove:"), method_);                                       // :2008
        listened_ = new QComboBox;
        listened_->setObjectName(object_name + QStringLiteral("/clearListened"));
        listened_->addItem(text_("Ja", "Yes"), true);                                       // :2000
        listened_->addItem(text_("Nein", "No"), false);
        listened_->setFixedWidth(70);
        pair(text_("Gehört → entfernen:", "Listened → remove:"), listened_);                 // :2009
        older_ = new QComboBox;
        older_->setObjectName(object_name + QStringLiteral("/clearOlder"));
        for (const auto& [value, german, english] :
             std::initializer_list<std::tuple<const char*, const char*, const char*>>{
                 {"immediate", "Sofort", "Immediately"}, {"1_day", "1 Tag", "1 Day"},
                 {"3_days", "3 Tage", "3 Days"},         {"1_week", "1 Woche", "1 Week"},
                 {"2_weeks", "2 Wochen", "2 Weeks"},     {"1_month", "1 Monat", "1 Month"},
                 {"2_months", "2 Monate", "2 Months"},   {"3_months", "3 Monate", "3 Months"},
                 {"never", "Nie", "Never"}})                                          // :2001-2004
            older_->addItem(text_(german, english), QString::fromLatin1(value));
        pair(text_("Entfernen ab Alter:", "Remove older than:"), older_);                    // :2010
        hide();                                                                             // :2020
        // Every change saves at once (:2013-2017).
        connect(slots_, &QSpinBox::valueChanged, this, [this] { save(); });
        for (auto* combo : {fill_, method_, listened_, older_})
            connect(combo, &QComboBox::currentIndexChanged, this, [this] { save(); });
    }

    // Status text after a save; the window shows it in its own status line.
    std::function<void(const QString&)> status;

    // Fills the strip from the selected show and disables it without one
    // (podsyncHeader.py:249). Without a show the values stay untouched, so a refresh
    // cannot write into the wrong row.
    void reload() {
        if (catalogue_ == nullptr || !selected_row_) return;
        const auto feed = catalogue_->feed(selected_row_());
        setEnabled(feed.has_value());
        if (!feed) return;
        const QSignalBlocker block_slots(slots_), block_fill(fill_), block_method(method_),
            block_listened(listened_), block_older(older_);
        slots_->setValue(static_cast<int>(feed->episode_slots));
        fill_->setCurrentIndex(std::max(0, fill_->findData(QString::fromStdString(feed->fill_mode))));
        method_->setCurrentIndex(
            std::max(0, method_->findData(QString::fromStdString(feed->clear_method))));
        listened_->setCurrentIndex(
            std::max(0, static_cast<int>(listened_->findData(feed->clear_when_listened))));
        older_->setCurrentIndex(
            std::max(0, older_->findData(QString::fromStdString(feed->clear_older_than))));
    }

private:
    void save() {
        const auto row = selected_row_ ? selected_row_() : -2;
        const auto feed = (catalogue_ != nullptr && row >= 0) ? catalogue_->feed(row)
                                                             : std::optional<PodcastFeed>{};
        if (!catalogue_ || !catalogue_->opened() || !isEnabled() || !feed) return;
        const auto episode_slots = static_cast<std::uint32_t>(slots_->value());
        const auto fill = fill_->currentData().toString().toStdString();
        const auto method = method_->currentData().toString().toStdString();
        const auto listened = listened_->currentData().toBool();
        const auto older = older_->currentData().toString().toStdString();
        if (episode_slots == feed->episode_slots && fill == feed->fill_mode &&
            method == feed->clear_method && listened == feed->clear_when_listened &&
            older == feed->clear_older_than)
            return;
        try {
            if (!catalogue_->update_settings(row, episode_slots, fill, listened, older, method)) {
                reload();
                if (status) status(text_("Ein Vorgang läuft noch. Bitte gleich erneut versuchen.",
                                         "A task is still running. Please try again shortly."));
                return;
            }
        } catch (const std::exception& failure) {
            reload();
            if (status) status(text_("Speichern fehlgeschlagen: ", "Could not save settings: ") +
                               QString::fromUtf8(failure.what()));
            return;
        }
        if (status) status(text_("Podcast-Einstellungen gespeichert", "Podcast settings saved"));
    }

    PodcastCatalog* catalogue_;
    std::function<int()> selected_row_;
    std::function<QString(const char*, const char*)> text_;
    QSpinBox* slots_ = nullptr;
    QComboBox *fill_ = nullptr, *method_ = nullptr, *listened_ = nullptr, *older_ = nullptr;
};

} // namespace deintunes::desktop::qt


