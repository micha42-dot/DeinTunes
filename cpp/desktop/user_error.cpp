// SPDX-License-Identifier: MIT
#include "user_error.hpp"
#include <utility>

namespace deintunes::desktop::qt {
namespace {

struct Entry {
    const char* code;
    const char* english;
};

// Every code a service reports to the user. A code without an entry keeps its German
// text in English runs as well - better a German sentence than an empty dialog.
constexpr Entry kEntries[] = {
    {"podcast/task-active", "Another catalogue task is still running."},
    {"podcast/feed-missing", "That subscription no longer exists."},
    {"podcast/episode-missing", "That episode no longer exists."},
    {"transfer/no-database", "No iTunesDB was found on the device."},
    {"transfer/artwork-unassigned", "Artwork without a matching track."},
    {"transfer/artwork-changed", "The artwork number changed during the transfer."},
    {"download/link-file", "The temporary download is a link."},
    {"download/incomplete", "The download is incomplete and can be resumed."},
    {"download/server-changed",
     "The server changed the file during the download. Please try again."},
    {"download/unexpected-response", "Unexpected download response: {v0}."},
    {"playlist/temporary-file", "The temporary playlist could not be written."},
    {"window/file-unreadable", "The file cannot be read."},
};

const char* english_of(const std::string& code) {
    for (const auto& entry : kEntries)
        if (code == entry.code) return entry.english;
    return nullptr;
}

// The table carries {v0}, {v1}, … like the rest of the port's messages; the arguments of
// the error fill them.
QString fill_arguments(QString pattern, const std::vector<std::string>& arguments) {
    for (std::size_t index = 0; index < arguments.size(); ++index)
        pattern.replace(QStringLiteral("{v%1}").arg(index),
                        QString::fromStdString(arguments[index]));
    return pattern;
}

} // namespace

UserError::UserError(std::string code, std::string message, std::vector<std::string> arguments)
    : std::runtime_error(message), code_(std::move(code)), arguments_(std::move(arguments)) {}

QString user_error_text(const UserError& error, bool english) {
    if (!english) return QString::fromUtf8(error.what());
    if (const auto* text = english_of(error.code()))
        return fill_arguments(QString::fromUtf8(text), error.arguments());
    return QString::fromUtf8(error.what());
}

QString user_error_text(const std::exception& error, bool english) {
    if (const auto* user = dynamic_cast<const UserError*>(&error))
        return user_error_text(*user, english);
    return QString::fromUtf8(error.what());
}

} // namespace deintunes::desktop::qt
