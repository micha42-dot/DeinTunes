// SPDX-License-Identifier: MIT
#include "playlist_rules_dialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTimeZone>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cstddef>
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
    // The classic dialog carries "+" and "−" on every criterion row (the
    // examples of the requested layout show both): "+" inserts the next
    // criterion right beneath this row, "−" removes this one. The group hides
    // "−" while this row is the last one of its conjunction, so no empty rule
    // set selects every track.
    add_ = new QToolButton(this);
    add_->setObjectName(QStringLiteral("smartRuleAddRow"));
    add_->setText(QStringLiteral("+"));
    add_->setToolTip(text_("Kriterium darunter einfügen", "Insert criterion below"));
    connect(add_, &QToolButton::clicked, this, [this] {
        if (add_after) add_after(this);
    });
    layout->addWidget(add_, 0);
    remove_ = new QToolButton(this);
    remove_->setObjectName(QStringLiteral("smartRuleRemove"));
    remove_->setText(QStringLiteral("\u2212"));
    remove_->setToolTip(text_("Regel entfernen", "Remove rule"));
    remove_->setVisible(removable);
    connect(remove_, &QToolButton::clicked, this, [this] {
        if (removed) removed(this);
    });
    layout->addWidget(remove_, 0);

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

void SmartRuleRowWidget::set_removable(bool removable) {
    if (remove_ != nullptr) remove_->setVisible(removable);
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

    // The conjunction box always exists; the dialog moves the root one into its
    // "Einschränkung … für die folgenden Kriterien:" line (the examples show
    // exactly that arrangement), so the root group needs no header of its own.
    conjunction_ = new QComboBox(this);
    conjunction_->setObjectName(QStringLiteral("smartRuleGroupConjunction"));
    conjunction_->addItem(text_("alle (UND)", "all (AND)"), QStringLiteral("AND"));
    conjunction_->addItem(text_("mindestens eine (ODER)", "any (OR)"), QStringLiteral("OR"));
    connect(conjunction_, &QComboBox::currentIndexChanged, this, [this] { notify(); });

    if (!root_) {
        // playlistEditor.py:1267-1284: "Entspricht [allen/einer] der folgenden
        // Regeln:" labels the conjunction of a nested group.
        auto* header = new QHBoxLayout();
        auto* conjunction_lead = new QLabel(text_("Entspricht", "Match"), this);
        conjunction_lead->setObjectName(QStringLiteral("smartRuleGroupLead"));
        header->addWidget(conjunction_lead);
        header->addWidget(conjunction_);
        auto* conjunction_trail =
            new QLabel(text_("der folgenden Regeln:", "of the following rules:"), this);
        conjunction_trail->setObjectName(QStringLiteral("smartRuleGroupTrail"));
        header->addWidget(conjunction_trail);
        header->addStretch(1);

        // A nested group owns its "add" control; the root's live in the dialog
        // footer next to the list, so the list itself stays uncluttered.
        auto* add_rule_button = new QPushButton(text_("Regel hinzufügen", "Add rule"), this);
        add_rule_button->setObjectName(QStringLiteral("smartRuleAddNested"));
        connect(add_rule_button, &QPushButton::clicked, this, [this] {
            add_rule(SmartRule{});
            notify();
        });
        header->addWidget(add_rule_button);

        auto* remove = new QToolButton(this);
        remove->setObjectName(QStringLiteral("smartRuleRemoveGroup"));
        remove->setText(QStringLiteral("\u2212"));
        remove->setToolTip(text_("Gruppe entfernen", "Remove group"));
        connect(remove, &QToolButton::clicked, this, [this] { remove_self(); });
        header->addWidget(remove);
        layout->addLayout(header);
    }

    auto* frame = new QFrame(this);
    frame->setObjectName(QStringLiteral("smartRuleItems"));
    items_ = new QVBoxLayout(frame);
    items_->setContentsMargins(6, 0, 0, 0);
    items_->setSpacing(4);
    layout->addWidget(frame);

    connect(conjunction_, &QComboBox::currentIndexChanged, this, [this] { notify(); });
}

void SmartRuleGroupWidget::notify() {
    // A group keeps at least one row: an empty rule set would select every
    // track. Every row shows its "−" while another entry stays beside it.
    const bool removable = children_.size() > 1;
    for (const auto& child : children_)
        if (!child.is_group && child.row != nullptr) child.row->set_removable(removable);
    if (changed) changed();
}

SmartRuleRowWidget* SmartRuleGroupWidget::add_rule(const SmartRule& rule) {
    auto* row = new SmartRuleRowWidget(playlists_, text_, !root_);
    row->set_rule(rule);
    row->changed = [this] { notify(); };
    row->add_after = [this](SmartRuleRowWidget* anchor) { add_rule_after(anchor); };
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

SmartRuleRowWidget* SmartRuleGroupWidget::add_rule_after(SmartRuleRowWidget* anchor,
                                                         const SmartRule& rule) {
    // The "+" of a row inserts the next criterion right beneath that row, so a
    // long conjunction reads in the order the user wrote it. The widget order
    // and children_ order are identical, so the anchor's index is both.
    std::size_t index = children_.size();
    bool found = false;
    for (std::size_t i = 0; i < children_.size(); ++i)
        if (children_[i].row == anchor) {
            index = i;
            found = true;
            break;
        }
    if (!found) return add_rule(rule);
    auto* row = new SmartRuleRowWidget(playlists_, text_, !root_);
    row->set_rule(rule);
    row->changed = [this] { notify(); };
    row->add_after = [this](SmartRuleRowWidget* from) { add_rule_after(from); };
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
    items_->insertWidget(static_cast<int>(index + 1), row);
    children_.insert(children_.begin() + static_cast<std::ptrdiff_t>(index + 1),
                     Child{false, row, nullptr});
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
            row->add_after = [this](SmartRuleRowWidget* from) { add_rule_after(from); };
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
    resize(720, 500);

    auto* layout = new QVBoxLayout(this);

    // The classic form of the requested examples labels every field; a bare
    // line edit left the user guessing what it was for.
    auto* name_row = new QHBoxLayout();
    name_row->addWidget(new QLabel(text_("Name:", "Name:"), this));
    title_ = new QLineEdit(this);
    title_->setObjectName(QStringLiteral("smartPlaylistTitle"));
    title_->setPlaceholderText(text_("Name der Playlist", "Playlist name"));
    name_row->addWidget(title_, 1);
    layout->addLayout(name_row);

    // The examples of the requested layout read
    // [Einschränkung ☑] [alle (UND) ▾]  für die folgenden Kriterien:
    // so the root conjunction lives in this line, not in a header of its own.
    // "Einschränkung" (playlistEditor.py:1413 "Regeln anwenden") switches the
    // criteria on and off.
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setObjectName(QStringLiteral("smartRulesScroll"));
    rules_ = new SmartRuleGroupWidget(playlists, text, true, scroll);
    rules_->changed = [this] { refresh_summary(); };
    scroll->setWidget(rules_);

    auto* criteria_row = new QHBoxLayout();
    rules_check_ = new QCheckBox(text_("Einschränkung", "Restriction"), this);
    rules_check_->setObjectName(QStringLiteral("smartRulesEnabled"));
    rules_check_->setChecked(true);
    criteria_row->addWidget(rules_check_);
    criteria_row->addWidget(rules_->conjunction());
    criteria_row->addWidget(
        new QLabel(text_("für die folgenden Kriterien:", "for the following criteria:"), this));
    criteria_row->addStretch(1);
    layout->addLayout(criteria_row);
    layout->addWidget(scroll, 1);

    // The "add" controls sit beneath the criteria list, so the list itself only
    // shows criteria. "Regel hinzufügen" appends to the root conjunction, the
    // group button nests an OR group the way the reference offers it.
    auto* rule_actions = new QHBoxLayout();
    add_rule_button_ = new QPushButton(text_("Regel hinzufügen", "Add rule"), this);
    add_rule_button_->setObjectName(QStringLiteral("smartRuleAdd"));
    connect(add_rule_button_, &QPushButton::clicked, this, [this] {
        rules_->add_rule(SmartRule{});
        refresh_summary();
    });
    add_group_button_ = new QPushButton(text_("Gruppe hinzufügen", "Add group"), this);
    add_group_button_->setObjectName(QStringLiteral("smartRuleAddGroup"));
    connect(add_group_button_, &QPushButton::clicked, this, [this] {
        SmartRuleGroup group;
        group.conjunction = QStringLiteral("OR");
        rules_->add_group(group);
        refresh_summary();
    });
    rule_actions->addWidget(add_rule_button_);
    rule_actions->addWidget(add_group_button_);
    rule_actions->addStretch(1);
    layout->addLayout(rule_actions);

    // The limits of playlistEditor.py:1362-1410: "Manuell", the value, the unit
    // and the sort order in one row, like the examples show it.
    auto* options = new QHBoxLayout();
    limit_check_ = new QCheckBox(text_("Manuell", "Manually"), this);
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

    // The flags stack vertically like the examples show them: "Nur markierte
    // Objekte einschränken" above "Automatisch aktualisieren". Side by side the
    // two long labels read as one run-on line.
    auto* flags = new QVBoxLayout();
    checked_only_ =
        new QCheckBox(text_("Nur markierte Objekte einschränken", "Limit to checked items"), this);
    checked_only_->setObjectName(QStringLiteral("smartCheckedOnly"));
    live_update_ = new QCheckBox(text_("Automatisch aktualisieren", "Auto-refresh"), this);
    live_update_->setObjectName(QStringLiteral("smartLiveUpdate"));
    live_update_->setChecked(true);
    flags->addWidget(checked_only_);
    flags->addWidget(live_update_);
    layout->addLayout(flags);

    summary_ = new QLabel(this);
    summary_->setObjectName(QStringLiteral("smartPlaylistSummary"));
    summary_->setWordWrap(true);
    layout->addWidget(summary_);

    // The "?" of the examples explains the dialog instead of staying dead.
    buttons_ = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Help, this);
    buttons_->setObjectName(QStringLiteral("smartPlaylistButtons"));
    connect(buttons_, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons_, &QDialogButtonBox::helpRequested, this, [this] {
        QMessageBox::information(
            this, text_("Intelligente Playlist", "Smart playlist"),
            text_("Die Regeln schränken die Titel ein: \u201eEntspricht alle (UND)\u201c verlangt "
                  "jede Regel, \u201emindestens eine (ODER)\u201c eine beliebige. \u201eManuell\u201c "
                  "begrenzt die Trefferzahl und wählt aus, wie sortiert wird. "
                  "\u201eEinschränkung\u201c schaltet die Regeln aus, ohne die Mitgliedschaft zu "
                  "ändern.",
                  "The rules restrict the tracks: \"Match all (AND)\" requires every rule, "
                  "\"any (OR)\" at least one. \"Manually\" limits the number of matches and "
                  "picks how they are sorted. \"Restriction\" switches the rules off without "
                  "changing the membership."));
    });
    layout->addWidget(buttons_);

    const auto refresh = [this] { refresh_summary(); };
    // "Einschränkung" off: the criteria stay visible but stop accepting edits, so
    // the dialog cannot look as if the rules were still in effect.
    connect(rules_check_, &QCheckBox::toggled, this, [this, refresh](bool) {
        sync_rules_state();
        refresh();
    });
    connect(limit_check_, &QCheckBox::toggled, this, [this, refresh] {
        sync_limit_state();
        refresh();
    });
    connect(limit_value_, &QSpinBox::valueChanged, this, refresh);
    connect(limit_type_, &QComboBox::currentIndexChanged, this, refresh);
    connect(limit_sort_, &QComboBox::currentIndexChanged, this, refresh);
    connect(live_update_, &QCheckBox::toggled, this, refresh);
    connect(checked_only_, &QCheckBox::toggled, this, [this, refresh] {
        sync_limit_state();
        refresh();
    });
    connect(title_, &QLineEdit::textChanged, this, refresh);
    sync_rules_state();
    sync_limit_state();
    refresh_summary();
}

void SmartPlaylistDialog::sync_rules_state() {
    // "Einschränkung" owns the criteria block: switching it off keeps the rules
    // visible (the membership stays) but stops every edit, so the dialog never
    // looks as if a disabled rule set were in effect.
    const bool on = rules_check_->isChecked();
    rules_->setEnabled(on);
    if (add_rule_button_ != nullptr) add_rule_button_->setEnabled(on);
    if (add_group_button_ != nullptr) add_group_button_->setEnabled(on);
}

void SmartPlaylistDialog::sync_limit_state() {
    // playlistEditor.py:1369 _on_limit_toggled: the value and the unit only mean
    // something while "Manuell" is on. "Nur markierte Objekte einschränken"
    // belongs to the same block, but stays usable when it is already active.
    const bool limited = limit_check_->isChecked();
    limit_value_->setEnabled(limited);
    limit_type_->setEnabled(limited);
    checked_only_->setEnabled(limited || checked_only_->isChecked());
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
    {
        const QSignalBlocker a(limit_check_), b(limit_value_), c(limit_type_), d(limit_sort_),
            e(live_update_), f(checked_only_), g(rules_check_);
        rules_check_->setChecked(prefs.check_rules);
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
    sync_rules_state();
    sync_limit_state();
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
    prefs.check_rules = rules_check_->isChecked();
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
    auto lines = smart_rules_summary(rules_->group(), preferences());
    // "Einschränkung" off: the rules do not restrict the playlist at all; the
    // summary must say so, or it would suggest a filter that does not apply.
    if (rules_check_ != nullptr && !rules_check_->isChecked())
        lines << text_("Regeln sind aus — die Mitgliedschaft bleibt unverändert.",
                       "Rules are off - the membership stays unchanged.");
    summary_->setText(lines.join(QLatin1Char('\n')));
    // A playlist without a title cannot be stored; the reference checks the same.
    if (buttons_ != nullptr)
        if (auto* ok = buttons_->button(QDialogButtonBox::Ok))
            ok->setEnabled(!title_->text().trimmed().isEmpty());
}

} // namespace deintunes::desktop::qt



