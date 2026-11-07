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
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cstddef>
#include <cstdlib>

namespace deintunes::desktop::qt {
namespace {

// Calm dialog buttons: no focus rectangle, readable minimum size.
inline QPushButton* make_dialog_button(const QString& text, QWidget* parent, const char* name) {
    auto* button = new QPushButton(text, parent);
    button->setObjectName(QString::fromLatin1(name));
    button->setFocusPolicy(Qt::NoFocus);
    button->setMinimumHeight(32);
    button->setMinimumWidth(96);
    button->setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::Fixed);
    return button;
}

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
    field_->setMinimumContentsLength(14);
    populate_fields();
    action_ = new QComboBox(this);
    action_->setObjectName(QStringLiteral("smartRuleAction"));
    action_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    action_->setMinimumContentsLength(11);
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

    // The conjunction box always exists; the dialog moves the root one into its
    // "Einschränkung … für die folgenden Kriterien:" line (the examples show
    // exactly that arrangement), so the root group needs no header of its own.
    conjunction_ = new QComboBox(this);
    conjunction_->setObjectName(QStringLiteral("smartRuleGroupConjunction"));
    conjunction_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    conjunction_->setMinimumContentsLength(16);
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
        auto* add_rule_button = make_dialog_button(text_("Regel hinzufügen", "Add rule"), this, "smartRuleAddNested");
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
                                         const TextPair& text, PreviewLookup preview,
                                         QWidget* parent)
    : QDialog(parent), text_(text), preview_lookup_(std::move(preview)) {
    setObjectName(QStringLiteral("smartPlaylistDialog"));
    setWindowTitle(text_("Intelligente Playlist", "Smart playlist"));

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

    // Two columns like the reference (playlistEditor.py:1229-1457): the criteria on
    // the left where they are edited, the switches and the limits in an "Optionen"
    // rail on the right. One long stack read like a form, not like an editor.
    auto* body = new QHBoxLayout();
    auto* rules_column = new QVBoxLayout();
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    // The content's own width hint must not decide the dialog's width; the panel
    // keeps the width the two-column body gives it.
    scroll->setSizeAdjustPolicy(QAbstractScrollArea::AdjustIgnored);
    // A rule row carries two menus and a value field; the scroll area must not turn
    // that into the dialog's minimum width (it opened 1200 px wide otherwise).
    scroll->setMinimumSize(360, 160);
    scroll->setObjectName(QStringLiteral("smartRulesScroll"));
    rules_ = new SmartRuleGroupWidget(playlists, text, true, scroll);
    rules_->changed = [this] {
        refresh_summary();
        schedule_preview();
    };
    scroll->setWidget(rules_);

    // "Regeln" carries its own toolbar with both "add" buttons, the way the
    // reference puts them beside the panel title instead of beneath the list.
    auto* rules_header = new QHBoxLayout();
    auto* rules_title = new QLabel(text_("Regeln", "Rules"), this);
    rules_title->setObjectName(QStringLiteral("smartRulesSection"));
    rules_header->addWidget(rules_title);
    rules_header->addStretch(1);
    add_rule_button_ = make_dialog_button(text_("Regel hinzufügen", "Add rule"), this, "smartRuleAdd");
    connect(add_rule_button_, &QPushButton::clicked, this, [this] {
        rules_->add_rule(SmartRule{});
        refresh_summary();
        schedule_preview();
    });
    add_group_button_ = make_dialog_button(text_("Gruppe hinzufügen", "Add group"), this, "smartRuleAddGroup");
    connect(add_group_button_, &QPushButton::clicked, this, [this] {
        SmartRuleGroup group;
        group.conjunction = QStringLiteral("OR");
        rules_->add_group(group);
        refresh_summary();
        schedule_preview();
    });
    rules_header->addWidget(add_rule_button_);
    rules_header->addWidget(add_group_button_);
    rules_column->addLayout(rules_header);

    // The examples of the requested layout read
    // [Einschränkung ☑] [alle (UND) ▾]  für die folgenden Kriterien:
    // so the root conjunction lives in this line, not in a header of its own.
    // "Einschränkung" (playlistEditor.py:1413 "Regeln anwenden") switches the
    // criteria on and off.
    auto* criteria_row = new QHBoxLayout();
    rules_check_ = new QCheckBox(text_("Einschränkung", "Restriction"), this);
    rules_check_->setObjectName(QStringLiteral("smartRulesEnabled"));
    rules_check_->setChecked(true);
    criteria_row->addWidget(rules_check_);
    criteria_row->addWidget(rules_->conjunction());
    criteria_row->addWidget(
        new QLabel(text_("folgende Kriterien:", "the following criteria:"), this));
    criteria_row->addStretch(1);
    rules_column->addLayout(criteria_row);

    // Column captions over the rows: "Titel · enthält · Rock" reads as a sentence
    // once the three fields are named.
    auto* column_row = new QHBoxLayout();
    column_row->setContentsMargins(0, 0, 0, 0);
    for (const auto& caption : {text_("Feld", "Field"), text_("Bedingung", "Condition"),
                                text_("Wert", "Value")}) {
        auto* label = new QLabel(caption, this);
        label->setObjectName(QStringLiteral("smartRuleColumn"));
        column_row->addWidget(label, 2);
    }
    // The two tool buttons of a row ("+" and "−") keep the captions above the combos.
    column_row->addSpacing(56);
    rules_column->addLayout(column_row);
    rules_column->addWidget(scroll, 1);

    // What the rules read as, and what they currently select. The sentences answer
    // "have I built the rule I meant?", the preview answers "does it find anything?".
    summary_ = new QLabel(this);
    summary_->setObjectName(QStringLiteral("smartPlaylistSummary"));
    summary_->setWordWrap(true);
    rules_column->addWidget(summary_);
    preview_ = new QLabel(this);
    preview_->setObjectName(QStringLiteral("smartPlaylistPreview"));
    preview_->setWordWrap(true);
    rules_column->addWidget(preview_);
    body->addLayout(rules_column, 1);

    // ── "Optionen" rail (playlistEditor.py:1358-1453) ─────────────────────────
    auto* rail = new QFrame(this);
    rail->setObjectName(QStringLiteral("smartOptionsRail"));
    auto* rail_layout = new QVBoxLayout(rail);
    auto* options_title = new QLabel(text_("Optionen", "Options"), rail);
    options_title->setObjectName(QStringLiteral("smartOptionsSection"));
    rail_layout->addWidget(options_title);

    limit_check_ = new QCheckBox(text_("Manuell:", "Manually:"), rail);
    limit_check_->setObjectName(QStringLiteral("smartLimitCheck"));
    limit_value_ = new QSpinBox(rail);
    limit_value_->setObjectName(QStringLiteral("smartLimitValue"));
    limit_value_->setRange(1, 1000000);
    limit_value_->setValue(25);
    limit_type_ = new QComboBox(rail);
    limit_type_->setObjectName(QStringLiteral("smartLimitType"));
    for (const auto& kind : smart_limit_types())
        limit_type_->addItem(kind.label_de, kind.id);
    auto* limit_row = new QHBoxLayout();
    limit_row->addWidget(limit_check_);
    limit_value_->setFixedWidth(72);
    limit_row->addWidget(limit_value_);
    limit_row->addWidget(limit_type_, 1);
    rail_layout->addLayout(limit_row);

    limit_sort_ = new QComboBox(rail);
    limit_sort_->setObjectName(QStringLiteral("smartLimitSort"));
    limit_sort_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    limit_sort_->setMinimumContentsLength(20);
    for (const auto& sort : smart_limit_sorts())
        limit_sort_->addItem(sort.label_de, static_cast<qlonglong>(sort.id));
    // The captions sit above their menus: in a 320 px rail a caption beside a combo
    // is the first thing that gets cut.
    rail_layout->addWidget(new QLabel(text_("Auswahl nach", "Selected by"), rail));
    rail_layout->addWidget(limit_sort_);

    // The flags of the reference's options panel. "Nur markierte Objekte
    // einschränken" belongs to the limit it restricts, so it sits right under it.
    live_update_ = new QCheckBox(text_("Automatisch aktualisieren", "Auto-refresh"), rail);
    live_update_->setObjectName(QStringLiteral("smartLiveUpdate"));
    live_update_->setChecked(true);
    rail_layout->addWidget(live_update_);
    checked_only_ = new QCheckBox(text_("Nur markierte Titel", "Checked items only"), rail);
    checked_only_->setObjectName(QStringLiteral("smartCheckedOnly"));
    rail_layout->addWidget(checked_only_);

    display_sort_ = new QComboBox(rail);
    display_sort_->setObjectName(QStringLiteral("smartSortOrder"));
    display_sort_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    display_sort_->setMinimumContentsLength(16);
    for (const auto& order : smart_sort_orders())
        display_sort_->addItem(order.label_de, order.id);
    rail_layout->addWidget(new QLabel(text_("Anzeigereihenfolge", "Display order"), rail));
    rail_layout->addWidget(display_sort_);
    rail_layout->addStretch(1);
    rail->setMinimumWidth(352);
    rail->setMaximumWidth(440);
    body->addWidget(rail);
    layout->addLayout(body, 1);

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

    // The preview follows every edit, but only after a short pause: a value field
    // that evaluates the whole library on each keystroke would stutter.
    preview_timer_ = new QTimer(this);
    preview_timer_->setSingleShot(true);
    preview_timer_->setInterval(200);
    connect(preview_timer_, &QTimer::timeout, this, [this] { refresh_preview(); });

    const auto refresh = [this] {
        refresh_summary();
        schedule_preview();
    };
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
    connect(display_sort_, &QComboBox::currentIndexChanged, this, refresh);
    connect(live_update_, &QCheckBox::toggled, this, refresh);
    connect(checked_only_, &QCheckBox::toggled, this, [this, refresh] {
        sync_limit_state();
        refresh();
    });
    connect(title_, &QLineEdit::textChanged, this, refresh);
    sync_rules_state();
    sync_limit_state();
    refresh_summary();
    refresh_preview();
    // The size is set once the layout exists: a resize before the first layout pass
    // was overridden by it, so the dialog opened 1200 px wide. 1060 is the width the
    // two columns really need (a rule row plus the options rail).
    resize(1060, 580);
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
    {
        const QSignalBlocker block(display_sort_);
        if (const auto index = display_sort_->findData(
                payload.value(QStringLiteral("sort_order")).toInt(1));
            index >= 0)
            display_sort_->setCurrentIndex(index);
    }
    sync_rules_state();
    sync_limit_state();
    refresh_summary();
    refresh_preview();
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
    // "Anzeigereihenfolge" (playlistEditor.py:1432): the choice is the payload's
    // sort_order; localPlaylists.py:375 starts a regular playlist at 1 ("Manuell").
    const auto sort_order = display_sort_ != nullptr
                                ? display_sort_->currentData().toInt()
                                : payload.value(QStringLiteral("sort_order")).toInt(1);
    payload.insert(QStringLiteral("sort_order"), sort_order);
    return payload;
}

void SmartPlaylistDialog::schedule_preview() {
    if (preview_timer_ != nullptr) preview_timer_->start();
}

void SmartPlaylistDialog::refresh_preview() {
    if (preview_ == nullptr) return;
    if (!preview_lookup_) {
        // A caller without an index (the tests, the headless tools) has nothing to
        // evaluate: the line stays silent instead of claiming an empty selection.
        preview_->clear();
        preview_->setVisible(false);
        return;
    }
    preview_->setVisible(true);
    const auto result = preview_lookup_(payload());
    if (!result.available) {
        preview_->setText(text_("Vorschau: kein PC-Index geöffnet — die Auswahl entsteht beim "
                                "Speichern.",
                                "Preview: no PC index open - the selection is computed on save."));
        return;
    }
    if (!result.error.isEmpty()) {
        preview_->setText(text_("Vorschau nicht möglich: ", "Preview not possible: ") +
                          result.error);
        return;
    }
    auto line = text_("%1 von %2 Titeln", "%1 of %2 tracks");
    auto text_line = line.arg(result.matches).arg(result.total);
    if (!result.titles.isEmpty()) {
        auto listing = result.titles.join(QStringLiteral(" · "));
        if (result.matches > result.titles.size())
            listing += text_(" und weitere", " and more");
        text_line += QStringLiteral(" — ") + listing;
    }
    preview_->setText(text_("Vorschau: ", "Preview: ") + text_line);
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



