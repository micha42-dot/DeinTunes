// SPDX-License-Identifier: MIT
// Structure and state of the ported sidebar against the retained reference
// (native/src/iopenpod/gui/widgets/sidebar.py). Checked here: object names,
// category visibility and fallback, the category callback, the eject and
// tag-fix state, the save indicator, the device block and the language switch.
#include "sidebar.hpp"
#include <QApplication>
#include <QEventLoop>
#include <QLabel>
#include <QPushButton>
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
    auto* eject = label(sidebar, "sidebarEject");
    auto* tag_fixes = label(sidebar, "sidebarTagFixes");
    auto* save = label(sidebar, "sidebarSave");
    require(!save->isVisible(), "The save indicator starts visible");

    // ── German labels of the reference order ──────────────────────────────
    const char* german[] = {"Gerät", "Musik", "Videos", "Podcasts", "Fotos"};
    for (int index = 0; index < kSidebarCategoryCount; ++index)
        require(category(sidebar, index)->text() == QString::fromUtf8(german[index]),
                "A category label does not match the reference order");
    require(eject->text() == QString::fromUtf8("Auswerfen"), "The eject line is not labelled like the reference");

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
    sidebar.selectCategory(kSidebarPodcastCategory, true);
    require(reported.size() == 2 && reported.back() == kSidebarPodcastCategory,
            "force_emit did not repeat the current category");
    sidebar.selectCategory(kSidebarPodcastCategory);
    require(reported.size() == 2, "Re-selecting the same category reported it without force_emit");
    // An unknown index falls back to the first visible row (sidebar.py:1145).
    sidebar.selectCategory(kSidebarCategoryCount + 3);
    require(reported.size() == 3 && reported.back() == kSidebarMusicCategory,
            "An unknown category did not fall back to the music category");
    sidebar.selectCategory(kSidebarDeviceCategory);
    require(reported.size() == 4 && reported.back() == kSidebarDeviceCategory,
            "The device category is not selectable");

    // ── capability gates (sidebar.py:1179/1193/1206) ──────────────────────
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
    sidebar.setPhotoVisible(false);
    require(!category(sidebar, kSidebarPhotoCategory)->isVisible() && !sidebar.photoVisible(),
            "A hidden photo category stays visible");
    sidebar.setPhotoVisible(true);
    require(category(sidebar, kSidebarPhotoCategory)->isVisible(), "A shown photo category stays hidden");

    // ── a row that exists but is not built yet stays visible and disabled ─
    sidebar.selectCategory(kSidebarPhotoCategory);
    require(reported.back() == kSidebarPhotoCategory, "The photo category is not selectable");
    sidebar.setCategoryEnabled(kSidebarPhotoCategory, false);
    require(category(sidebar, kSidebarPhotoCategory)->isVisible() &&
                !category(sidebar, kSidebarPhotoCategory)->isEnabled(),
            "A disabled category must stay visible");
    require(reported.back() == kSidebarMusicCategory, "A disabled category kept the selection");
    sidebar.setCategoryEnabled(kSidebarPhotoCategory, true);
    require(category(sidebar, kSidebarPhotoCategory)->isEnabled(), "A re-enabled category stays disabled");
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
    require(tag_fixes->text() == QString::fromUtf8("Tags vereinheitlichen (12)"),
            "The tag-fix count is not shown");
    require(tag_fixes->toolTip() == QString::fromUtf8("Normalisierbare Tag-Änderungen: 12 fields bei 3 tracks."),
            "The tag-fix tooltip does not match the reference sentence");
    sidebar.setTagFixCount(1500, 1);
    require(tag_fixes->text() == QString::fromUtf8("Tags vereinheitlichen (999+)"),
            "A large tag-fix count is not capped like the reference badge");
    sidebar.setTagFixCount(-3, -1);
    require(sidebar.tagFixCount() == 0, "A negative tag-fix count was not clamped");
    require(tag_fixes->text() == QString::fromUtf8("Tags vereinheitlichen") &&
                tag_fixes->toolTip() ==
                    QString::fromUtf8("iPod-kompatible Tag-Korrekturen für die gesamte Mediathek prüfen und anwenden."),
            "The cleared tag-fix state does not match the reference");

    // ── device block (sidebar.py:1086/1110) ───────────────────────────────
    auto* name = label(sidebar, "sidebarDeviceName");
    auto* detail = label(sidebar, "sidebarDeviceDetail");
    auto* summary = label(sidebar, "sidebarDeviceSummary");
    require(name->text() == QString::fromUtf8("Kein Gerät verbunden"), "The empty device block is not labelled");
    require(!detail->isVisible() && !summary->isVisible(), "The empty device block shows a model or a summary");
    sidebar.updateDeviceInfo(QStringLiteral("Michaels iPod"), QStringLiteral("iPod classic (6th Gen)"),
                             1234, 100, 123456789, 5400000);
    settle();
    require(name->text() == QStringLiteral("Michaels iPod"), "The device name is not shown");
    require(name->toolTip() == QStringLiteral("Michaels iPod"), "The device name lost its tooltip");
    require(detail->isVisible() && detail->text() == QStringLiteral("iPod classic (6th Gen)"),
            "The device model is not shown");
    require(summary->isVisible() && summary->text() == QString::fromUtf8("1,234 Titel · 1.5 Stunden"),
            "The library summary does not match the reference format");
    require(sidebar.ejectAvailable(), "A connected device does not enable eject");

    // ── language switch rebuilds every label from the stored state ────────
    sidebar.retranslate(true);
    require(category(sidebar, kSidebarDeviceCategory)->text() == QStringLiteral("Device") &&
                category(sidebar, kSidebarMusicCategory)->text() == QStringLiteral("Music") &&
                category(sidebar, kSidebarVideoCategory)->text() == QStringLiteral("Videos") &&
                category(sidebar, kSidebarPodcastCategory)->text() == QStringLiteral("Podcasts") &&
                category(sidebar, kSidebarPhotoCategory)->text() == QStringLiteral("Photos"),
            "The English category labels are missing");
    require(eject->text() == QStringLiteral("Eject") && eject->toolTip() == QStringLiteral("Safely eject iPod"),
            "The English eject line is missing");
    require(summary->text() == QStringLiteral("1,234 tracks · 1.5 hours"),
            "The English library summary is missing");
    require(name->text() == QStringLiteral("Michaels iPod") && eject->isEnabled() && tag_fixes->isEnabled(),
            "The language switch dropped the stored state");
    sidebar.retranslate(false);
    require(category(sidebar, kSidebarMusicCategory)->text() == QString::fromUtf8("Musik") &&
                eject->text() == QString::fromUtf8("Auswerfen") &&
                summary->text() == QString::fromUtf8("1,234 Titel · 1.5 Stunden"),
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
    require(name->text() == QString::fromUtf8("Kein Gerät verbunden") && !detail->isVisible() &&
                !summary->isVisible(),
            "Clearing the device block left reference state behind");
    require(!save->isVisible() && !sidebar.ejectAvailable() && !sidebar.tagFixesAvailable() &&
                sidebar.tagFixCount() == 0,
            "Clearing the device block left the state lines behind");
    require(category(sidebar, kSidebarVideoCategory)->isVisible() &&
                category(sidebar, kSidebarPodcastCategory)->isVisible() &&
                category(sidebar, kSidebarPhotoCategory)->isVisible(),
            "Clearing the device block did not restore the capability gates");
    sidebar.selectCategory(kSidebarPhotoCategory);
    reported.clear();
    sidebar.resetLibraryCategory();
    require(reported.size() == 1 && reported.back() == kSidebarMusicCategory &&
                sidebar.selectedCategory() == kSidebarMusicCategory,
            "resetLibraryCategory did not report the default category");
    sidebar.resetLibraryCategory();
    require(reported.size() == 2, "resetLibraryCategory did not report the already selected default");
    sidebar.hide();
}

} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    try {
        checks();
        std::cout << "Validated the sidebar structure, categories, callbacks, state lines and languages\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}


