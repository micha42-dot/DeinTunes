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
    // A row hugs its content: inside a scroll area that fills the viewport, an
    // expandable row would be stretched to a third of the panel's height.
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    field_ = new QComboBox(this);
    field_->setObjectName(QStringLiteral("smartRuleField"));
    // The dropdowns would otherwise take the width of their widest entry ("Zuletzt
    // gespielt – älteste"), which stretches the whole dialog.
    field_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    field_->setMinimumContentsLength(11);
    populate_fields();
    action_ = new QComboBox(this);
    action_->setObjectName(QStringLiteral("smartRuleAction"));
    action_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    action_->setMinimumContentsLength(9);
    populate_actions();
    value_ = new QFrame(this);
    value_->setLayout(new QHBoxLayout());
    value_->layout()->setContentsMargins(0, 0, 0, 0);
    range_label_ = nullptr;

    layout->addWidget(field_, 2);
    layout->addWidget(action_, 2);
    layout->addWidget(value_, 3);
    // Like the screenshot: each row carries "+" and "−" at BOTH edges.
    // Left pair inserts above/below this row, right pair duplicates iTunes'
    // per-row +/- at the right edge (playlistEditor.py).
    auto* insert_above = new QToolButton(this);
    insert_above->setObjectName(QStringLiteral("smartRuleInsertAbove"));
    insert_above->setText(QStringLiteral("+"));
    insert_above->setToolTip(text_("darüber einfügen", "insert above"));
    insert_above->setAutoRaise(true);
    connect(insert_above, &QToolButton::clicked, this, [this] {
        if (insert_before) insert_before(this);
    });
    layout->addWidget(insert_above, 0);
    auto* insert_below = new QToolButton(this);
    insert_below->setObjectName(QStringLiteral("smartRuleInsertBelow"));
    insert_below->setText(QStringLiteral("+"));
    insert_below->setToolTip(text_("darunter einfügen", "insert below"));
    insert_below->setAutoRaise(true);
    connect(insert_below, &QToolButton::clicked, this, [this] {
        if (added) added(this);
    });
    layout->addWidget(insert_below, 0);
    layout->addWidget(field_, 2);
    layout->addWidget(action_, 2);
    layout->addWidget(value_, 3);
    add_ = new QToolButton(this);
    add_->setText(QStringLiteral("+"));
    add_->setToolTip(text_("hinzufügen", "add"));
    add_->setAutoRaise(true);
    connect(add_, &QToolButton::clicked, this, [this] {
        if (added) added(this);
    });
    layout->addWidget(add_, 0);
    remove_ = new QToolButton(this);
    remove_->setObjectName(QStringLiteral("smartRuleRemove"));
    remove_->setText(QStringLiteral("\u2212"));
    remove_->setToolTip(text_("entfernen", "remove"));
    remove_->setAutoRaise(true);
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
        // The value slot keeps a third of the row; a rule with two number fields
        // must not widen the dialog beyond the pane it lives in.
        widget->setMaximumWidth(140);
        layout->addWidget(widget, 1);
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
    // A nested group hugs its rules; only the root fills the scroll viewport.
    if (!root) setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    // The conjunction box lives in the group's own layout only for nested
    // groups. The root group must not create one at all: the dialog owns the
    // "Entspricht [Alle|Beliebige] ..." box in its head line and pushes it into
    // the group through set_conjunction()/conjunction().
    conjunction_ = nullptr;
    if (!root_) {
        conjunction_ = new QComboBox(this);
        conjunction_->setObjectName(QStringLiteral("smartRuleGroupConjunction"));
        conjunction_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        conjunction_->addItem(text_("Alle", "All"), QStringLiteral("AND"));
        conjunction_->addItem(text_("Beliebige", "Any"), QStringLiteral("OR"));
        connect(conjunction_, &QComboBox::currentIndexChanged, this, [this] { notify(); });
    }

    if (!root_) {
        // iTunes nested group: "Entspricht [allen/einer] der folgenden Regeln:"
        // with small round "+" (rule) and "−" (remove group) at the right edge.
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

        auto* add_rule_button = new QToolButton(this);
        add_rule_button->setObjectName(QStringLiteral("smartRuleAddNested"));
        add_rule_button->setText(QStringLiteral("+"));
        add_rule_button->setToolTip(text_("Regel hinzufügen", "Add rule"));
        add_rule_button->setFixedSize(28, 28);
        connect(add_rule_button, &QToolButton::clicked, this, [this] {
            add_rule(SmartRule{});
            notify();
        });
        header->addWidget(add_rule_button);

        auto* remove = new QToolButton(this);
        remove->setObjectName(QStringLiteral("smartRuleRemoveGroup"));
        remove->setText(QStringLiteral("\u2212"));
        remove->setToolTip(text_("Gruppe entfernen", "Remove group"));
        remove->setFixedSize(28, 28);
        connect(remove, &QToolButton::clicked, this, [this] { remove_self(); });
        header->addWidget(remove);
        layout->addLayout(header);
    }

    auto* frame = new QFrame(this);
    frame->setObjectName(QStringLiteral("smartRuleItems"));
    // Without this the layout spreads the rows over the whole panel: a QBoxLayout
    // without a stretch hands its leftover height to the items, so two rules ended
    // up 90 px apart with empty space above them.
    frame->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    items_ = new QVBoxLayout(frame);
    items_->setContentsMargins(6, 0, 0, 0);
    items_->setSpacing(4);
    layout->addWidget(frame);
    // Keep the entries at the top: without the stretch a QBoxLayout spreads its
    // surplus height over the gaps and the first rule starts halfway down.
    layout->addStretch(1);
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
    row->added = [this](SmartRuleRowWidget* anchor) { insert_rule_after(anchor); };
    row->insert_before = [this](SmartRuleRowWidget* anchor) { insert_rule_before(anchor); };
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

void SmartRuleGroupWidget::insert_rule_after(SmartRuleRowWidget* anchor) {
    // New row with the same wiring as add_rule, then placed right below `anchor`
    // in both the layout and the document order (iTunes' per-row "+").
    auto* row = new SmartRuleRowWidget(playlists_, text_, !root_);
    row->changed = [this] { notify(); };
    row->added = [this](SmartRuleRowWidget* start) { insert_rule_after(start); };
    row->insert_before = [this](SmartRuleRowWidget* anchor) { insert_rule_before(anchor); };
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
    int at = static_cast<int>(children_.size());
    for (std::size_t index = 0; index < children_.size(); ++index) {
        if (children_[index].row != anchor) continue;
        at = static_cast<int>(index) + 1;
        break;
    }
    items_->insertWidget(at, row);
    children_.insert(children_.begin() + at, Child{false, row, nullptr});
    notify();
}

void SmartRuleGroupWidget::insert_rule_before(SmartRuleRowWidget* anchor) {
    // Same wiring as insert_rule_after, then one slot up in both orders.
    auto* row = new SmartRuleRowWidget(playlists_, text_, !root_);
    row->changed = [this] { notify(); };
    row->added = [this](SmartRuleRowWidget* start) { insert_rule_after(start); };
    row->insert_before = [this](SmartRuleRowWidget* before) { insert_rule_before(before); };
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
    int at = static_cast<int>(children_.size());
    for (std::size_t index = 0; index < children_.size(); ++index) {
        if (children_[index].row != anchor) continue;
        at = static_cast<int>(index);
        break;
    }
    items_->insertWidget(at, row);
    children_.insert(children_.begin() + at, Child{false, row, nullptr});
    notify();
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
    // The root group has no box of its own; the dialog pushes its head-line
    // box in through set_conjunction()/conjunction(). Nested groups own one.
    if (conjunction_ != nullptr) {
        const QSignalBlocker block(conjunction_);
        conjunction_->setCurrentIndex(conjunction_->findText(
            group.conjunction == QLatin1String("OR") ? text_("Beliebige", "Any")
                                                     : text_("Alle", "All")));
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
    // Root without a box behaves as AND unless the dialog pushed one in;
    // a nested group always owns its box.
    group.conjunction = conjunction_ != nullptr ? conjunction_->currentData().toString()
                                               : QStringLiteral("AND");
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
                                         const TextPair& text,
                                         QWidget* parent)
    : QDialog(parent), text_(text) {
    setObjectName(QStringLiteral("smartPlaylistDialog"));
    setWindowTitle(text_("Intelligente Playlist", "Smart playlist"));

    // iTunes' dialog is wide enough for field + operator + value + the two row
    // buttons in one line; below that the "+"/"−" get clipped.
    auto* layout = new QVBoxLayout(this);
    setMinimumWidth(600);
    // Single column like iTunes: name, match sentence, criteria, limit, switches.
    auto* name_row = new QHBoxLayout();
    name_row->addWidget(new QLabel(text_("Intelligente Playlist:", "Smart Playlist:"), this));
    title_ = new QLineEdit(this);
    title_->setObjectName(QStringLiteral("smartPlaylistTitle"));
    title_->setPlaceholderText(text_("Name der Playlist", "Playlist name"));
    name_row->addWidget(title_, 1);
    layout->addLayout(name_row);

    // iTunes match sentence: "Entspricht [Alle|Beliebige] der folgenden Kriterien:"
    // directly above the criteria list, with add buttons at its right edge.
    // The combo IS the root group's conjunction: it writes group().conjunction
    // through SmartRuleGroupWidget, like the nested group header does.
    auto* rules_header = new QHBoxLayout();
    auto* match_lead = new QLabel(text_("Entspricht", "Match"), this);
    match_lead->setObjectName(QStringLiteral("smartRulesMatchLabel"));
    rules_header->addWidget(match_lead);
    rules_ = new SmartRuleGroupWidget(playlists, text, true, this);
    rules_->changed = [this] { update_ok(); };
    connect(title_, &QLineEdit::textChanged, this, [this] { update_ok(); });
    // The head line owns the root "Alle/Beliebige" box (object name stays
    // smartRuleGroupConjunction, like the nested group header and the dump).
    auto* match_kind = new QComboBox(this);
    match_kind->setObjectName(QStringLiteral("smartRuleGroupConjunction"));
    match_kind->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    match_kind->addItem(text_("Alle", "All"), QStringLiteral("AND"));
    match_kind->addItem(text_("Beliebige", "Any"), QStringLiteral("OR"));
    rules_->set_conjunction(match_kind);
    connect(match_kind, &QComboBox::currentIndexChanged, this,
            [this] { update_ok(); });
    rules_header->addWidget(match_kind);
    auto* match_tail =
        new QLabel(text_("der folgenden Kriterien:", "of the following criteria:"), this);
    match_tail->setObjectName(QStringLiteral("smartRulesMatchTail"));
    rules_header->addWidget(match_tail);
    rules_header->addStretch(1);
    add_rule_button_ = new QToolButton(this);
    add_rule_button_->setObjectName(QStringLiteral("smartRuleAdd"));
    add_rule_button_->setText(QStringLiteral("+"));
    add_rule_button_->setToolTip(text_("Regel hinzufügen", "Add rule"));
    add_rule_button_->setFixedSize(28, 28);
    connect(add_rule_button_, &QToolButton::clicked, this, [this] {
        rules_->add_rule(SmartRule{});
        update_ok();
    });
    add_group_button_ = new QToolButton(this);
    add_group_button_->setObjectName(QStringLiteral("smartRuleAddGroup"));
    add_group_button_->setText(QStringLiteral("Gruppe"));
    add_group_button_->setToolTip(text_("gruppieren", "group"));
    // Text-Button: Breite aus dem Label ("Gruppe"), kein 28px-Quadrat.
    connect(add_group_button_, &QToolButton::clicked, this, [this] {
        SmartRuleGroup group;
        group.conjunction = QStringLiteral("OR");
        rules_->add_group(group);
    });
    rules_header->addWidget(add_rule_button_);
    rules_header->addWidget(add_group_button_);
    layout->addLayout(rules_header);
    auto* scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("smartRulesScroll"));
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(rules_);

    // The head line already says what the conjunction means, so the extra
    // criteria row with its invented "Einschränkung" label goes away. The
    // reference's "Regeln anwenden" is the live-update switch below.

    layout->addWidget(scroll, 1);
    auto* rail_layout = new QVBoxLayout();

    // Exactly like the screenshot: "Objekte begrenzen:" owns its row, then
    // "[25] [Objekte]" in the next row, then "ausgewählt nach [..]".
    limit_check_ = new QCheckBox(text_("Objekte begrenzen:", "Limit to:"), this);
    limit_check_->setObjectName(QStringLiteral("smartLimitCheck"));
    rail_layout->addWidget(limit_check_);
    limit_value_ = new QSpinBox(this);
    limit_value_->setObjectName(QStringLiteral("smartLimitValue"));
    limit_value_->setRange(1, 1000000);
    limit_value_->setValue(25);
    limit_type_ = new QComboBox(this);
    limit_type_->setObjectName(QStringLiteral("smartLimitType"));
    for (const auto& kind : smart_limit_types())
        limit_type_->addItem(kind.label_de, kind.id);
    auto* limit_row = new QHBoxLayout();
    limit_value_->setFixedWidth(72);
    limit_row->addWidget(limit_value_);
    limit_row->addWidget(limit_type_, 1);
    rail_layout->addLayout(limit_row);

    limit_sort_ = new QComboBox(this);
    limit_sort_->setObjectName(QStringLiteral("smartLimitSort"));
    limit_sort_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    limit_sort_->setMinimumContentsLength(20);
    for (const auto& sort : smart_limit_sorts())
        limit_sort_->addItem(sort.label_de, static_cast<qlonglong>(sort.id));
    // iTunes keeps "ausgewählt nach" and its menu on one line, right under the
    // value/unit row.
    auto* sort_row = new QHBoxLayout();
    sort_row->addWidget(new QLabel(text_("ausgewählt nach", "selected by"), this));
    sort_row->addWidget(limit_sort_, 1);
    rail_layout->addLayout(sort_row);

    // The flags of the reference's options panel. "Nur markierte Objekte
    // einschränken" belongs to the limit it restricts, so it sits right under it.
    live_update_ = new QCheckBox(text_("Live", "Live"), this);
    live_update_->setObjectName(QStringLiteral("smartLiveUpdate"));
    live_update_->setChecked(true);
    rail_layout->addWidget(live_update_);
    checked_only_ = new QCheckBox(text_("Nur markierte Objekte einbeziehen",
                                        "Match only checked items"), this);
    checked_only_->setObjectName(QStringLiteral("smartCheckedOnly"));
    rail_layout->addWidget(checked_only_);

    rail_layout->addStretch(1);
    layout->addLayout(rail_layout);
    // No "?" (the old Help explained invented switches); iTunes has OK/Cancel.
    buttons_ = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons_->setObjectName(QStringLiteral("smartPlaylistButtons"));
    buttons_->button(QDialogButtonBox::Ok)->setText(text_("OK", "OK"));
    buttons_->button(QDialogButtonBox::Cancel)->setText(text_("Abbrechen", "Cancel"));
    connect(buttons_, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons_);

    // A playlist without a title cannot be stored; the reference checks the same.
    connect(limit_check_, &QCheckBox::toggled, this, [this] { sync_limit_state(); });
    connect(checked_only_, &QCheckBox::toggled, this, [this] { sync_limit_state(); });
    sync_limit_state();
    update_ok();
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
    sync_limit_state();
    update_ok();
}

void SmartPlaylistDialog::update_ok() {
    // A playlist without a title cannot be stored; the reference checks the same.
    if (buttons_ != nullptr)
        if (auto* ok = buttons_->button(QDialogButtonBox::Ok))
            ok->setEnabled(!title_->text().trimmed().isEmpty());
}

void SmartPlaylistDialog::add_rule(const SmartRule& rule) {
    rules_->add_rule(rule);
    update_ok();
}

SmartPreferences SmartPlaylistDialog::preferences() const {
    SmartPreferences prefs;
    prefs.check_limits = limit_check_->isChecked();
    prefs.limit_value = limit_value_->value();
    prefs.limit_type = limit_type_->currentData().toInt();
    prefs.limit_sort = static_cast<std::uint32_t>(limit_sort_->currentData().toLongLong());
    prefs.live_update = live_update_->isChecked();
    prefs.match_checked_only = checked_only_->isChecked();
    // check_rules is not edited here (iTunes has no such switch either); the
    // stored value survives through extra_/set_payload.
    prefs.check_rules = true;
    return prefs;
}

QJsonObject SmartPlaylistDialog::payload() const {
    QJsonObject payload = extra_;
    payload.insert(QStringLiteral("Title"), title_->text().trimmed());
    payload.insert(QStringLiteral("smart_playlist_rules"), smart_rules_json(rules_->group()));
    payload.insert(QStringLiteral("smart_playlist_data"), smart_preferences_json(preferences()));
    // No display order in iTunes; sort_order stays 1 ("Manuell") like a stored
    // regular playlist (localPlaylists.py:375).
    payload.insert(QStringLiteral("sort_order"),
                   payload.value(QStringLiteral("sort_order")).toInt(1));
    return payload;
}

} // namespace deintunes::desktop::qt



