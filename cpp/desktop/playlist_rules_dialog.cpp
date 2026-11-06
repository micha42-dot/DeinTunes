// SPDX-License-Identifier: MIT
#include "playlist_rules_dialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTimeZone>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cstdlib>

namespace deintunes::desktop::qt {
namespace {

// Every widget the editor creates carries a name, so the window test can find it
// the same way it finds the rest of the window.
constexpr const char* k_value_name = "smartRuleValue";

std::uint64_t read_choice(const QComboBox* combo) {
    const auto value = combo->currentData();
    return value.isValid() ? static_cast<std::uint64_t>(value.toLongLong()) : 0;
}

QDateTime utc_date(std::uint64_t mac_seconds) {
    const auto unix_seconds = smart_unix_from_mac(mac_seconds);
    return QDateTime::fromSecsSinceEpoch(unix_seconds.value_or(0), QTimeZone::UTC);
}

} // namespace

SmartRuleRowWidget::SmartRuleRowWidget(const std::vector<PlaylistOption>& playlists,
                                       const TextPair& text, bool removable, QWidget* parent)
    : QFrame(parent), playlists_(playlists), text_(text) {
    setObjectName(QStringLiteral("smartRuleRow"));
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    field_ = new QComboBox(this);
    field_->setObjectName(QStringLiteral("smartRuleField"));
    populate_fields();
    action_ = new QComboBox(this);
    action_->setObjectName(QStringLiteral("smartRuleAction"));
    populate_actions();
    value_ = new QFrame(this);
    value_->setLayout(new QHBoxLayout());
    value_->layout()->setContentsMargins(0, 0, 0, 0);
    range_label_ = nullptr;

    layout->addWidget(field_, 2);
    layout->addWidget(action_, 2);
    layout->addWidget(value_, 2);
    if (removable) {
        auto* remove = new QToolButton(this);
        remove->setObjectName(QStringLiteral("smartRuleRemove"));
        remove->setText(QStringLiteral("\u2212"));
        remove->setToolTip(text_("Regel entfernen", "Remove rule"));
        connect(remove, &QToolButton::clicked, this, [this] {
            if (removed) removed(this);
        });
        layout->addWidget(remove, 0);
    }

    connect(field_, &QComboBox::currentIndexChanged, this, [this] {
        // A different field is a different rule: the old value slots no longer
        // describe it, so they reset (playlistEditor.py:579-583).
        rule_.field_id = static_cast<std::uint32_t>(field_->currentData().toUInt());
        populate_actions();
        rule_.from_value = rule_.to_value = rule_.from_date = rule_.to_date = 0;
        rule_.from_units = rule_.to_units = 0;
        rule_.string_value.clear();
        rebuild();
        if (changed) changed();
    });
    connect(action_, &QComboBox::currentIndexChanged, this, [this] {
        rule_.action_id = static_cast<std::uint32_t>(action_->currentData().toUInt());
        rebuild();
        if (changed) changed();
    });
    rebuild();
}

void SmartRuleRowWidget::populate_fields() {
    const QSignalBlocker block(field_);
    field_->clear();
    auto* model = qobject_cast<QStandardItemModel*>(field_->model());
    for (const auto& info : smart_fields()) {
        field_->addItem(info.label_de.isEmpty() ? info.name : info.label_de,
                        static_cast<uint>(info.id));
        // A field the port cannot evaluate stays visible but not selectable.
        if (!info.authorable && model != nullptr) {
            if (auto* item = model->item(field_->count() - 1)) item->setEnabled(false);
        }
    }
}

void SmartRuleRowWidget::populate_actions() {
    const QSignalBlocker block(action_);
    action_->clear();
    const auto field_id = static_cast<std::uint32_t>(field_->currentData().toUInt());
    for (const auto& action : smart_actions(field_id))
        action_->addItem(action.label_de, static_cast<uint>(action.id));
}
void SmartRuleRowWidget::set_field(std::uint32_t field_id, std::uint32_t action_id,
                                   const SmartRule& rule) {
    rule_ = rule;
    rule_.field_id = field_id;
    rule_.action_id = action_id;
    {
        const QSignalBlocker block(field_);
        const auto index = field_->findData(static_cast<uint>(field_id));
        if (index >= 0) field_->setCurrentIndex(index);
    }
    populate_actions();
    {
        const QSignalBlocker block(action_);
        // An action the port does not know stays selectable instead of being lost.
        if (action_->findData(static_cast<uint>(action_id)) < 0)
            action_->addItem(QStringLiteral("0x") + QString::number(action_id, 16).toUpper(),
                             static_cast<uint>(action_id));
        action_->setCurrentIndex(action_->findData(static_cast<uint>(action_id)));
    }
    rebuild();
}

void SmartRuleRowWidget::set_rule(const SmartRule& rule) {
    set_field(rule.field_id, rule.action_id, rule);
}

void SmartRuleRowWidget::rebuild() {
    // Every value widget is recreated for the current field type; the reference
    // does the same (_clear_value_widgets / _add_value_widget).
    auto* layout = qobject_cast<QHBoxLayout*>(value_->layout());
    while (QLayoutItem* item = layout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    string_ = nullptr;
    from_ = to_ = nullptr;
    date_from_ = date_to_ = nullptr;
    choice_ = nullptr;
    unit_ = nullptr;
    range_label_ = nullptr;

    const auto field_id = static_cast<std::uint32_t>(field_->currentData().toUInt());
    const auto action_id = static_cast<std::uint32_t>(action_->currentData().toUInt());
    const auto* info = smart_field(field_id);
    const auto type = info != nullptr ? info->type : SmartFieldType::unknown;
    const auto add_value = [&](QWidget* widget) {
        widget->setObjectName(QLatin1String(k_value_name));
        layout->addWidget(widget);
    };
    const auto notify = [this] {
        if (changed) changed();
    };

    if (info != nullptr && info->choice) {
        choice_ = new QComboBox(value_);
        if (field_id == 0x28) {
            // The stored playlists are the choices of the playlist field.
            choice_->addItem(text_("(Playlist wählen)", "(choose a playlist)"), 0);
            for (const auto& playlist : playlists_)
                choice_->addItem(playlist.title.isEmpty() ? QString::number(playlist.id)
                                                          : playlist.title,
                                 static_cast<qlonglong>(playlist.id));
        } else {
            for (const auto& value : smart_field_choices(field_id))
                choice_->addItem(value.label, static_cast<qlonglong>(value.value));
        }
        if (const auto index = choice_->findData(static_cast<qlonglong>(rule_.from_value));
            index >= 0)
            choice_->setCurrentIndex(index);
        add_value(choice_);
        connect(choice_, &QComboBox::currentIndexChanged, this, notify);
        return;
    }

    switch (type) {
    case SmartFieldType::string: {
        string_ = new QLineEdit(value_);
        string_->setText(rule_.string_value);
        add_value(string_);
        connect(string_, &QLineEdit::textChanged, this, notify);
        break;
    }
    case SmartFieldType::boolean:
        // No value: the action itself is the answer.
        break;
    case SmartFieldType::date:
        if (smart_action_is_relative_date(action_id)) {
            // "in the last 7 days": a count and a unit instead of a date.
            from_ = new QSpinBox(value_);
            from_->setRange(0, 100000);
            from_->setValue(static_cast<int>(smart_relative_date_count(
                rule_.from_date, rule_.from_value, rule_.from_units)));
            add_value(from_);
            unit_ = new QComboBox(value_);
            for (const auto& unit : smart_date_units())
                unit_->addItem(unit.label_de, static_cast<qlonglong>(unit.seconds));
            if (const auto index = unit_->findData(static_cast<qlonglong>(rule_.from_units));
                index >= 0)
                unit_->setCurrentIndex(index);
            add_value(unit_);
            connect(from_, &QSpinBox::valueChanged, this, notify);
            connect(unit_, &QComboBox::currentIndexChanged, this, notify);
        } else {
            date_from_ = new QDateTimeEdit(value_);
            date_from_->setCalendarPopup(true);
            date_from_->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
            date_from_->setDateTime(utc_date(rule_.from_value));
            add_value(date_from_);
            connect(date_from_, &QDateTimeEdit::dateTimeChanged, this, notify);
            if (smart_action_is_range(action_id)) {
                date_to_ = new QDateTimeEdit(value_);
                date_to_->setCalendarPopup(true);
                date_to_->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
                date_to_->setDateTime(utc_date(rule_.to_value));
                add_value(date_to_);
                connect(date_to_, &QDateTimeEdit::dateTimeChanged, this, notify);
            }
        }
        break;
    case SmartFieldType::binary_and:
    case SmartFieldType::integer:
    case SmartFieldType::playlist:
    case SmartFieldType::unknown: {
        if (type == SmartFieldType::binary_and) {
            choice_ = new QComboBox(value_);
            for (const auto& value : smart_field_choices(field_id))
                choice_->addItem(value.label, static_cast<qlonglong>(value.value));
            if (const auto index = choice_->findData(static_cast<qlonglong>(rule_.from_value));
                index >= 0)
                choice_->setCurrentIndex(index);
            add_value(choice_);
            connect(choice_, &QComboBox::currentIndexChanged, this, notify);
            break;
        }
        from_ = new QSpinBox(value_);
        from_->setRange(0, 1000000000);
        from_->setValue(static_cast<int>(smart_display_number(field_id, rule_.from_value)));
        add_value(from_);
        connect(from_, &QSpinBox::valueChanged, this, notify);
        if (smart_action_is_range(action_id)) {
            range_label_ = new QLabel(text_("bis", "to"), value_);
            range_label_->setObjectName(QLatin1String(k_value_name));
            layout->addWidget(range_label_);
            to_ = new QSpinBox(value_);
            to_->setRange(0, 1000000000);
            to_->setValue(static_cast<int>(smart_display_number(field_id, rule_.to_value)));
            add_value(to_);
            connect(to_, &QSpinBox::valueChanged, this, notify);
        }
        break;
    }
    }
}

SmartRule SmartRuleRowWidget::rule() const {
    // Reads the widgets back into the rule the row started from, so unread keys
    // and untouched slots survive an edit.
    auto rule = rule_;
    rule.field_id = static_cast<std::uint32_t>(field_->currentData().toUInt());
    rule.action_id = static_cast<std::uint32_t>(action_->currentData().toUInt());
    const auto* info = smart_field(rule.field_id);
    const auto type = info != nullptr ? info->type : SmartFieldType::unknown;
    const auto field_id = rule.field_id;

    if (info != nullptr && info->choice) {
        if (choice_ != nullptr) {
            const auto value = read_choice(choice_);
            rule.from_value = value;
            rule.to_value = value;
            rule.from_units = 1;
            rule.to_units = 1;
        }
        return rule;
    }

    switch (type) {
    case SmartFieldType::string:
        rule.string_value = string_ != nullptr ? string_->text() : QString{};
        break;
    case SmartFieldType::boolean:
        break;
    case SmartFieldType::date:
        if (smart_action_is_relative_date(rule.action_id)) {
            const auto count = from_ != nullptr ? from_->value() : 0;
            rule.from_date = -std::abs(count);
            rule.to_date = rule.from_date;
            const auto unit = unit_ != nullptr ? unit_->currentData().toLongLong() : 86400;
            rule.from_units = static_cast<std::uint64_t>(unit);
            rule.to_units = rule.from_units;
            // Both value slots carry the marker the firmware expects.
            rule.from_value = k_spl_date_identifier;
            rule.to_value = k_spl_date_identifier;
        } else {
            if (date_from_ != nullptr) {
                const auto unix_seconds = date_from_->dateTime().toSecsSinceEpoch();
                rule.from_value = smart_mac_start(unix_seconds);
                rule.to_value = smart_mac_end(unix_seconds);
                rule.from_units = 1;
                rule.to_units = 1;
            }
            if (date_to_ != nullptr) {
                rule.to_value = smart_mac_end(date_to_->dateTime().toSecsSinceEpoch());
                rule.to_units = 1;
            }
        }
        break;
    case SmartFieldType::binary_and:
        if (choice_ != nullptr) rule.from_value = read_choice(choice_);
        break;
    case SmartFieldType::integer:
    case SmartFieldType::playlist:
    case SmartFieldType::unknown:
        if (from_ != nullptr) rule.from_value = smart_raw_number(field_id, from_->value());
        if (to_ != nullptr && smart_action_is_range(rule.action_id))
            rule.to_value = smart_raw_number(field_id, to_->value(), true);
        break;
    }
    return rule;
}

QString SmartRuleRowWidget::describe() const { return smart_rule_text(rule()); }



SmartRuleGroupWidget::SmartRuleGroupWidget(const std::vector<PlaylistOption>& playlists,
                                           const TextPair& text, bool root, QWidget* parent)
    : QFrame(parent), playlists_(playlists), text_(text), root_(root) {
    setObjectName(root ? QStringLiteral("smartRulesRoot") : QStringLiteral("smartRuleGroup"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    auto* header = new QHBoxLayout();
    conjunction_ = new QComboBox(this);
    conjunction_->setObjectName(QStringLiteral("smartRuleGroupConjunction"));
    conjunction_->addItem(text_("alle (UND)", "all (AND)"), QStringLiteral("AND"));
    conjunction_->addItem(text_("mindestens eine (ODER)", "any (OR)"), QStringLiteral("OR"));
    header->addWidget(conjunction_, 1);

    auto* add_rule_button = new QPushButton(text_("Regel hinzufügen", "Add rule"), this);
    add_rule_button->setObjectName(QStringLiteral("smartRuleAdd"));
    connect(add_rule_button, &QPushButton::clicked, this, [this] {
        add_rule(SmartRule{});
        notify();
    });
    header->addWidget(add_rule_button);

    auto* add_group_button = new QPushButton(text_("Gruppe hinzufügen", "Add group"), this);
    add_group_button->setObjectName(QStringLiteral("smartRuleAddGroup"));
    connect(add_group_button, &QPushButton::clicked, this, [this] {
        SmartRuleGroup group;
        group.conjunction = QStringLiteral("OR");
        add_group(group);
        notify();
    });
    header->addWidget(add_group_button);

    if (!root_) {
        auto* remove = new QToolButton(this);
        remove->setObjectName(QStringLiteral("smartRuleRemoveGroup"));
        remove->setText(QStringLiteral("\u2212"));
        remove->setToolTip(text_("Gruppe entfernen", "Remove group"));
        connect(remove, &QToolButton::clicked, this, [this] { remove_self(); });
        header->addWidget(remove);
    }
    layout->addLayout(header);

    auto* frame = new QFrame(this);
    frame->setObjectName(QStringLiteral("smartRuleItems"));
    items_ = new QVBoxLayout(frame);
    items_->setContentsMargins(6, 0, 0, 0);
    items_->setSpacing(4);
    layout->addWidget(frame);

    connect(conjunction_, &QComboBox::currentIndexChanged, this, [this] { notify(); });
}

void SmartRuleGroupWidget::notify() {
    if (changed) changed();
}

SmartRuleRowWidget* SmartRuleGroupWidget::add_rule(const SmartRule& rule) {
    auto* row = new SmartRuleRowWidget(playlists_, text_, !root_);
    row->set_rule(rule);
    row->changed = [this] { notify(); };
    row->removed = [this](SmartRuleRowWidget* gone) {
        // The row leaves both the layout and the document order.
        for (auto it = children_.begin(); it != children_.end(); ++it) {
            if (it->row != gone) continue;
            children_.erase(it);
            break;
        }
        gone->setParent(nullptr);
        gone->deleteLater();
        notify();
    };
    items_->addWidget(row);
    children_.push_back(Child{false, row, nullptr});
    notify();
    return row;
}

void SmartRuleGroupWidget::add_group(const SmartRuleGroup& group) {
    auto* widget = new SmartRuleGroupWidget(playlists_, text_, false);
    widget->set_group(group);
    widget->changed = [this] { notify(); };
    widget->removed = [this](SmartRuleGroupWidget* gone) {
        for (auto it = children_.begin(); it != children_.end(); ++it) {
            if (it->group != gone) continue;
            children_.erase(it);
            break;
        }
        gone->setParent(nullptr);
        gone->deleteLater();
        notify();
    };
    items_->addWidget(widget);
    children_.push_back(Child{true, nullptr, widget});
    notify();
}

void SmartRuleGroupWidget::remove_self() {
    // The parent's button asks; the parent removes the child from its order and
    // deletes the widget, so no dangling entry is left behind.
    if (removed) {
        removed(this);
        return;
    }
    setParent(nullptr);
    deleteLater();
}

void SmartRuleGroupWidget::set_group(const SmartRuleGroup& group) {
    // Clears the current children first, so a payload can be loaded repeatedly.
    for (const auto& child : children_) {
        auto* widget = child.is_group ? static_cast<QWidget*>(child.group)
                                      : static_cast<QWidget*>(child.row);
        widget->setParent(nullptr);
        widget->deleteLater();
    }
    children_.clear();
    {
        const QSignalBlocker block(conjunction_);
        conjunction_->setCurrentIndex(conjunction_->findText(
            group.conjunction == QLatin1String("OR") ? text_("mindestens eine (ODER)",
                                                             "any (OR)")
                                                     : text_("alle (UND)", "all (AND)")));
    }
    for (const auto& entry : group.entries) {
        if (entry.is_group && entry.group) {
            add_group(*entry.group);
        } else {
            auto* row = new SmartRuleRowWidget(playlists_, text_, !root_);
            row->set_rule(entry.rule);
            row->changed = [this] { notify(); };
            row->removed = [this](SmartRuleRowWidget* gone) {
                for (auto it = children_.begin(); it != children_.end(); ++it) {
                    if (it->row != gone) continue;
                    children_.erase(it);
                    break;
                }
                gone->setParent(nullptr);
                gone->deleteLater();
                notify();
            };
            items_->addWidget(row);
            children_.push_back(Child{false, row, nullptr});
        }
    }
    notify();
}



SmartRuleGroup SmartRuleGroupWidget::group() const {
    SmartRuleGroup group;
    group.conjunction = conjunction_->currentData().toString();
    if (group.conjunction.isEmpty()) group.conjunction = QStringLiteral("AND");
    for (const auto& child : children_) {
        SmartRuleEntry entry;
        if (child.is_group && child.group != nullptr) {
            entry.is_group = true;
            entry.group = std::make_shared<SmartRuleGroup>(child.group->group());
        } else if (child.row != nullptr) {
            entry.rule = child.row->rule();
        } else {
            continue;
        }
        group.entries.push_back(std::move(entry));
    }
    return group;
}

SmartPlaylistDialog::SmartPlaylistDialog(const std::vector<PlaylistOption>& playlists,
                                         const TextPair& text, QWidget* parent)
    : QDialog(parent), text_(text) {
    setObjectName(QStringLiteral("smartPlaylistDialog"));
    setWindowTitle(text_("Intelligente Playlist", "Smart playlist"));
    resize(820, 560);

    auto* layout = new QVBoxLayout(this);
    title_ = new QLineEdit(this);
    title_->setObjectName(QStringLiteral("smartPlaylistTitle"));
    title_->setPlaceholderText(text_("Name der Playlist", "Playlist name"));
    layout->addWidget(title_);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setObjectName(QStringLiteral("smartRulesScroll"));
    rules_ = new SmartRuleGroupWidget(playlists, text, true, scroll);
    rules_->changed = [this] { refresh_summary(); };
    scroll->setWidget(rules_);
    layout->addWidget(scroll, 1);

    // The limits of playlistEditor.py:1500-1620: value, unit and the sort order.
    auto* options = new QHBoxLayout();
    limit_check_ = new QCheckBox(text_("Begrenzen auf", "Limit to"), this);
    limit_check_->setObjectName(QStringLiteral("smartLimitCheck"));
    limit_value_ = new QSpinBox(this);
    limit_value_->setObjectName(QStringLiteral("smartLimitValue"));
    limit_value_->setRange(1, 1000000);
    limit_value_->setValue(25);
    limit_type_ = new QComboBox(this);
    limit_type_->setObjectName(QStringLiteral("smartLimitType"));
    for (const auto& kind : smart_limit_types())
        limit_type_->addItem(kind.label_de, kind.id);
    limit_sort_ = new QComboBox(this);
    limit_sort_->setObjectName(QStringLiteral("smartLimitSort"));
    for (const auto& sort : smart_limit_sorts())
        limit_sort_->addItem(sort.label_de, static_cast<qlonglong>(sort.id));
    auto* sort_label = new QLabel(text_("sortiert nach", "selected by"), this);
    options->addWidget(limit_check_);
    options->addWidget(limit_value_);
    options->addWidget(limit_type_);
    options->addWidget(sort_label);
    options->addWidget(limit_sort_);
    options->addStretch(1);
    layout->addLayout(options);

    auto* flags = new QHBoxLayout();
    live_update_ = new QCheckBox(text_("Live aktualisieren", "Live updating"), this);
    live_update_->setObjectName(QStringLiteral("smartLiveUpdate"));
    live_update_->setChecked(true);
    checked_only_ = new QCheckBox(text_("Nur markierte Titel", "Checked items only"), this);
    checked_only_->setObjectName(QStringLiteral("smartCheckedOnly"));
    flags->addWidget(live_update_);
    flags->addWidget(checked_only_);
    flags->addStretch(1);
    layout->addLayout(flags);

    summary_ = new QLabel(this);
    summary_->setObjectName(QStringLiteral("smartPlaylistSummary"));
    summary_->setWordWrap(true);
    layout->addWidget(summary_);

    buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons_->setObjectName(QStringLiteral("smartPlaylistButtons"));
    connect(buttons_, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons_);

    const auto refresh = [this] { refresh_summary(); };
    connect(limit_check_, &QCheckBox::toggled, this, refresh);
    connect(limit_value_, &QSpinBox::valueChanged, this, refresh);
    connect(limit_type_, &QComboBox::currentIndexChanged, this, refresh);
    connect(limit_sort_, &QComboBox::currentIndexChanged, this, refresh);
    connect(live_update_, &QCheckBox::toggled, this, refresh);
    connect(checked_only_, &QCheckBox::toggled, this, refresh);
    connect(title_, &QLineEdit::textChanged, this, refresh);
    refresh_summary();
}

void SmartPlaylistDialog::set_extra(const QJsonObject& payload) {
    // Everything the editor does not show survives a save: playlist_id,
    // local_paths, sort_order, local_order and any key a newer writer added.
    extra_ = payload;
    extra_.remove(QStringLiteral("Title"));
    extra_.remove(QStringLiteral("smart_playlist_rules"));
    extra_.remove(QStringLiteral("smart_playlist_data"));
}

void SmartPlaylistDialog::set_payload(const QJsonObject& payload) {
    set_extra(payload);
    title_->setText(payload.value(QStringLiteral("Title")).toString());
    const auto rules = payload.value(QStringLiteral("smart_playlist_rules"));
    rules_->set_group(rules.isObject() ? parse_smart_rules(rules.toObject())
                                       : SmartRuleGroup{});
    const auto data = payload.value(QStringLiteral("smart_playlist_data"));
    const auto prefs =
        parse_smart_preferences(data.isObject() ? data.toObject() : QJsonObject{});
    check_rules_ = prefs.check_rules;
    {
        const QSignalBlocker a(limit_check_), b(limit_value_), c(limit_type_), d(limit_sort_),
            e(live_update_), f(checked_only_);
        limit_check_->setChecked(prefs.check_limits);
        limit_value_->setValue(static_cast<int>(std::max<std::int64_t>(1, prefs.limit_value)));
        if (const auto index = limit_type_->findData(prefs.limit_type); index >= 0)
            limit_type_->setCurrentIndex(index);
        if (const auto index = limit_sort_->findData(static_cast<qlonglong>(prefs.limit_sort));
            index >= 0)
            limit_sort_->setCurrentIndex(index);
        live_update_->setChecked(prefs.live_update);
        checked_only_->setChecked(prefs.match_checked_only);
    }
    refresh_summary();
}

void SmartPlaylistDialog::add_rule(const SmartRule& rule) {
    rules_->add_rule(rule);
    refresh_summary();
}

SmartPreferences SmartPlaylistDialog::preferences() const {
    SmartPreferences prefs;
    prefs.check_limits = limit_check_->isChecked();
    prefs.limit_value = limit_value_->value();
    prefs.limit_type = limit_type_->currentData().toInt();
    prefs.limit_sort = static_cast<std::uint32_t>(limit_sort_->currentData().toLongLong());
    prefs.live_update = live_update_->isChecked();
    prefs.match_checked_only = checked_only_->isChecked();
    prefs.check_rules = check_rules_;
    return prefs;
}

QJsonObject SmartPlaylistDialog::payload() const {
    QJsonObject payload = extra_;
    payload.insert(QStringLiteral("Title"), title_->text().trimmed());
    payload.insert(QStringLiteral("smart_playlist_rules"), smart_rules_json(rules_->group()));
    payload.insert(QStringLiteral("smart_playlist_data"), smart_preferences_json(preferences()));
    // localPlaylists.py:375 creates a regular playlist with sort_order 1.
    if (!payload.contains(QStringLiteral("sort_order")))
        payload.insert(QStringLiteral("sort_order"), 1);
    return payload;
}

void SmartPlaylistDialog::refresh_summary() {
    const auto lines = smart_rules_summary(rules_->group(), preferences());
    summary_->setText(lines.join(QLatin1Char('\n')));
    // A playlist without a title cannot be stored; the reference checks the same.
    if (buttons_ != nullptr)
        if (auto* ok = buttons_->button(QDialogButtonBox::Ok))
            ok->setEnabled(!title_->text().trimmed().isEmpty());
}

} // namespace deintunes::desktop::qt



