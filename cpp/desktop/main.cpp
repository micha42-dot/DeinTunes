// SPDX-License-Identifier: MIT
#include "podcast_fetch.hpp"
#include "window.hpp"
#include <QApplication>
#include <QCommandLineParser>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStyleHints>
#include <QTimer>
#include <cstdio>
#include <exception>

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
