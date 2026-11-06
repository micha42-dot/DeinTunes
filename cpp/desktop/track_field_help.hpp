// SPDX-License-Identifier: MIT
// What a track field is, in the words the reference shows as its tooltip.
// Reference: gui/widgets/trackEditorDialog.py:626-748 (_FIELD_HELP,
// _READ_ONLY_REASON_BY_KEY, _read_only_reason_for_key, _help_for_key).
//
// The texts are English in the reference and stay English here, including its
// one German entry; translating them would invent wording the reference does
// not have.
#pragma once
#include <QString>
#include <string_view>

namespace deintunes::desktop::qt {

// _FIELD_HELP[key], empty when the reference has no help for the field.
QString track_field_help(std::string_view key);

// _read_only_reason_for_key: why a field cannot be written.
QString track_field_read_only_reason(std::string_view key);

// _help_for_key: the help text, plus the read-only reason when the field is
// locked, so one tooltip explains both what a field is and why it is greyed out.
QString track_field_tooltip(std::string_view key, bool editable);

} // namespace deintunes::desktop::qt
