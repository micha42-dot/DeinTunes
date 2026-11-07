// SPDX-License-Identifier: MIT
// A failure of a service that the user is supposed to read.
//
// `what()` keeps the German wording, so every existing caller, log line and test keeps
// its text. The code and its arguments let the window show the same failure in the
// active language through user_error_text(), instead of printing a German sentence
// into an English dialog (or the other way round).
#pragma once
#include <QString>
#include <stdexcept>
#include <string>
#include <vector>

namespace deintunes::desktop::qt {

class UserError : public std::runtime_error {
public:
    // `message` is the German text, `code` names the same failure in the table of
    // user_error.cpp. A code without an English entry falls back to `message`.
    UserError(std::string code, std::string message, std::vector<std::string> arguments = {});
    const std::string& code() const noexcept { return code_; }
    const std::vector<std::string>& arguments() const noexcept { return arguments_; }

private:
    std::string code_;
    std::vector<std::string> arguments_;
};

// The text of `error` in the window's language: a UserError is translated, every other
// exception keeps its own message.
QString user_error_text(const std::exception& error, bool english);

// The same for a code a service reported through an out-parameter.
QString user_error_text(const UserError& error, bool english);

} // namespace deintunes::desktop::qt
