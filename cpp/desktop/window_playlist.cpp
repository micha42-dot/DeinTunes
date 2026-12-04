// SPDX-License-Identifier: MIT
#include "window.hpp"
#include "search_field.hpp"
#include "device_playlist_edit.hpp"
#include "background_operation.hpp"
#include "playlist_rules_dialog.hpp"
#include "podcast_sync.hpp"
#include "deintunes/ipod/device_write.hpp"
#include <QCheckBox>
#include <QAbstractSpinBox>
#include <algorithm>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QStatusBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QMessageBox>
#include <QScopeGuard>
#include <ctime>
#include <set>

namespace deintunes::desktop::qt {
void Window::copyLocalSmartPlaylistToDevice() {
    const auto source = device_snapshot_;
    const auto root = deviceRootOf(source);
    const auto* selected = library_playlists_ ? library_playlists_->currentItem() : nullptr;
    if (busy_ || transfer_->progress().active() || !root || !source || !source->database ||
        !selected || !selected->data(Qt::UserRole + 2).toBool()) return;
    const auto id = selected->data(Qt::UserRole).toULongLong();
    const auto payload = selected->data(Qt::UserRole + 3).toJsonObject();
    const auto run = [this](const QString& title, auto operation) {
        setBusy(true);
        const auto reset = qScopeGuard([this] { setBusy(false); });
        return run_background_operation(this, title, std::move(operation));
    };
    try {
        auto [draft, members] = run(text("Playlist wird geprüft…", "Checking playlist…"), [source, root = *root, id, payload] {
            auto draft = copy_smart_playlist_to_device(*source->database, id, payload,
                read_device_time(root, source->source_path), std::time(nullptr));
            std::vector<std::uint32_t> members;
            if (draft.database.content_changed) {
                const auto result = ipod::read_database(draft.database.bytes);
                for (const auto& list : result.playlists) {
                    if (list.dataset_type != 2) continue;
                    const auto playlist_id = result.field(list.record.chunk, "playlist_id");
                    if (!playlist_id || !std::holds_alternative<std::uint64_t>(*playlist_id) ||
                        std::get<std::uint64_t>(*playlist_id) != id) continue;
                    for (const auto& entry : list.entries) {
                        const auto field = result.field(entry.record.chunk, "track_id");
                        if (field && std::holds_alternative<std::uint64_t>(*field))
                            members.push_back(static_cast<std::uint32_t>(std::get<std::uint64_t>(*field)));
                    }
                    break;
                }
            }
            return std::make_pair(std::move(draft), std::move(members));
        });
        if (!draft.database.content_changed) {
            statusBar()->showMessage(text("Die Playlist ist aktuell.", "The playlist is up to date."), 5000);
            return;
        }
        const auto question = text(
            "„%1“ als intelligente Playlist auf dem iPod speichern?\n\n%2 Titel werden hinzugefügt und %3 Titel aus der Playlist entfernt. Die Regeln werden auf die Mediathek des iPods angewendet.",
            "Save “%1” as a Smart Playlist on this iPod?\n\nAdd %2 tracks and remove %3 tracks from the playlist. The rules use the iPod library.")
            .arg(payload.value("Title").toString()).arg(draft.added.size()).arg(draft.removed.size());
        QHash<std::uint32_t, QString> titles;
        for (const auto& track : source->tracks)
            if (track.title) titles.insert(track.id, QString::fromStdString(*track.title));
        const auto names = [&titles](const std::vector<std::uint32_t>& ids) {
            QStringList entries;
            for (const auto id : ids) entries << titles.value(id, QString::number(id));
            return entries.join(QLatin1Char('\n'));
        };
        QMessageBox confirm(QMessageBox::Question, text("Intelligente Playlist", "Smart Playlist"),
                            question, QMessageBox::Yes | QMessageBox::No, this);
        confirm.setTextFormat(Qt::PlainText);
        confirm.setDefaultButton(QMessageBox::No);
        confirm.setInformativeText(text("%L1 Titel auf dem iPod", "%L1 tracks on the iPod").arg(members.size()));
        QStringList details;
        if (!members.empty()) details << text("Ergebnis", "Result") + QLatin1Char('\n') + names(members);
        if (!draft.removed.empty())
            details << text("Aus der Playlist entfernt", "Removed from the playlist") + QLatin1Char('\n') + names(draft.removed);
        if (!details.isEmpty()) confirm.setDetailedText(details.join(QStringLiteral("\n\n")));
        if (confirm.exec() != QMessageBox::Yes) return;
        if (device_snapshot_ != source || busy_ || transfer_->progress().active())
            throw std::runtime_error(text("Der iPod wurde geändert. Bitte die Playlist erneut prüfen.",
                "The iPod changed. Review the playlist again.").toStdString());
        run(text("Playlist wird gespeichert…", "Saving playlist…"), [source, root = *root, bytes = std::move(draft.database.bytes)] {
            (void)ipod::commit_database_edit(ipod::inspect_device(root), source->database->bytes(), bytes);
        });
        setPage(kPageDevice);
        device_playlist_after_reload_ = id;
#ifdef _WIN32
        openDatabase(QString::fromStdWString(source->source_path.native()));
#else
        openDatabase(QString::fromStdString(source->source_path.native()));
#endif
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("Playlist nicht übertragen", "Playlist was not copied"), QString::fromUtf8(error.what()));
    }
}

void Window::inspectDevicePlaylist(bool edit) {
    const auto source = device_snapshot_;
    auto* selected = device_playlists_ ? device_playlists_->currentItem() : nullptr;
    const auto root = deviceRoot();
    if (busy_ || transfer_->progress().active() || currentPage() != kPageDevice || !source || !source->database || !root ||
        !selected || !selected->data(Qt::UserRole).isValid()) return;
    const auto id = selected->data(Qt::UserRole).toULongLong();
    const auto playlist = std::find_if(source->playlists.begin(), source->playlists.end(), [id](const auto& row) { return row.id == id; });
    if (playlist == source->playlists.end()) return;
    const auto run = [this](const QString& title, auto operation) {
        setBusy(true);
        const auto reset = qScopeGuard([this] { setBusy(false); });
        return run_background_operation(this, title, std::move(operation));
    };
    try {
        auto payload = device_playlist_payload(*source->database, id);
        const auto commit = [&](const QJsonObject& result, const std::vector<std::uint64_t>& members) {
            if (device_snapshot_ != source || busy_ || transfer_->progress().active())
                throw std::runtime_error(text("Der iPod wurde geändert. Bitte die Playlist erneut prüfen.",
                    "The iPod changed. Review the playlist again.").toStdString());
            auto draft = run(text("Playlist wird geprüft…", "Checking playlist…"), [source, root = *root, id, result, members] {
                return edit_device_playlist(*source->database, id, result, members,
                    read_device_time(root, source->source_path), std::time(nullptr));
            });
            if (!draft.database.content_changed) return true;
            const auto question = text("„%1“ auf dem iPod ändern?\n\n%2 Titel hinzufügen, %3 Titel aus der Playlist entfernen.\nName und Reihenfolge werden wie angezeigt gespeichert.",
                "Change “%1” on this iPod?\n\nAdd %2 tracks; remove %3 tracks from the playlist.\nSave the name and order shown.")
                .arg(result.value("Title").toString()).arg(draft.added.size()).arg(draft.removed.size());
            if (QMessageBox::question(this, text("Playlist speichern", "Save playlist"), question,
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return false;
            if (device_snapshot_ != source || busy_ || transfer_->progress().active())
                throw std::runtime_error(text("Der iPod wurde geändert. Bitte die Playlist erneut prüfen.",
                    "The iPod changed. Review the playlist again.").toStdString());
            run(text("Playlist wird gespeichert…", "Saving playlist…"), [source, root = *root, bytes = std::move(draft.database.bytes)] {
                (void)ipod::commit_database_edit(ipod::inspect_device(root), source->database->bytes(), bytes);
            });
            device_playlist_after_reload_ = id;
#ifdef _WIN32
            openDatabase(QString::fromStdWString(source->source_path.native()));
#else
            openDatabase(QString::fromStdString(source->source_path.native()));
#endif
            return true;
        };
        if (payload.contains("smart_playlist_rules")) {
            std::vector<PlaylistOption> options;
            for (const auto& row : source->playlists) options.push_back({static_cast<std::int64_t>(row.id), QString::fromStdString(row.title.value_or(""))});
            SmartPlaylistDialog dialog(options, [this](const char* de, const char* en) { return text(de, en); }, this);
            dialog.setObjectName(edit ? "deviceSmartPlaylistEditor" : "deviceSmartPlaylistInspector");
            dialog.set_payload(payload);
            if (!edit) {
                for (auto* widget : dialog.findChildren<QWidget*>())
                    if (qobject_cast<QAbstractSpinBox*>(widget) || qobject_cast<QLineEdit*>(widget) || qobject_cast<QComboBox*>(widget) || qobject_cast<QCheckBox*>(widget) || qobject_cast<QToolButton*>(widget)) widget->setEnabled(false);
                auto* buttons = dialog.findChild<QDialogButtonBox*>("smartPlaylistButtons");
                buttons->button(QDialogButtonBox::Ok)->hide(); buttons->button(QDialogButtonBox::Cancel)->setText(text("Schließen", "Close"));
                dialog.exec(); return;
            }
            while (dialog.exec() == QDialog::Accepted) {
                try { if (commit(dialog.payload(), {})) return; }
                catch (const std::exception& error) { QMessageBox::warning(this, text("Playlist nicht gespeichert", "Playlist was not saved"), QString::fromUtf8(error.what())); }
            }
            return;
        }
        QDialog dialog(this); dialog.setObjectName(edit ? "devicePlaylistEditor" : "devicePlaylistInspector");
        dialog.setWindowTitle(text(edit ? "Playlist bearbeiten" : "Playlist-Informationen", edit ? "Edit playlist" : "Playlist information")); dialog.resize(620, 440);
        auto* layout = new QVBoxLayout(&dialog); layout->setContentsMargins(20, 20, 20, 16); layout->setSpacing(12);
        auto* form = new QFormLayout;
        auto* title = new QLineEdit(payload.value("Title").toString()); title->setObjectName("devicePlaylistName"); title->setReadOnly(!edit);
        form->addRow(text("Name:", "Name:"), title); layout->addLayout(form);
        auto* list = new QListWidget; list->setObjectName("devicePlaylistMembers"); list->setSelectionMode(QAbstractItemView::ExtendedSelection);
        list->setAlternatingRowColors(false); list->setTextElideMode(Qt::ElideRight);
        list->setDragDropMode(edit ? QAbstractItemView::InternalMove : QAbstractItemView::NoDragDrop);
        const auto append = [](QListWidget* target, const LibraryTrack& track) {
            auto* row = new QListWidgetItem(QString::fromStdString(track.title.value_or("")) + QStringLiteral(" — ") + QString::fromStdString(track.artist.value_or("")), target);
            row->setData(Qt::UserRole, track.id);
        };
        QHash<std::uint32_t, const LibraryTrack*> track_index;
        track_index.reserve(static_cast<qsizetype>(source->tracks.size()));
        for (const auto& track : source->tracks) track_index.insert(track.id, &track);
        for (const auto track_id : playlist->track_ids) {
            const auto track = track_index.value(track_id, nullptr);
            if (!track) throw std::runtime_error("The playlist refers to a missing device track");
            append(list, *track);
        }
        layout->addWidget(list, 1);
        if (edit) {
            auto* controls = new QHBoxLayout; controls->setSpacing(8);
            auto* add = new QToolButton; add->setText("+"); add->setToolTip(text("Titel vom iPod hinzufügen", "Add tracks already on this iPod")); add->setObjectName("devicePlaylistAdd");
            auto* remove = new QToolButton; remove->setText(QStringLiteral("−")); remove->setToolTip(text("Aus der Playlist entfernen", "Remove from playlist")); remove->setObjectName("devicePlaylistRemove");
            controls->addWidget(add); controls->addWidget(remove); controls->addStretch(); layout->addLayout(controls);
            connect(remove, &QToolButton::clicked, &dialog, [list] { qDeleteAll(list->selectedItems()); });
            connect(add, &QToolButton::clicked, &dialog, [&, source, list] {
                QDialog chooser(&dialog); chooser.setObjectName("devicePlaylistTrackChooser"); chooser.setWindowTitle(text("Titel hinzufügen", "Add tracks")); chooser.resize(580, 400);
                auto* box = new QVBoxLayout(&chooser);
                auto* search = new SearchField;
                search->setPlaceholderText(text("Suchen", "Search"));
                box->addWidget(search);
                auto* choices = new QListWidget; choices->setSelectionMode(QAbstractItemView::ExtendedSelection); box->addWidget(choices, 1);
                for (const auto& track : source->tracks) append(choices, track);
                connect(search, &QLineEdit::textChanged, &chooser, [choices](const QString& value) {
                    for (int row = 0; row < choices->count(); ++row) choices->item(row)->setHidden(!choices->item(row)->text().contains(value, Qt::CaseInsensitive));
                });
                auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel); box->addWidget(buttons);
                connect(buttons, &QDialogButtonBox::accepted, &chooser, &QDialog::accept); connect(buttons, &QDialogButtonBox::rejected, &chooser, &QDialog::reject);
                if (chooser.exec() == QDialog::Accepted) for (const auto* row : choices->selectedItems()) if (!row->isHidden()) list->addItem(row->clone());
            });
        }
        auto* buttons = new QDialogButtonBox(edit ? QDialogButtonBox::Save | QDialogButtonBox::Cancel : QDialogButtonBox::Close); layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept); connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (!edit) { dialog.exec(); return; }
        while (dialog.exec() == QDialog::Accepted) {
            std::vector<std::uint64_t> members; for (int row = 0; row < list->count(); ++row) members.push_back(list->item(row)->data(Qt::UserRole).toUInt());
            payload.insert("Title", title->text());
            try { if (commit(payload, members)) return; }
            catch (const std::exception& error) { QMessageBox::warning(this, text("Playlist nicht gespeichert", "Playlist was not saved"), QString::fromUtf8(error.what())); }
        }
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("iPod-Playlist", "iPod playlist"), QString::fromUtf8(error.what()));
    }
}
}
