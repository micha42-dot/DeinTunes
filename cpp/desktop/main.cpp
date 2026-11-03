// SPDX-License-Identifier: MIT
#include "window.hpp"
#include <QApplication>
#include <QCommandLineParser>
#include <QTimer>

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    QCoreApplication::setApplicationName("DeinTunes"); QCoreApplication::setOrganizationName("DeinTunes");
    QCoreApplication::setApplicationVersion("0.1.0-cpp-preview");
    QCommandLineParser parser; parser.addHelpOption(); parser.addVersionOption();
    parser.addOption({"language", "UI language: de or en", "language", "de"}); parser.addPositionalArgument("database", "Read an iTunesDB/iTunesCDB file", "[database]");
    parser.addOption({"pc-index", "Read an existing PC media-index.sqlite3 file", "path"});
    parser.process(application);
    if (parser.value("language") != "de" && parser.value("language") != "en") parser.showHelp(2);
    if (parser.isSet("pc-index") && !parser.positionalArguments().isEmpty()) parser.showHelp(2);
    deintunes::desktop::qt::Window window(parser.value("language") == "en"); window.show();
    if (!parser.positionalArguments().isEmpty()) QTimer::singleShot(0, &window, [&] { window.openDatabase(parser.positionalArguments().first()); });
    else if (parser.isSet("pc-index")) QTimer::singleShot(0, &window, [&] { window.openHostIndex(parser.value("pc-index")); });
    return application.exec();
}
