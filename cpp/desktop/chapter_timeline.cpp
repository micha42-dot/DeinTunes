// SPDX-License-Identifier: MIT
#include "chapter_timeline.hpp"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

namespace {
constexpr int k_time_column_width = 156;
} // namespace

namespace deintunes::desktop::qt {

ChapterTimelineEditor::ChapterTimelineEditor(ChapterText text, QWidget* parent)
    : QFrame(parent), text_(std::move(text)) {
    setObjectName(QStringLiteral("chapterTimelineEditor"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    table_ = new QTableWidget(0, 2, this);
    table_->setObjectName(QStringLiteral("chapterTimelineTable"));
    table_->setHorizontalHeaderLabels({text_("Start", "Start"), text_("Titel", "Title")});
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table_->setColumnWidth(0, k_time_column_width);
    table_->verticalHeader()->setVisible(false);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setMinimumHeight(140);
    layout->addWidget(table_);

    auto* buttons = new QHBoxLayout();
    auto* add = new QPushButton(text_("Kapitel hinzufügen", "Add chapter"), this);
    add->setObjectName(QStringLiteral("chapterAdd"));
    connect(add, &QPushButton::clicked, this, [this] { append_chapter(); });
    auto* remove = new QPushButton(text_("Kapitel entfernen", "Remove chapter"), this);
    remove->setObjectName(QStringLiteral("chapterRemove"));
    connect(remove, &QPushButton::clicked, this, [this] { remove_selected(); });
    auto* sort = new QPushButton(text_("Nach Zeit sortieren", "Sort by time"), this);
    sort->setObjectName(QStringLiteral("chapterSort"));
    connect(sort, &QPushButton::clicked, this, [this] { sort_by_time(); });
    buttons->addWidget(add);
    buttons->addWidget(remove);
    buttons->addWidget(sort);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    auto* hint = new QLabel(
        text_("Start: 0:00, 1:23.5, 1:02:03.500, 83s oder Millisekunden - aufsteigend, "
              "ohne Dubletten.",
              "Start: 0:00, 1:23.5, 1:02:03.500, 83s or milliseconds - ascending, "
              "without duplicates."),
        this);
    hint->setObjectName(QStringLiteral("chapterTimeHint"));
    hint->setWordWrap(true);
    layout->addWidget(hint);

    summary_ = new QLabel(this);
    summary_->setObjectName(QStringLiteral("chapterSummary"));
    layout->addWidget(summary_);

    connect(table_, &QTableWidget::cellChanged, this, [this] {
        refresh_summary();
        if (changed) changed();
    });
    refresh_summary();
}

void ChapterTimelineEditor::set_chapters(const std::vector<ipod::Chapter>& chapters) {
    // Signals stay off while the table is rebuilt: the reference does not report
    // a change for loading, and neither should the editor.
    const QSignalBlocker block(table_);
    table_->setRowCount(0);
    next_number_ = 1;
    for (const auto& chapter : chapters)
        add_row(chapter.start_ms, QString::fromStdString(chapter.title));
    refresh_summary();
}

void ChapterTimelineEditor::add_row(std::uint32_t start_ms, const QString& title) {
    const auto row = table_->rowCount();
    table_->insertRow(row);
    auto* start = new QTableWidgetItem(format_chapter_time(start_ms));
    start->setToolTip(text_("Startzeit des Kapitels", "Chapter start time"));
    auto* name = new QTableWidgetItem(
        title.isEmpty() ? text_("Kapitel %1", "Chapter %1").arg(QString::number(next_number_))
                        : title);
    name->setToolTip(text_("Titel, den der iPod zeigt", "Title shown on the iPod"));
    table_->setItem(row, 0, start);
    table_->setItem(row, 1, name);
    ++next_number_;
}

void ChapterTimelineEditor::append_chapter() {
    // A new chapter starts at the last start time, so the order stays valid and
    // the user only has to move it forward.
    std::uint32_t start = 0;
    if (table_->rowCount() > 0) {
        QString ignored;
        if (const auto* last = table_->item(table_->rowCount() - 1, 0)) {
            const auto parsed = parse_chapter_time(last->text(), &ignored);
            if (parsed) start = *parsed;
        }
    }
    add_row(start, QString{});
    table_->scrollToBottom();
    refresh_summary();
    if (changed) changed();
}

void ChapterTimelineEditor::remove_selected() {
    QModelIndexList rows;
    if (table_->selectionModel() != nullptr) rows = table_->selectionModel()->selectedRows();
    std::vector<int> indices;
    indices.reserve(static_cast<std::size_t>(rows.size()));
    for (const auto& index : rows) indices.push_back(index.row());
    std::sort(indices.begin(), indices.end(), std::greater<int>());
    for (const auto row : indices) table_->removeRow(row);
    if (indices.empty()) return;
    refresh_summary();
    if (changed) changed();
}

void ChapterTimelineEditor::sort_by_time() {
    QString error;
    // Sorting is what repairs the order, so the ascending check stays off here.
    auto list = collect(&error, false);
    if (!error.isEmpty()) {
        summary_->setText(error);
        return;
    }
    std::sort(list.begin(), list.end(), [](const ipod::Chapter& left,
                                          const ipod::Chapter& right) {
        return left.start_ms < right.start_ms;
    });
    set_chapters(list);
    if (changed) changed();
}

std::vector<ipod::Chapter> ChapterTimelineEditor::chapters(QString* error) const {
    return collect(error, true);
}

std::vector<ipod::Chapter> ChapterTimelineEditor::collect(QString* error,
                                                          bool require_ascending) const {
    std::vector<ipod::Chapter> list;
    if (error != nullptr) error->clear();
    for (int row = 0; row < table_->rowCount(); ++row) {
        const auto* start = table_->item(row, 0);
        const auto* name = table_->item(row, 1);
        QString problem;
        const auto parsed = parse_chapter_time(start != nullptr ? start->text() : QString{},
                                               &problem);
        if (!parsed) {
            if (error != nullptr)
                *error = text_("Kapitel %1: %2", "Chapter %1: %2")
                             .arg(QString::number(row + 1), problem);
            return {};
        }
        auto title = name != nullptr ? name->text().trimmed() : QString{};
        if (title.isEmpty()) title = text_("Kapitel %1", "Chapter %1").arg(row + 1);
        list.push_back(ipod::Chapter{*parsed, title.toStdString()});
    }
    // Ascending and unique, like the reference's validate_order check.
    if (require_ascending)
        for (std::size_t index = 1; index < list.size(); ++index) {
            if (list[index].start_ms <= list[index - 1].start_ms) {
                if (error != nullptr)
                    *error = text_("Die Startzeiten müssen aufsteigend und ohne Dubletten sein.",
                                   "Chapter start times must be in ascending order with no "
                                   "duplicates.");
                return {};
            }
        }
    return list;
}

void ChapterTimelineEditor::refresh_summary() {
    const auto count = table_->rowCount();
    if (count == 0) {
        summary_->setText(text_("Keine Kapitel", "No chapters"));
        return;
    }
    summary_->setText(text_("%1 Kapitel", "%1 chapters").arg(QString::number(count)));
}

} // namespace deintunes::desktop::qt



