// SPDX-License-Identifier: MIT
// The chapter timeline of one track: a table of start time and title, ascending,
// with add, remove and sort. Reference: trackEditorDialog.py:1046-1360
// (_ChapterTimelineEditor, MHOD type 17).
//
// The time text is the reference's own format ("0:00", "1:23.5", "1:02:03.500",
// "83s", raw milliseconds); parsing lives in track_editor.hpp so it can be
// tested without a widget.
#pragma once
#include "deintunes/ipod/mhod_codec.hpp"
#include "track_editor.hpp"
#include <QFrame>
#include <QString>
#include <cstdint>
#include <functional>
#include <vector>

class QLabel;
class QTableWidget;

namespace deintunes::desktop::qt {

using ChapterText = std::function<QString(const char* german, const char* english)>;

class ChapterTimelineEditor final : public QFrame {
public:
    explicit ChapterTimelineEditor(ChapterText text, QWidget* parent = nullptr);
    void set_chapters(const std::vector<ipod::Chapter>& chapters);
    // The edited timeline. An unusable cell yields an empty list and reports why
    // in `error`; the caller decides whether to refuse the dialog.
    std::vector<ipod::Chapter> chapters(QString* error = nullptr) const;
    std::function<void()> changed;

private:
    // `require_ascending` is off only for sorting, which repairs the order.
    std::vector<ipod::Chapter> collect(QString* error, bool require_ascending) const;
    void add_row(std::uint32_t start_ms, const QString& title);
    void append_chapter();
    void remove_selected();
    void sort_by_time();
    void refresh_summary();

    ChapterText text_;
    QTableWidget* table_ = nullptr;
    QLabel* summary_ = nullptr;
    int next_number_ = 1;
};

} // namespace deintunes::desktop::qt
