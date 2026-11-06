// SPDX-License-Identifier: MIT
// The chapter timeline editor: rows, time text, add/remove/sort and the list it
// hands back (gui/widgets/trackEditorDialog.py:1046-1360).
#include "chapter_timeline.hpp"

#include <QApplication>
#include <QEventLoop>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace deintunes::desktop::qt;

namespace {

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

void settle() { QApplication::processEvents(QEventLoop::AllEvents, 50); }

ChapterText german() {
    return [](const char* de, const char*) { return QString::fromUtf8(de); };
}

void rows_and_times() {
    ChapterTimelineEditor editor(german());
    editor.set_chapters({{0, "Intro"}, {62500, "Zweites"}});
    settle();
    auto* table = editor.findChild<QTableWidget*>(QStringLiteral("chapterTimelineTable"));
    require(table != nullptr && table->rowCount() == 2, "the chapters were not loaded");
    require(table->item(0, 0)->text() == QStringLiteral("0:00"), "the first start is wrong");
    require(table->item(1, 0)->text() == QStringLiteral("1:02.5"), "the second start is wrong");
    require(table->item(1, 1)->text() == QStringLiteral("Zweites"), "the second title is wrong");
    require(editor.findChild<QLabel*>(QStringLiteral("chapterSummary"))->text().contains(
                QStringLiteral("2")),
            "the summary does not count the chapters");

    const auto listed = editor.chapters();
    require(listed.size() == 2 && listed[0].start_ms == 0 && listed[1].start_ms == 62500,
            "the editor does not return its chapters");

    // A new chapter starts at the last start, so the order stays ascending.
    auto* add = editor.findChild<QPushButton*>(QStringLiteral("chapterAdd"));
    require(add != nullptr, "the editor has no add button");
    add->click();
    settle();
    require(table->rowCount() == 3, "the added chapter did not appear");
    require(table->item(2, 0)->text() == QStringLiteral("1:02.5"),
            "a new chapter must start where the last one starts");
    QString error;
    require(editor.chapters(&error).empty() && !error.isEmpty(),
            "two chapters at the same start must be refused");
    std::cout << "rows ok\n";
}

void invalid_and_sorted() {
    ChapterTimelineEditor editor(german());
    editor.set_chapters({{0, "Zwei"}, {10000, "Eins"}});
    settle();
    QString error;
    // The list itself is ascending here; what is invalid is a broken time.
    auto* table = editor.findChild<QTableWidget*>(QStringLiteral("chapterTimelineTable"));
    table->item(0, 0)->setText(QStringLiteral("kaputt"));
    settle();
    require(editor.chapters(&error).empty() && error.contains(QStringLiteral("Kapitel 1")),
            "a broken start must be reported with its row");

    // Sorting repairs the order of valid rows.
    table->item(0, 0)->setText(QStringLiteral("5:00"));
    settle();
    editor.findChild<QPushButton*>(QStringLiteral("chapterSort"))->click();
    settle();
    const auto sorted = editor.chapters();
    require(sorted.size() == 2 && sorted[0].start_ms == 10000 && sorted[1].start_ms == 300000,
            "sorting did not order the chapters");

    // Removing the selected row leaves the other one.
    table->selectRow(0);
    editor.findChild<QPushButton*>(QStringLiteral("chapterRemove"))->click();
    settle();
    require(table->rowCount() == 1, "the selected chapter was not removed");
    require(editor.chapters()[0].start_ms == 300000, "the wrong chapter was removed");
    std::cout << "invalid and sorted ok\n";
}

} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    try {
        rows_and_times();
        invalid_and_sorted();
        std::cout << "Validated the chapter timeline editor: the time text, the rows, the "
                     "add/remove/sort buttons and the refusal of a broken or duplicated "
                     "start time\n";
        return 0;
    } catch (const std::exception& failure) {
        std::cerr << "chapter-timeline: " << failure.what() << "\n";
        return 1;
    }
}
