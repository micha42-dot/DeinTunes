// SPDX-License-Identifier: MIT
#include "data_directory.hpp"
#include "library_backup.hpp"
#include "podcast_fetch.hpp"
#include "window.hpp"
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QStatusBar>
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
    // Ein sichtbarer Build-Stempel: Fenstertitel und Statusleiste nennen den
    // Zeitpunkt dieser Übersetzung. Damit lässt sich ohne Rätselraten prüfen,
    // welche Binary wirklich läuft.
    const auto build_stamp = QStringLiteral("build %1 %2")
                                 .arg(QString::fromLatin1(__DATE__),
                                      QString::fromLatin1(__TIME__));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.2.0-preview.3 ") + build_stamp);
    // Windows blendet Menü-Icons standardmäßig aus; der Port malt seine eigenen
    // (theme_icon mit Glyphen-Fallback), also erzwingen wir ihre Anzeige.
    application.setAttribute(Qt::AA_DontShowIconsInMenus, false);
    QCoreApplication::setApplicationName("DeinTunes"); QCoreApplication::setOrganizationName("DeinTunes");
    QCommandLineParser parser; parser.addHelpOption(); parser.addVersionOption();
    parser.addOption({"language", "UI language: de or en", "language", "de"}); parser.addPositionalArgument("database", "Read an iTunesDB/iTunesCDB file", "[database]");
    parser.addOption({"pc-index", "Read an existing PC media-index.sqlite3 file", "path"});
    parser.addOption({"fetch-feed", "Fetch a podcast feed and print the summary as JSON", "url"});
    // The template keeps settings, the PC index and the podcast catalogue below one
    // portable data directory (<dir>/settings and <dir>/data/library). Naming it here
    // lets the preview work on the same data as the Python application.
    parser.addOption({"data-dir", "Use this portable data directory (settings and library)", "path"});
    parser.process(application);
    if (parser.isSet("pc-index") && !parser.positionalArguments().isEmpty()) parser.showHelp(2);
    // A feed diagnostic needs no profile. In particular, it must never apply
    // a library restore that the user scheduled for the next desktop launch.
    if (parser.isSet("fetch-feed")) return fetch_feed_probe(parser.value("fetch-feed"));
    if (parser.isSet("data-dir")) {
        const auto directory = parser.value("data-dir");
        if (directory.isEmpty() || !QDir(directory).exists()) {
            std::fprintf(stderr, "data directory not found: %s\n", qUtf8Printable(directory));
            return 2;
        }
        qputenv("PODSYNC_NATIVE_DATA_DIR", QDir(directory).absolutePath().toUtf8());
    } else if (qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR").isEmpty()) {
        // No launcher set the portable directory: find the template's one so the
        // subscriptions and their cached artwork are the same in every start.
        auto portable = deintunes::desktop::qt::portable_data_directory(
            QCoreApplication::applicationDirPath());
        if (portable.isEmpty())
            portable = deintunes::desktop::qt::legacy_portable_data_directory();
        if (!portable.isEmpty()) qputenv("PODSYNC_NATIVE_DATA_DIR", portable.toUtf8());
    }
    // The settings file supplies the language and the appearance when the
    // command line does not (settings_persistence.py:80-146).
    deintunes::desktop::qt::SettingsStore settings;
    settings.load();
    // A scheduled metadata restore is applied before any store opens its
    // database (library_backup.py:127-174 does the same at start-up). The result
    // travels further down: the desktop target is a WIN32 executable, so stderr
    // is invisible to the user and the window has to report the failure.
    QString restore_error;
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
        if (deintunes::desktop::qt::apply_pending_library_restore(
                deintunes::desktop::qt::library_backup_root(settings_directory), settings_directory,
                library_directory, &restore_error))
            settings.load(); // a restored settings.json wins over the one read above
    }
    const auto language = parser.isSet("language") ? parser.value("language") : settings.language();
    if (language != "de" && language != "en") parser.showHelp(2);
    {
        // settings_schema.py:29-31: auto leaves the scheme to the operating system.
        // The window repaints itself from the stored mode on construction
        // (Window::retranslate calls applyTheme), so main only seeds Qt's scheme.
        const auto mode = settings.themeMode();
        QGuiApplication::styleHints()->setColorScheme(
            mode == QLatin1String("light") ? Qt::ColorScheme::Light
            : mode == QLatin1String("dark") ? Qt::ColorScheme::Dark
                                            : Qt::ColorScheme::Unknown);
    }
    deintunes::desktop::qt::Window window(language == "en"); window.show();
    // Der Stempel muss ohne Suchen sichtbar sein: Fenstertitel und Statusleiste.
    window.setWindowTitle(window.windowTitle() + QStringLiteral("  [") + build_stamp +
                          QStringLiteral("]"));
    window.statusBar()->showMessage(build_stamp, 20000);
    // Jedes Menü schaltet Icons getrennt: das Flag oben reicht nicht, jede
    // Aktion braucht setIconVisibleInMenu — sonst bleibt der Slot leer.
    for (auto* action : window.findChildren<QAction*>()) action->setIconVisibleInMenu(true);
    if (!restore_error.isEmpty()) {
        // stderr is not attached for a WIN32 target, so the failure is shown where
        // the user looks. The marker stays on disk: it is the evidence of what was
        // asked for, and the next start reports it again.
        window.statusBar()->showMessage(
            (language == "en" ? QStringLiteral("Library restore failed: ")
                              : QStringLiteral("Wiederherstellung fehlgeschlagen: ")) +
            restore_error);
        QTimer::singleShot(0, &window, [&window, language, restore_error] {
            QMessageBox::warning(
                &window,
                language == "en" ? QStringLiteral("Library restore failed")
                                 : QStringLiteral("Wiederherstellung fehlgeschlagen"),
                (language == "en"
                     ? QStringLiteral("The scheduled restore of the local library was not "
                                      "applied:\n\n")
                     : QStringLiteral("Die vorgemerkte Wiederherstellung der lokalen Mediathek "
                                      "wurde nicht angewandt:\n\n")) +
                    restore_error);
        });
    }
    if (!parser.positionalArguments().isEmpty()) QTimer::singleShot(0, &window, [&] { window.openDatabase(parser.positionalArguments().first()); });
    else if (parser.isSet("pc-index")) QTimer::singleShot(0, &window, [&] { window.openHostIndex(parser.value("pc-index")); });
    return application.exec();
}
