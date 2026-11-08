// SPDX-License-Identifier: MIT
// The smart playlist editor: one row per rule, ALL/ANY groups, the limits and
// the title. Reference: gui/widgets/playlistEditor.py:440-956 (SmartRuleRow),
// :962-1158 (SmartRuleGroup) and :1160-1719 (SmartPlaylistEditor).
//
// The data side lives in smart_rules.hpp; this unit only builds and reads
// widgets. There is no Q_OBJECT — the project compiles without a moc pass, so
// every change is wired through a std::function callback.
#pragma once
#include "smart_rules.hpp"
#include <QDialog>
#include <QFrame>
#include <QJsonObject>
#include <QString>
#include <cstdint>
#include <functional>
#include <vector>

class QCheckBox;
class QComboBox;
class QDateTimeEdit;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QToolButton;
class QVBoxLayout;

namespace deintunes::desktop::qt {

// The window's text() helper, so the editor speaks the language of the window.
using TextPair = std::function<QString(const char* german, const char* english)>;

struct PlaylistOption {
    std::int64_t id = 0;
    QString title;
};

// One editable rule: field, action and the value widget that fits the field
// type. A field the port cannot evaluate is offered disabled, so an existing
// device rule stays visible without becoming authorable.
class SmartRuleRowWidget final : public QFrame {
public:
    SmartRuleRowWidget(const std::vector<PlaylistOption>& playlists, const TextPair& text,
                       bool removable, QWidget* parent = nullptr);
    void set_rule(const SmartRule& rule);
    SmartRule rule() const;
    // The group hides the row's remove button while this row is its only one:
    // an empty rule set would select every track (the classic dialog shows a
    // "−" on every criterion row, but never lets the last one disappear).
    void set_removable(bool removable);
    std::function<void()> changed;
    std::function<void(SmartRuleRowWidget*)> removed;
    // iTunes puts "+" and "−" on every criterion row: "+" inserts a rule right
    // below this one, "−" removes this row. The group owns the document order.
    // The screenshot shows a second "+" pair at the row's left edge: that one
    // inserts directly above/below without touching the right pair.
    std::function<void(SmartRuleRowWidget*)> added;
    std::function<void(SmartRuleRowWidget*)> insert_before;
    // The sentence the rule is shown as, for the editor's summary.
    QString describe() const;

private:
    void rebuild();
    void set_field(std::uint32_t field_id, std::uint32_t action_id, const SmartRule& rule);
    void populate_fields();
    void populate_actions();

    std::vector<PlaylistOption> playlists_;
    TextPair text_;
    SmartRule rule_;
    QComboBox* field_ = nullptr;
    QComboBox* action_ = nullptr;
    QFrame* value_ = nullptr;
    QLabel* range_label_ = nullptr;
    QComboBox* choice_ = nullptr;
    QComboBox* unit_ = nullptr;
    QLineEdit* string_ = nullptr;
    QSpinBox* from_ = nullptr;
    QSpinBox* to_ = nullptr;
    QDateTimeEdit* date_from_ = nullptr;
    QDateTimeEdit* date_to_ = nullptr;
    QToolButton* remove_ = nullptr;
    QToolButton* add_ = nullptr;
};

// A conjunction with its rows and nested groups, in document order.
// Reference: SmartRuleGroup (playlistEditor.py:962-1158).
class SmartRuleGroupWidget final : public QFrame {
public:
    SmartRuleGroupWidget(const std::vector<PlaylistOption>& playlists, const TextPair& text,
                         bool root, QWidget* parent = nullptr);
    void set_group(const SmartRuleGroup& group);
    SmartRuleGroup group() const;
    // Adds an empty row; the editor calls it after a preset or on "add rule".
    SmartRuleRowWidget* add_rule(const SmartRule& rule = SmartRule{});
    // The dialog's head line owns the root "Entspricht [Alle|Beliebige] ..."
    // box; nested groups own their own. The setter pushes the dialog's box
    // into the root so group() reads the visible choice instead of a default.
    void set_conjunction(QComboBox* conjunction) { conjunction_ = conjunction; }
    QComboBox* conjunction() const { return conjunction_; }
    // Adds a nested group; the dialog's "Gruppe hinzufügen" calls it on the root.
    void add_group(const SmartRuleGroup& group);
    std::function<void()> changed;
    // The parent's bookkeeping; a removed group must leave the document order.
    std::function<void(SmartRuleGroupWidget*)> removed;

private:
    void remove_self();
    void notify();
    // iTunes' per-row "+": inserts a fresh criterion directly below `anchor`,
    // both in the layout and in the document order.
    void insert_rule_after(SmartRuleRowWidget* anchor);
    // The screenshot's left "+": same, but directly above `anchor`.
    void insert_rule_before(SmartRuleRowWidget* anchor);

    std::vector<PlaylistOption> playlists_;
    TextPair text_;
    bool root_ = false;
    QComboBox* conjunction_ = nullptr;
    QVBoxLayout* items_ = nullptr;
    // Rows and groups in document order; a group keeps the position it was
    // added at, like the reference's _items list.
    struct Child {
        bool is_group = false;
        SmartRuleRowWidget* row = nullptr;
        SmartRuleGroupWidget* group = nullptr;
    };
    std::vector<Child> children_;
};

// The editor of one smart playlist: title, rules, limits and options.
// Reference: SmartPlaylistEditor (playlistEditor.py:1160-1719), one column
// like iTunes: title, match sentence, criteria scroll, limit row, switches.
class SmartPlaylistDialog final : public QDialog {
public:
    SmartPlaylistDialog(const std::vector<PlaylistOption>& playlists, const TextPair& text,
                        QWidget* parent = nullptr);
    // Reads a stored payload (Title, smart_playlist_rules, smart_playlist_data).
    void set_payload(const QJsonObject& payload);
    // The payload to store: title, rules, data and the reference's sort order.
    QJsonObject payload() const;
    // The stored payload may carry keys this dialog does not show; they survive.
    void set_extra(const QJsonObject& payload);
    void add_rule(const SmartRule& rule);

private:
    // No preview/summary/display-order: iTunes shows none of them; the payload
    // keeps its values untouched in extra_ (see set_extra).
    void update_ok();
    // The "Begrenzen auf" switch owns the value, unit and sort fields; "Nur
    // markierte Titel" belongs to the same block and stays greyed while the
    // limit is off and it is not already active.
    void sync_limit_state();
    SmartPreferences preferences() const;

    TextPair text_;
    QJsonObject extra_;
    QLineEdit* title_ = nullptr;
    SmartRuleGroupWidget* rules_ = nullptr;
    QToolButton* add_rule_button_ = nullptr;
    QToolButton* add_group_button_ = nullptr;
    QCheckBox* limit_check_ = nullptr;
    QSpinBox* limit_value_ = nullptr;
    QComboBox* limit_type_ = nullptr;
    QComboBox* limit_sort_ = nullptr;
    QCheckBox* live_update_ = nullptr;
    QCheckBox* checked_only_ = nullptr;
    QDialogButtonBox* buttons_ = nullptr;
};

} // namespace deintunes::desktop::qt
