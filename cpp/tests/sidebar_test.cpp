// SPDX-License-Identifier: MIT
// Structure and state of the ported sidebar against the retained reference
// (native/src/iopenpod/gui/widgets/sidebar.py). Checked here: object names,
// category visibility and fallback, the category callback, the eject and
// tag-fix state, the save indicator, the device block and the language switch.
#include "sidebar.hpp"
#include "cover_art.hpp"
#include "design.hpp"
#include <QApplication>
#include <QEventLoop>
#include <QLabel>
#include <QMouseEvent>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace deintunes::desktop::qt;

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

QLabel* label(Sidebar& sidebar, const char* name) {
    auto* found = sidebar.findChild<QLabel*>(QString::fromLatin1(name));
    require(found != nullptr, "The sidebar is missing a reference label");
    return found;
}

QPushButton* category(Sidebar& sidebar, int index) {
    auto* found = sidebar.findChild<QPushButton*>(QStringLiteral("sidebarCategory%1").arg(index));
    require(found != nullptr, "The sidebar is missing a category row");
    return found;
}

void settle() { QApplication::processEvents(QEventLoop::AllEvents, 50); }

void model_image_names_resolve_generations_with_placeholder_fallback() {
    // Portable check of the sidebar mapping (reference images.py): per-model
    // asset names for Nano/Classic/Mini/Shuffle generations, placeholder for
    // unknown or empty models.
    require(ipod_model_image_name("iPod classic (6th Gen)") == "iPod11-Silver.png",
            "Classic 6th Gen did not resolve to its product photo");
    require(ipod_model_image_name("iPod Nano 2nd Gen") == "iPod9-Silver.png",
            "Nano 2nd Gen did not resolve to its product photo");
    require(ipod_model_image_name("iPod Classic 7th Gen") == "iPod11-Silver.png",
            "Classic 7th Gen did not resolve to its product photo");
    require(ipod_model_image_name("iPod Mini 2nd Gen") == "iPod3-Silver.png",
            "Mini 2nd Gen did not resolve to its product photo");
    require(ipod_model_image_name("iPod Shuffle 4th Gen") == "iPod133D-Silver.png",
            "Shuffle 4th Gen did not resolve to its product photo");
    require(ipod_model_image_name("iPod Shuffle 2nd Gen") == "iPod130-Silver.png",
            "Shuffle 2nd Gen did not resolve to its product photo");
    require(ipod_model_image_name("Unbekanntes Modell") == "iPodGeneric.png",
            "An unknown model did not fall back to the placeholder");
    require(ipod_model_image_name("") == "iPodGeneric.png",
            "An empty model did not fall back to the placeholder");
}

void checks() {
    Sidebar sidebar(false);
    sidebar.resize(288, 720);
    sidebar.show();
    settle();
    require(sidebar.objectName() == QStringLiteral("sidebar"), "The sidebar lost its reference object name");

    // ── reference structure: rows, device block and state lines ───────────
    for (int index = 0; index < kSidebarCategoryCount; ++index) {
        auto* row = category(sidebar, index);
        require(row->isCheckable() && row->isVisible(), "A category row is missing or not checkable");
        require(sidebar.categoryButton(index) == row, "categoryButton() disagrees with the child lookup");
    }
    require(sidebar.categoryButton(kSidebarCategoryCount) == nullptr, "An out-of-range category was returned");
    label(sidebar, "sidebarDeviceName");
    label(sidebar, "sidebarDeviceDetail");
    label(sidebar, "sidebarDeviceSummary");
    auto* eject = sidebar.findChild<QPushButton*>(QStringLiteral("sidebarEject"));
    require(eject != nullptr, "The eject button of the reference card is missing");
    auto* tag_fixes = label(sidebar, "sidebarTagFixes");
    // The count of the row is the reference's badge (SidebarNavButton
    // .setBadgeCount), a label of its own so it can never be elided away.
    auto* tag_badge = label(sidebar, "sidebarTagFixesBadge");
    auto* save = label(sidebar, "sidebarSave");
    require(!save->isVisible(), "The save indicator starts visible");

    // ── German labels of the reference order (sidebar.py:1062) ────────────
    const char* german[] = {"Musik", "Podcasts", "Hörbücher", "Serien", "Filme", "Videos", "Playlists"};
    for (int index = 0; index < kSidebarCategoryCount; ++index)
        require(category(sidebar, index)->text() == QString::fromUtf8(german[index]),
                "A category label does not match the reference order");
    require(eject->text() == QString::fromUtf8("Auswerfen"), "The eject line is not labelled like the reference");
    // The two section headers of the reference (sidebar.py:1027 and the library pane).
    auto* device_section = sidebar.findChild<QLabel*>(QStringLiteral("sidebarSectionDevice"));
    auto* maintenance_section = sidebar.findChild<QLabel*>(QStringLiteral("sidebarSectionMaintenance"));
    auto* backups_row = sidebar.findChild<QPushButton*>(QStringLiteral("sidebarBackups"));
    require(device_section && device_section->text() == QString::fromUtf8("AUF DIESEM IPOD") &&
                maintenance_section && maintenance_section->text() == QString::fromUtf8("VERWALTUNG") &&
                backups_row && backups_row->text() == QStringLiteral("Backups"),
            "The sidebar sections of the reference are missing");

    // ── selection and the category callback ───────────────────────────────
    std::vector<int> reported;
    sidebar.category_changed = [&reported](int value) { reported.push_back(value); };
    require(sidebar.selectedCategory() == kSidebarMusicCategory, "The sidebar does not start on the music category");
    require(category(sidebar, kSidebarMusicCategory)->isChecked(), "The start category is not marked as selected");
    sidebar.selectCategory(kSidebarPodcastCategory);
    require(reported.size() == 1 && reported.back() == kSidebarPodcastCategory,
            "Selecting a category did not report it");
    require(category(sidebar, kSidebarPodcastCategory)->isChecked() &&
                !category(sidebar, kSidebarMusicCategory)->isChecked(),
            "The selected row is not the only checked row");
    sidebar.setNavigationActive(false);
    require(sidebar.selectedCategory() == kSidebarPodcastCategory && reported.size() == 1 &&
                !category(sidebar, kSidebarPodcastCategory)->isChecked(),
            "An inactive device pane loses its history, emits navigation or remains highlighted");
    sidebar.setNavigationActive(true);
    require(category(sidebar, kSidebarPodcastCategory)->isChecked() && reported.size() == 1,
            "Returning to the device pane does not restore its selection quietly");
    sidebar.selectCategory(kSidebarPodcastCategory, true);
    require(reported.size() == 2 && reported.back() == kSidebarPodcastCategory,
            "force_emit did not repeat the current category");
    sidebar.selectCategory(kSidebarPodcastCategory);
    require(reported.size() == 2, "Re-selecting the same category reported it without force_emit");
    // An unknown index falls back to the first visible row (sidebar.py:1145).
    sidebar.selectCategory(kSidebarCategoryCount + 3);
    require(reported.size() == 3 && reported.back() == kSidebarMusicCategory,
            "An unknown category did not fall back to the music category");
    // The reference has no device row: its card clears the selection instead.
    sidebar.clearCategory();
    require(sidebar.selectedCategory() == kSidebarDeviceCategory &&
                !category(sidebar, kSidebarMusicCategory)->isChecked(),
            "Clearing the selection left a row checked");

    // ── capability gates (sidebar.py:1179/1193) ───────────────────────────
    sidebar.selectCategory(kSidebarVideoCategory);
    require(reported.back() == kSidebarVideoCategory, "The video category is not selectable");
    sidebar.setVideoVisible(false);
    require(!category(sidebar, kSidebarVideoCategory)->isVisible() && !sidebar.videoVisible(),
            "A hidden video category stays visible");
    require(reported.back() == kSidebarMusicCategory && sidebar.selectedCategory() == kSidebarMusicCategory,
            "Hiding the selected category did not fall back");
    sidebar.setPodcastVisible(false);
    require(!category(sidebar, kSidebarPodcastCategory)->isVisible() && !sidebar.podcastVisible(),
            "A hidden podcast category stays visible");
    sidebar.setPodcastVisible(true);
    require(category(sidebar, kSidebarPodcastCategory)->isVisible(), "A shown podcast category stays hidden");

    // ── a row that exists but is not built yet stays visible and disabled ─
    sidebar.selectCategory(kSidebarPlaylistCategory);
    require(reported.back() == kSidebarPlaylistCategory, "The playlist category is not selectable");
    sidebar.setCategoryEnabled(kSidebarPlaylistCategory, false);
    require(category(sidebar, kSidebarPlaylistCategory)->isVisible() &&
                !category(sidebar, kSidebarPlaylistCategory)->isEnabled(),
            "A disabled category must stay visible");
    // sidebar.py:1216-1240 only rejects a *click* on a greyed row; the selection stays put
    // when a running task greys the rows for a moment (sidebar.py:1154 re-homes hidden
    // rows, not disabled ones).
    require(reported.back() == kSidebarPlaylistCategory &&
                sidebar.selectedCategory() == kSidebarPlaylistCategory,
            "Greying a category moved the selection");
    // sidebar.py:1216-1240: asking for the greyed row falls back to the first visible one.
    sidebar.selectCategory(kSidebarPlaylistCategory, true);
    require(reported.size() == 7 && reported.back() == kSidebarMusicCategory,
            "Selecting a greyed category did not fall back");
    sidebar.setCategoryEnabled(kSidebarPlaylistCategory, true);
    require(category(sidebar, kSidebarPlaylistCategory)->isEnabled(), "A re-enabled category stays disabled");
    // ── eject and tag-fix state (dynamic properties) ──────────────────────
    require(!sidebar.ejectAvailable() && !eject->isEnabled(), "Eject starts available");
    sidebar.setEjectAvailable(true);
    require(eject->isEnabled() && eject->property("available").toBool(), "Eject availability was not stored");
    require(!sidebar.tagFixesAvailable() && !tag_fixes->isEnabled(), "Tag fixes start available");
    sidebar.setTagFixesAvailable(true);
    require(tag_fixes->isEnabled() && tag_fixes->property("available").toBool(),
            "Tag-fix availability was not stored");
    require(tag_fixes->text() == QString::fromUtf8("Tags vereinheitlichen"),
            "The tag-fix line does not use the reference label");
    sidebar.setTagFixCount(12, 3);
    require(sidebar.tagFixCount() == 12 && tag_fixes->property("count").toInt() == 12,
            "The tag-fix count was not stored");
    // The count sits in the badge, not in the wording: appended to one label it
    // ran past the sidebar width and lost its end.
    require(tag_badge->text() == QStringLiteral("(12)") && tag_badge->isVisible(),
            "The tag-fix count is not shown as the reference badge");
    require(tag_fixes->toolTip() == QString::fromUtf8("Normalisierbare Tag-Änderungen: 12 Felder bei 3 Titeln.") &&
                tag_badge->toolTip() == tag_fixes->toolTip(),
            "The tag-fix tooltip does not match the reference sentence");
    settle();
    // The badge keeps its room, so the wording next to it elides - the same trade
    // SidebarNavButton makes. What must never happen is a box smaller than its text.
    require(tag_fixes->sizeHint().width() <= tag_fixes->width() &&
                tag_badge->sizeHint().width() <= tag_badge->width(),
            "The tag-fix row asks for more room than it has");
    sidebar.setTagFixCount(1500, 1);
    require(tag_badge->text() == QStringLiteral("(999+)"),
            "A large tag-fix count is not capped like the reference badge");
    sidebar.setTagFixCount(-3, -1);
    require(sidebar.tagFixCount() == 0, "A negative tag-fix count was not clamped");
    require(!tag_badge->isVisible() && tag_badge->text().isEmpty() &&
                tag_fixes->text() == QString::fromUtf8("Tags vereinheitlichen") &&
                tag_fixes->toolTip() ==
                    QString::fromUtf8("iPod-kompatible Tag-Korrekturen für die gesamte Mediathek prüfen und anwenden."),
            "The cleared tag-fix state does not match the reference");

    // ── device block (sidebar.py:1086/1110) ───────────────────────────────
    auto* name = label(sidebar, "sidebarDeviceName");
    auto* detail = label(sidebar, "sidebarDeviceDetail");
    auto* summary = label(sidebar, "sidebarDeviceSummary");
    // The name elides against its narrow column; the full text stays in the tooltip
    // (sidebar.py:539-553), so both are checked.
    require(name->toolTip() == QString::fromUtf8("Kein Gerät verbunden") &&
                name->text().startsWith(QString::fromUtf8("Kein Gerät")),
            "The empty device block is not labelled");
    require(!detail->isVisible() && !summary->isVisible(), "The empty device block shows a model or a summary");
    sidebar.updateDeviceInfo("iPod", {}, 5, 0, 0, 25 * 60000);
    require(summary->text() == QStringLiteral("5 Titel · 25 Min."), "Short libraries were rounded down to zero hours");
    sidebar.updateDeviceInfo("iPod", {}, 5, 0, 0, 0);
    require(summary->text() == QStringLiteral("5 Titel"), "An unknown playtime was shown as zero hours");
    sidebar.updateDeviceInfo(QStringLiteral("Michaels iPod"), QStringLiteral("iPod classic (6th Gen)"),
                             1234, 100, 123456789, 5400000);
    settle();
    require(name->text() == QStringLiteral("Michaels iPod"), "The device name is not shown");
    require(name->toolTip() == QStringLiteral("Michaels iPod"), "The device name lost its tooltip");
    require(detail->isVisible() && detail->text() == QStringLiteral("iPod classic (6th Gen)"),
            "The device model is not shown");
    require(summary->isVisible() && summary->text() == QString::fromUtf8("1.234 Titel · 1,5 Stunden"),
            "The library summary does not match the reference format");
    require(sidebar.ejectAvailable(), "A connected device does not enable eject");

    // ── device card of the reference (sidebar.py:159-320, :970-1021) ───────
    auto* cover = sidebar.findChild<QLabel*>(QStringLiteral("sidebarCover"));
    auto* capacity = sidebar.findChild<QWidget*>(QStringLiteral("sidebarCapacity"));
    auto* select = sidebar.findChild<QPushButton*>(QStringLiteral("sidebarSelectDevice"));
    auto* sync = sidebar.findChild<QPushButton*>(QStringLiteral("sidebarSyncSettings"));
    auto* storage_value = sidebar.findChild<QLabel*>(QStringLiteral("sidebarStorageValue"));
    auto* database_value = sidebar.findChild<QLabel*>(QStringLiteral("sidebarDatabaseValue"));
    auto* storage_bar = sidebar.findChild<QProgressBar*>(QStringLiteral("sidebarStorageBar"));
    auto* database_bar = sidebar.findChild<QProgressBar*>(QStringLiteral("sidebarDatabaseBar"));
    auto* tech_toggle = sidebar.findChild<QToolButton*>(QStringLiteral("sidebarTechToggle"));
    auto* tech_details = sidebar.findChild<QScrollArea*>(QStringLiteral("sidebarTechDetails"));
    auto* rescan = sidebar.findChild<QPushButton*>(QStringLiteral("sidebarRescan"));
    require(cover && !cover->pixmap().isNull(),
            "The card lost the illustration of the reference (sidebar.py:159-164)");
    // Reference images.py: the model string resolves to a product photo per
    // Nano/Classic/Mini/Shuffle generation, unknown models use the placeholder.
    require(sidebar.deviceImageName() == QStringLiteral("iPod11-Silver.png"),
            "Classic 6th Gen did not resolve to its product photo");
    require(cover->property("ipodImage").toString() == QStringLiteral("iPod11-Silver.png"),
            "The cover did not record the resolved product photo");
    model_image_names_resolve_generations_with_placeholder_fallback();
    sidebar.updateDeviceInfo(QStringLiteral("Michaels iPod"), QStringLiteral("Unbekanntes Modell"),
                             1234, 100, 123456789, 5400000);
    require(sidebar.deviceImageName() == QStringLiteral("iPodGeneric.png") &&
                cover->property("ipodImage").toString() == QStringLiteral("iPodGeneric.png") &&
                !cover->pixmap().isNull(),
            "An unknown model did not fall back to the placeholder illustration");
    sidebar.updateDeviceInfo(QStringLiteral("Michaels iPod"), QStringLiteral("iPod classic (6th Gen)"),
                             1234, 100, 123456789, 5400000);
    require(sidebar.deviceImageName() == QStringLiteral("iPod11-Silver.png"),
            "Restoring the model did not restore its product photo");
    require(select && select->text() == QString::fromUtf8("Auswählen…") && sync &&
                sync->text() == QString::fromUtf8("Sync-Einstellungen…"),
            "The command group of the reference is missing (sidebar.py:988-1020)");
    // podcastDrag.py:11-36: the pane accepts drops and marks the row under the cursor.
    require(sidebar.acceptDrops(), "The sidebar does not accept drops");
    sidebar.setDropTarget(kSidebarAudiobookCategory);
    require(category(sidebar, kSidebarAudiobookCategory)->property("podsyncDropActive").toBool() &&
                !category(sidebar, kSidebarMusicCategory)->property("podsyncDropActive").toBool(),
            "setDropTarget does not mark only the row under the cursor");
    sidebar.setDropTarget(-1);
    require(!category(sidebar, kSidebarAudiobookCategory)->property("podsyncDropActive").toBool(),
            "setDropTarget did not clear the mark");
    // library_navigation.py:13 gates the sync entry with the device; :75-76 marks a
    // row from the View menu without reporting a category change.
    sidebar.setSyncSettingsAvailable(true);
    require(sync->isEnabled(), "The sync entry does not follow the device gate");
    sidebar.setSyncSettingsAvailable(false);
    require(!sync->isEnabled(), "The sync entry stays enabled without a device");
    reported.clear();
    sidebar.markCategory(kSidebarVideoCategory);
    require(sidebar.selectedCategory() == kSidebarVideoCategory && reported.empty() &&
                category(sidebar, kSidebarVideoCategory)->isChecked(),
            "markCategory reported a change or left the row unchecked");
    sidebar.markCategory(kSidebarMusicCategory);
    sidebar.setNavigationActive(false);
    sidebar.selectCategory(kSidebarMusicCategory);
    require(reported.size() == 1 && reported.back() == kSidebarMusicCategory,
            "Clicking the last device category from a PC page does not reactivate its view");
    sidebar.setNavigationActive(true);
    reported.clear();
    sidebar.selectCategory(kSidebarMusicCategory);
    require(tech_toggle && tech_details && tech_details->isHidden(),
            "The technical details do not start collapsed (sidebar.py:343)");
    require(capacity && capacity->isHidden(),
            "The capacity block starts visible without disk info (sidebar.py:319)");
    sidebar.setDeviceStorage(30ull * 1024 * 1024 * 1024, 27ull * 1024 * 1024 * 1024);
    sidebar.setDatabaseStorage(1024 * 1024, 32ull * 1024 * 1024, QStringLiteral("iTunesDB"));
    sidebar.setTechnicalValue(QStringLiteral("Model #"), QStringLiteral("MB029"));
    settle();
    require(capacity->isVisible(), "The capacity block stays hidden although disk info arrived");
    require(storage_value->text() == QString::fromUtf8("27 GB frei") && storage_bar->value() == 10,
            "The storage meter does not quote the reference (sidebar.py:731)");
    require(database_value->text() == QString::fromUtf8("3% belegt") && database_bar->isVisible(),
            "The database meter does not quote the reference (sidebar.py:815)");
    for (const auto theme : {style::Theme::dark, style::Theme::light, style::Theme::dark}) {
        style::apply_theme(&sidebar, theme); settle();
        auto* manage = sidebar.findChild<QPushButton*>(QStringLiteral("storageManageButton"));
        const auto bottom = database_bar->mapTo(manage, QPoint(0, database_bar->height()));
        require(bottom.y() <= manage->height(),
                "A theme change clips the database storage meter inside its button");
    }
    require(sidebar.technicalValue(QStringLiteral("Model #")) == QStringLiteral("MB029"),
            "A technical row did not take its value (sidebar.py:596)");
    tech_toggle->click();
    settle();
    require(sidebar.technicalDetailsExpanded() && tech_details->isVisible() && rescan->isVisible(),
            "The technical details do not expand (sidebar.py:521-529)");
    tech_toggle->click();
    require(!sidebar.technicalDetailsExpanded() && tech_details->isHidden(),
            "The technical details do not collapse again");
    sidebar.retranslate(true);
    require(storage_value->text() == QStringLiteral("27 GB free") &&
                database_value->text() == QStringLiteral("3% used"),
            "The meters do not follow the language");
    sidebar.retranslate(false);
    require(storage_value->text() == QString::fromUtf8("27 GB frei"),
            "Switching back to German did not rebuild the storage meter");
    sidebar.clearDeviceInfo();
    settle();
    require(capacity->isHidden() && storage_value->text() == QString::fromUtf8("—") &&
                database_value->text() == QString::fromUtf8("—") &&
                sidebar.technicalValue(QStringLiteral("Model #")) == QString::fromUtf8("—"),
            "Clearing the device leaves meters or technical rows behind (sidebar.py:1110-1118)");
    // Clearing the card also disables the tag-fix row (sidebar.py:1110-1118); the
    // earlier section left it available, so the following checks get that state back.
    sidebar.setTagFixesAvailable(true);
    sidebar.updateDeviceInfo(QStringLiteral("Michaels iPod"), QStringLiteral("iPod classic (6th Gen)"),
                             1234, 100, 123456789, 5400000);
    settle();

    // ── language switch rebuilds every label from the stored state ────────
    sidebar.retranslate(true);
    require(category(sidebar, kSidebarMusicCategory)->text() == QStringLiteral("Music") &&
                category(sidebar, kSidebarPodcastCategory)->text() == QStringLiteral("Podcasts") &&
                category(sidebar, kSidebarAudiobookCategory)->text() == QStringLiteral("Audiobooks") &&
                category(sidebar, kSidebarSeriesCategory)->text() == QStringLiteral("TV Shows") &&
                category(sidebar, kSidebarMovieCategory)->text() == QStringLiteral("Movies") &&
                category(sidebar, kSidebarVideoCategory)->text() == QStringLiteral("Videos") &&
                category(sidebar, kSidebarPlaylistCategory)->text() == QStringLiteral("Playlists"),
            "The English category labels are missing");
    require(eject->text() == QStringLiteral("Eject") && eject->toolTip() == QStringLiteral("Safely eject iPod"),
            "The English eject line is missing");
    require(summary->text() == QStringLiteral("1,234 tracks · 1.5 hours") &&
                tag_fixes->text() == QStringLiteral("Normalize tags"),
            "The English library summary is missing");
    require(name->text() == QStringLiteral("Michaels iPod") && eject->isEnabled() && tag_fixes->isEnabled(),
            "The language switch dropped the stored state");
    sidebar.retranslate(false);
    require(category(sidebar, kSidebarMusicCategory)->text() == QString::fromUtf8("Musik") &&
                eject->text() == QString::fromUtf8("Auswerfen") &&
                summary->text() == QString::fromUtf8("1.234 Titel · 1,5 Stunden"),
            "Switching back to German did not rebuild the labels");

    // ── save indicator (sidebar.py:856) ───────────────────────────────────
    sidebar.show_save_indicator(QStringLiteral("saving"));
    settle();
    require(save->isVisible() && save->text() == QString::fromUtf8("Wird gespeichert…") &&
                sidebar.saveState() == QStringLiteral("saving"),
            "The saving state is not shown");
    sidebar.show_save_indicator(QStringLiteral("saved"));
    require(save->text() == QString::fromUtf8("✓ Gespeichert"), "The saved state is not shown");
    sidebar.retranslate(true);
    require(save->text() == QStringLiteral("✓ Saved"), "The English saved state is missing");
    sidebar.retranslate(false);
    sidebar.show_save_indicator(QStringLiteral("error"));
    require(save->text() == QString::fromUtf8("⚠ Speichern fehlgeschlagen"), "The error state is not shown");
    // The reference hides "saved" after 2500 ms and "error" after 4000 ms; the
    // timers are not awaited here so the test stays fast.
    sidebar.show_save_indicator(QStringLiteral("unknown"));
    require(save->text() == QString::fromUtf8("⚠ Speichern fehlgeschlagen"),
            "An unknown save state changed the label");

    // ── clear, reset and the device-less state (sidebar.py:1110/1214) ─────
    sidebar.clearDeviceInfo();
    settle();
    // The narrower name column elides the text; the reference keeps the full text in
    // the tooltip (sidebar.py:539-553), so the check reads both.
    require(name->toolTip() == QString::fromUtf8("Kein Gerät verbunden") &&
                name->text().startsWith(QString::fromUtf8("Kein Gerät")) && !detail->isVisible() &&
                !summary->isVisible(),
            (std::string("Clearing the device block left reference state behind: ") +
             name->text().toStdString()).c_str());
    require(!save->isVisible() && !sidebar.ejectAvailable() && !sidebar.tagFixesAvailable() &&
                sidebar.tagFixCount() == 0,
            "Clearing the device block left the state lines behind");
    require(category(sidebar, kSidebarVideoCategory)->isVisible() &&
                category(sidebar, kSidebarPodcastCategory)->isVisible() &&
                category(sidebar, kSidebarPlaylistCategory)->isVisible(),
            "Clearing the device block did not restore the capability gates");
    sidebar.selectCategory(kSidebarPlaylistCategory);
    reported.clear();
    sidebar.resetLibraryCategory();
    require(reported.size() == 1 && reported.back() == kSidebarMusicCategory &&
                sidebar.selectedCategory() == kSidebarMusicCategory,
            "resetLibraryCategory did not report the default category");
    sidebar.resetLibraryCategory();
    require(reported.size() == 2, "resetLibraryCategory did not report the already selected default");
    sidebar.hide();
}

void tag_fix_row_is_clickable() {
    // sidebar.py:1032: the tag-fix row opens the normalizer. The row is a QLabel,
    // so it reports through the event filter; a click on an unavailable row must
    // do nothing.
    Sidebar sidebar(false);
    sidebar.resize(288, 720);
    sidebar.show();
    settle();
    int activations = 0;
    sidebar.tag_fixes_activated = [&activations] { ++activations; };
    auto* row = sidebar.findChild<QLabel*>(QStringLiteral("sidebarTagFixes"));
    require(row != nullptr, "The sidebar has no tag-fix row");
    const QPointF at(row->width() / 2.0, row->height() / 2.0);
    QMouseEvent click(QEvent::MouseButtonRelease, at, at, Qt::LeftButton, Qt::LeftButton,
                            Qt::NoModifier);
    sidebar.setTagFixesAvailable(false);
    QApplication::sendEvent(row, &click);
    require(activations == 0, "An unavailable tag-fix row reacted to a click");
    sidebar.setTagFixesAvailable(true);
    sidebar.setTagFixCount(3, 2);
    QApplication::sendEvent(row, &click);
    require(activations == 1, "The tag-fix row does not open the normalizer");
    require(row->cursor().shape() == Qt::PointingHandCursor,
            "The tag-fix row does not look clickable");
    // The badge is part of the row, so its own click opens the normalizer too
    // (sidebar.py:1032 has one button with one badge).
    auto* badge = sidebar.findChild<QLabel*>(QStringLiteral("sidebarTagFixesBadge"));
    require(badge != nullptr && badge->isVisible(),
            "The tag-fix count is missing from the clickable row");
    const QPointF badge_at(badge->width() / 2.0, badge->height() / 2.0);
    QMouseEvent badge_click(QEvent::MouseButtonRelease, badge_at, badge_at, Qt::LeftButton,
                            Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(badge, &badge_click);
    require(activations == 2 && badge->cursor().shape() == Qt::PointingHandCursor,
            "A click on the tag-fix count does not open the normalizer");
    sidebar.hide();
}

} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    try {
        model_image_names_resolve_generations_with_placeholder_fallback();
        checks();
        tag_fix_row_is_clickable();
        std::cout << "Validated the sidebar structure, categories, callbacks, state lines and "
                     "languages, plus the clickable tag-fix row\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}


