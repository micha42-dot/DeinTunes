// SPDX-License-Identifier: MIT
#include "library_backup.hpp"
#include "podcast_fetch.hpp"
#include "window.hpp"
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStyleHints>
#include <QTimer>
#include <cstdio>
#include <exception>
#include <filesystem>

namespace {

// Diagnostics for the deployed build: proves that the bundled Qt Network stack
// can reach a feed at all, independent of the window.
int fetch_feed_probe(const QString& url) {
    QJsonObject row;
    try {
        const auto feed = deintunes::desktop::qt::fetch_feed(url.toStdString());
        QJsonArray guids;
        for (const auto& episode : feed.episodes) guids.append(QString::fromStdString(episode.guid));
        row = QJsonObject{{"ok", true}, {"title", QString::fromStdString(feed.title)},
                          {"feed_url", QString::fromStdString(feed.feed_url)}, {"guids", guids}};
    } catch (const std::exception& error) {
        row = QJsonObject{{"ok", false}, {"error", QString::fromStdString(error.what())}};
    }
    std::printf("%s\n", QJsonDocument(row).toJson(QJsonDocument::Compact).constData());
    return row.value("ok").toBool() ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    QCoreApplication::setApplicationName("DeinTunes"); QCoreApplication::setOrganizationName("DeinTunes");
    QCoreApplication::setApplicationVersion("0.1.0-cpp-preview");
    QCommandLineParser parser; parser.addHelpOption(); parser.addVersionOption();
    parser.addOption({"language", "UI language: de or en", "language", "de"}); parser.addPositionalArgument("database", "Read an iTunesDB/iTunesCDB file", "[database]");
    parser.addOption({"pc-index", "Read an existing PC media-index.sqlite3 file", "path"});
    parser.addOption({"fetch-feed", "Fetch a podcast feed and print the summary as JSON", "url"});
    parser.process(application);
    // The settings file supplies the language and the appearance when the
    // command line does not (settings_persistence.py:80-146).
    deintunes::desktop::qt::SettingsStore settings;
    settings.load();
    // A scheduled metadata restore is applied before any store opens its
    // database (library_backup.py:127-174 does the same at start-up).
    {
        const auto to_path = [](const QString& value) {
            return std::filesystem::path(value.toStdWString());
        };
        const auto settings_directory =
            to_path(settings.directory().isEmpty()
                        ? deintunes::desktop::qt::default_settings_directory()
                        : settings.directory());
        const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR");
        const auto library_directory =
            to_path(portable.isEmpty() ? QDir::homePath() + "/iOpenPod/library"
                                       : portable + "/data/library");
        QString restore_error;
        if (deintunes::desktop::qt::apply_pending_library_restore(
                deintunes::desktop::qt::library_backup_root(settings_directory), settings_directory,
                library_directory, &restore_error))
            settings.load(); // a restored settings.json wins over the one read above
        else if (!restore_error.isEmpty())
            std::fprintf(stderr, "library restore: %s\n", qUtf8Printable(restore_error));
    }
    const auto language = parser.isSet("language") ? parser.value("language") : settings.language();
    if (language != "de" && language != "en") parser.showHelp(2);
    if (parser.isSet("pc-index") && !parser.positionalArguments().isEmpty()) parser.showHelp(2);
    if (parser.isSet("fetch-feed")) return fetch_feed_probe(parser.value("fetch-feed"));
    {
        // settings_schema.py:29-31: auto leaves the scheme to the operating system.
        const auto mode = settings.themeMode();
        QGuiApplication::styleHints()->setColorScheme(
            mode == QLatin1String("light") ? Qt::ColorScheme::Light
            : mode == QLatin1String("dark") ? Qt::ColorScheme::Dark
                                            : Qt::ColorScheme::Unknown);
    }
    deintunes::desktop::qt::Window window(language == "en"); window.show();
    if (!parser.positionalArguments().isEmpty()) QTimer::singleShot(0, &window, [&] { window.openDatabase(parser.positionalArguments().first()); });
    else if (parser.isSet("pc-index")) QTimer::singleShot(0, &window, [&] { window.openHostIndex(parser.value("pc-index")); });
    return application.exec();
}
