// SPDX-License-Identifier: MIT
// The library sync policy layer and its read-only review: modes, folder
// normalization, device keys, the policy store, the folder inventory with its
// session baseline, the metadata matcher and the review copy.
// Reference: application/sync_policy.py, application/sync_review_model.py,
// gui/syncSummary.py, gui/syncConfirmation.py.
#include "library_sync.hpp"
#include "library_sync_exec.hpp"
#include "sync_plan.hpp"
#include "sync_policy.hpp"
#include "sync_review.hpp"
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace deintunes::desktop::qt;

namespace {

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

void write_file(const QString& path, int bytes) {
    require(QDir().mkpath(QFileInfo(path).absolutePath()), "cannot create " + path.toStdString());
    QFile file(path);
    require(file.open(QIODevice::WriteOnly), "cannot write " + path.toStdString());
    file.write(QByteArray(bytes, 'x'));
    file.close();
}

void check_modes() {
    require(sync_mode_name(SyncMode::mirror) == "mirror", "the mirror mode lost its name");
    require(parse_sync_mode("SESSION").value_or(SyncMode::manual) == SyncMode::session,
            "a mode is not parsed case-insensitively");
    require(!parse_sync_mode("rules").has_value(), "a music policy accepted the podcast mode");
    require(podcast_mode_name(PodcastMode::rules) == "rules", "the podcast mode lost its name");
    require(parse_podcast_mode("rules").value_or(PodcastMode::manual) == PodcastMode::rules,
            "the podcast rules mode is not parsed");
    require(!parse_podcast_mode("auto").has_value(), "an unknown mode was accepted");
}

void check_media_folders() {
    // media_folders.py:20-32 and :153-170.
    require(media_type_order() == QStringList({"music", "video", "photo", "playlists"}),
            "the media type order differs from the reference");
    require(normalize_media_types(QStringList{"Audio", "songs", "music", "IMAGES"}) ==
                QStringList({"music", "photo"}),
            "the media type aliases are not resolved and deduplicated");
    require(normalize_media_types(QString("movie")) == QStringList({"video"}),
            "a single media type string is not understood");

    const auto base = QDir::tempPath() + "/deintunes-sync-policy";
    QDir(base).removeRecursively();
    QDir().mkpath(base);
    QJsonArray entries;
    entries.append(QJsonObject{});
    entries.append(QStringLiteral("old-list-form"));
    QJsonObject object;
    object.insert(QStringLiteral("directory"), base);
    object.insert(QStringLiteral("recurse"), QStringLiteral("no"));
    object.insert(QStringLiteral("media_types"), QStringLiteral("Music"));
    entries.append(object);
    QJsonObject duplicate;
    duplicate.insert(QStringLiteral("directory"), base + "/./");
    entries.append(duplicate);
    QJsonObject empty;
    empty.insert(QStringLiteral("directory"), QStringLiteral("   "));
    entries.append(empty);

    const auto normalized = normalize_media_folder_entries(entries);
    require(normalized.size() == 2, "the folder entries were not deduplicated");
    require(normalized[0].directory == "old-list-form" && normalized[0].recurse,
            "the reference's old string list is not understood");
    require(normalized[0].mediaTypes == media_type_order(),
            "an entry without media types lost the default");
    require(!normalized[1].recurse, "the stored recurse=\"no\" was ignored");
    require(normalized[1].mediaTypes == QStringList({"music"}),
            "the stored media type was not normalized");
    require(normalize_media_folder_entries(media_folder_entries_to_settings(normalized)).size() == 2,
            "the settings round trip lost an entry");
    QDir(base).removeRecursively();
}
void check_policy_document() {
    DeviceSyncPolicy policy;
    policy.music = SyncMode::mirror;
    policy.podcasts = PodcastMode::rules;
    MediaFolderEntry entry;
    entry.directory = QDir::tempPath();
    entry.recurse = false;
    entry.mediaTypes = QStringList{"music"};
    policy.folders.push_back(entry);
    const auto restored = DeviceSyncPolicy::from_json(policy.to_json());
    require(restored.music == SyncMode::mirror, "the music mode was not restored");
    require(restored.podcasts == PodcastMode::rules, "the podcast mode was not restored");
    require(restored.folders.size() == 1 && !restored.folders[0].recurse,
            "the stored folder was not restored");
    // An empty document is the reference's fully manual default.
    const auto empty = DeviceSyncPolicy::from_json(QJsonObject{});
    require(empty.music == SyncMode::manual && empty.podcasts == PodcastMode::manual &&
                empty.folders.empty(),
            "the default policy is not manual");
}

void check_device_key() {
    QString error;
    require(policy_device_key(QStringLiteral(" 00A1B2 "), QStringLiteral("SERIAL"),
                              QStringLiteral("E:\\"), error) == QStringLiteral("firewire_guid:00a1b2"),
            "the firewire GUID does not win");
    require(error.isEmpty(), "a valid key reported an error");
    require(policy_device_key(QString{}, QStringLiteral(" SN123 "), QStringLiteral("E:\\"), error) ==
                QStringLiteral("serial:sn123"),
            "the serial number is not the fallback");
    require(policy_device_key(QString{}, QString{}, QStringLiteral("V1"), error) ==
                QStringLiteral("volume:V1"),
            "the volume key is not the last fallback");
    require(policy_device_key(QString{}, QStringLiteral("  "), QString{}, error).isEmpty() &&
                !error.isEmpty(),
            "a device without identity was accepted");
    require(error.contains(QStringLiteral("Gerätekennung")), "the refusal does not explain itself");
}

void check_store() {
    const auto base = QDir::tempPath() + "/deintunes-sync-policy-store";
    QDir(base).removeRecursively();
    SyncPolicyStore store(base + "/sync-policies.sqlite3");
    QString error;
    require(store.open(error), "the policy store did not open: " + error.toStdString());

    // An unknown device keeps the manual default (sync_policy.py:59-65).
    const auto missing = store.get(QStringLiteral("serial:unknown"));
    require(missing.music == SyncMode::manual && missing.folders.empty(),
            "an unknown device returned a policy");

    DeviceSyncPolicy policy;
    policy.music = SyncMode::session;
    policy.podcasts = PodcastMode::mirror;
    MediaFolderEntry entry;
    entry.directory = base + "/music";
    entry.mediaTypes = QStringList{"music"};
    policy.folders.push_back(entry);
    require(store.save(QStringLiteral("serial:one"), policy, error),
            "the policy was not saved: " + error.toStdString());
    const auto loaded = store.get(QStringLiteral("serial:one"));
    require(loaded.music == SyncMode::session && loaded.podcasts == PodcastMode::mirror,
            "the saved modes did not survive");
    require(loaded.folders.size() == 1 && loaded.folders[0].directory == base + "/music",
            "the saved folder did not survive");

    // Saving again replaces the row instead of adding one.
    policy.music = SyncMode::mirror;
    require(store.save(QStringLiteral("serial:one"), policy, error), "the policy was not updated");
    require(store.get(QStringLiteral("serial:one")).music == SyncMode::mirror,
            "the second save did not replace the first");
    // A second device with the same folder keeps one entry in the union.
    require(store.save(QStringLiteral("serial:two"), policy, error), "the second policy failed");
    require(store.all_folders() == QStringList({base + "/music"}),
            "all_folders did not deduplicate the union");
    require(!store.save(QString{}, policy, error) && !error.isEmpty(),
            "a policy without a device key was stored");
    store.close();
    require(!store.opened(), "the store did not close");
    QDir(base).removeRecursively();
}


void check_inventory() {
    const auto base = QDir::tempPath() + "/deintunes-sync-inventory";
    QDir(base).removeRecursively();
    write_file(base + "/top.mp3", 10);
    write_file(base + "/notes.txt", 4);
    write_file(base + "/sub/one.flac", 20);
    write_file(base + "/sub/two.m4a", 30);
    write_file(base + "/sub/skip.m3u", 2);

    MediaFolderEntry entry;
    entry.directory = base;
    entry.recurse = true;
    AudioInventory found;
    QString error;
    require(scan_audio({entry}, false, found, error), "the scan failed: " + error.toStdString());
    require(found.size() == 3, "the scan did not find the three audio files");
    require(found.files[0].endsWith("one.flac"), "the inventory is not sorted");

    // media_folders.py:recurse == false keeps the scan flat.
    entry.recurse = false;
    require(scan_audio({entry}, false, found, error), "the flat scan failed");
    require(found.size() == 1 && found.files[0].endsWith("top.mp3"),
            "the flat scan descended into a subfolder");

    // sync_policy.py:89-94 — an unreachable source is an error unless allowed.
    MediaFolderEntry missing;
    missing.directory = base + "/gone";
    require(!scan_audio({missing}, false, found, error), "a missing folder was accepted");
    require(error.contains(QStringLiteral("nicht erreichbar")),
            "the missing folder message differs from the reference");
    require(scan_audio({missing}, true, found, error) && found.empty(),
            "missing_ok did not skip the folder");

    // A file instead of a folder is refused, not silently empty.
    MediaFolderEntry file;
    file.directory = base + "/top.mp3";
    require(!scan_audio({file}, false, found, error), "a plain file was accepted as a folder");
    QDir(base).removeRecursively();
}

void check_session() {
    const auto base = QDir::tempPath() + "/deintunes-sync-session";
    QDir(base).removeRecursively();
    write_file(base + "/first.mp3", 10);

    MediaFolderEntry entry;
    entry.directory = base;
    entry.recurse = true;
    QString error;
    SessionInventory session;

    // A folder without a baseline is refused (sync_policy.py:126-127).
    AudioInventory added;
    require(!session.additions({entry}, false, added, error),
            "an unobserved folder was accepted");
    require(error.contains(QStringLiteral("Sitzungsbeginn")),
            "the session refusal differs from the reference");
    require(session.observe({entry}, false, error),
            "the baseline was not recorded: " + error.toStdString());
    require(session.observed(base, true), "the baseline is not reported");
    require(session.additions({entry}, false, added, error) && added.empty(),
            "the baseline already contains a new file");

    write_file(base + "/second.mp3", 12);
    require(session.additions({entry}, false, added, error), "the second scan failed");
    require(added.size() == 1 && added.files[0].endsWith("second.mp3"),
            "the session did not report the new file");
    // Two configured folders can overlap (a folder and one of its subfolders, or the
    // same folder listed twice). The session baseline is per folder, so the same new file
    // is seen through both of them - it must be reported once, or the sync adds the same
    // file twice and the device shows the title twice.
    {
        MediaFolderEntry sub;
        sub.directory = base + "/sub";
        sub.recurse = true;
        write_file(base + "/sub/third.mp3", 14);
        // A fresh baseline over both folders, so only the file below counts as new.
        session.clear();
        require(session.observe({entry, sub}, false, error),
                "the overlapping baselines were not recorded: " + error.toStdString());
        write_file(base + "/sub/fourth.mp3", 16);
        AudioInventory overlapping;
        require(session.additions({entry, sub}, false, overlapping, error),
                "the overlapping scan failed");
        require(overlapping.size() == 1 && overlapping.files[0].endsWith("fourth.mp3"),
                "an overlapping folder reported the same new file " +
                    std::to_string(overlapping.size()) + " times");
    }
    session.clear();
    require(!session.observed(base, true), "clear kept the baseline");
    QDir(base).removeRecursively();
}

void check_review() {
    const auto base = QDir::tempPath() + "/deintunes-sync-review";

    PcTrackFacts matched;
    matched.path = base + "/Lied.mp3";
    matched.title = QStringLiteral("Lied");
    matched.artist = QStringLiteral("Band");
    matched.album = QStringLiteral("Album");
    matched.trackNumber = 1;
    matched.discNumber = 1;
    matched.year = 2020;
    matched.durationMs = 180000;
    matched.bytes = 1000;

    PcTrackFacts fresh;
    fresh.path = base + "/Neu.mp3";
    fresh.title = QStringLiteral("Neu");
    fresh.artist = QStringLiteral("Band");
    fresh.album = QStringLiteral("Album");
    fresh.bytes = 500;

    PcTrackFacts renamed;
    renamed.path = base + "/Umbenannt.mp3";
    renamed.title = QStringLiteral("Neuer Titel");
    renamed.artist = QStringLiteral("Band");
    renamed.album = QStringLiteral("Album");
    renamed.trackNumber = 3;
    renamed.bytes = 800;

    DeviceTrackFacts row_matched;
    row_matched.trackId = 11;
    row_matched.title = QStringLiteral("Lied");
    row_matched.artist = QStringLiteral("Band");
    row_matched.album = QStringLiteral("Album");
    row_matched.trackNumber = 1;
    row_matched.discNumber = 1;
    row_matched.year = 2020;
    row_matched.durationMs = 180000;
    row_matched.bytes = 900;
    row_matched.location = QStringLiteral(":iPod_Control:Music:F00:Lied.mp3");

    DeviceTrackFacts row_gone;
    row_gone.trackId = 12;
    row_gone.title = QStringLiteral("Alt");
    row_gone.artist = QStringLiteral("Band");
    row_gone.album = QStringLiteral("Album");
    row_gone.bytes = 700;
    row_gone.location = QStringLiteral(":iPod_Control:Music:F00:Alt.mp3");

    DeviceTrackFacts row_podcast;
    row_podcast.trackId = 13;
    row_podcast.mediaType = 4;
    row_podcast.title = QStringLiteral("Folge");
    row_podcast.location = QStringLiteral(":iPod_Control:Music:F00:Folge.mp3");

    DeviceTrackFacts row_rename;
    row_rename.trackId = 14;
    row_rename.title = QStringLiteral("Alter Titel");
    row_rename.artist = QStringLiteral("Band");
    row_rename.album = QStringLiteral("Album");
    row_rename.trackNumber = 3;
    row_rename.bytes = 800;
    row_rename.location = QStringLiteral(":iPod_Control:Music:F00:Umbenannt.mp3");

    // existing_track_matcher.py:27-83 — the field weights.
    require(score_pc_to_ipod_track(matched, row_matched) == 134,
            "the metadata score does not follow the reference weights");

    const auto review = build_library_review({matched, fresh, renamed},
                                             {row_matched, row_gone, row_podcast, row_rename},
                                             SyncMode::mirror);
    require(review.pcTracks == 3 && review.deviceTracks == 4, "the review counts are wrong");
    require(review.matched == 2, "the review did not match the two known rows");
    require(review.count(SyncAction::add) == 1, "the new file is not an addition");
    require(review.count(SyncAction::remove) == 1, "the mirror did not remove the missing row");
    require(review.count(SyncAction::update_file) == 1, "the size change is not a file update");
    require(review.count(SyncAction::update_metadata) == 1,
            "the title change is not a metadata update");
    require(review.countMedia("podcast") == 0, "a podcast row was proposed for removal");

    // Both the filename and the metadata match, but neither a podcast nor
    // an audiobook may be offered as a replacement target for this song.
    for (const auto type : {4U, 8U}) {
        auto other = row_matched;
        other.mediaType = type;
        const auto mixed = build_library_review({matched}, {other}, SyncMode::mirror);
        require(mixed.matched == 0 && mixed.count(SyncAction::add) == 1 &&
                    !mixed.hasDestructive() && plan_library_sync_actions(mixed).remove_track_ids.empty(),
                "a music file would have overwritten a different media type");
    }
}


void check_review_copy() {
    const auto base = QDir::tempPath() + "/deintunes-sync-copy";
    PcTrackFacts matched;
    matched.path = base + "/Lied.mp3";
    matched.title = QStringLiteral("Lied");
    matched.artist = QStringLiteral("Band");
    matched.album = QStringLiteral("Album");
    matched.bytes = 1000;
    PcTrackFacts fresh;
    fresh.path = base + "/Neu.mp3";
    fresh.title = QStringLiteral("Neu");
    fresh.artist = QStringLiteral("Band");
    fresh.album = QStringLiteral("Album");
    fresh.bytes = 500;
    PcTrackFacts renamed;
    renamed.path = base + "/Umbenannt.mp3";
    renamed.title = QStringLiteral("Neuer Titel");
    renamed.artist = QStringLiteral("Band");
    renamed.album = QStringLiteral("Album");
    renamed.trackNumber = 3;
    renamed.bytes = 800;

    DeviceTrackFacts row_matched;
    row_matched.trackId = 11;
    row_matched.title = QStringLiteral("Lied");
    row_matched.artist = QStringLiteral("Band");
    row_matched.album = QStringLiteral("Album");
    row_matched.bytes = 900;
    DeviceTrackFacts row_gone;
    row_gone.trackId = 12;
    row_gone.title = QStringLiteral("Alt");
    row_gone.artist = QStringLiteral("Band");
    row_gone.album = QStringLiteral("Album");
    row_gone.bytes = 700;
    DeviceTrackFacts row_rename;
    row_rename.trackId = 14;
    row_rename.title = QStringLiteral("Alter Titel");
    row_rename.artist = QStringLiteral("Band");
    row_rename.album = QStringLiteral("Album");
    row_rename.trackNumber = 3;
    row_rename.bytes = 800;

    const auto review = build_library_review({matched, fresh, renamed},
                                             {row_matched, row_gone, row_rename},
                                             SyncMode::mirror);
    const auto german = review_summary(review, false);
    require(german.contains(QStringLiteral(
                "Sync-Vorschau: 2 zugeordnet, 3 auf dem PC, 3 auf dem iPod")),
            "the German summary header differs: " + german.toStdString());
    require(german.contains(QStringLiteral("Titel hinzufügen: 1 (500.0 B)")),
            "the German additions row differs: " + german.toStdString());
    require(german.contains(QStringLiteral("Titel löschen: 1 (700.0 B)")),
            "the German removals row differs");
    require(german.contains(QStringLiteral("Audiodateien ersetzen: 1 (1000.0 B)")),
            "the German replace row differs");
    require(german.contains(QStringLiteral("Metadaten ändern: 1")),
            "the German metadata row differs");
    const auto english = review_summary(review, true);
    require(english.contains(QStringLiteral(
                "Sync preview: 2 matched, 3 on the PC, 3 on the iPod")) &&
                english.contains(QStringLiteral("Add titles: 1")) &&
                english.contains(QStringLiteral("Delete titles: 1")),
            "the English summary differs: " + english.toStdString());
}



void check_review_rows() {
    const auto base = QDir::tempPath() + "/deintunes-sync-rows";
    PcTrackFacts matched;
    matched.path = base + "/Lied.mp3";
    matched.title = QStringLiteral("Lied");
    matched.artist = QStringLiteral("Band");
    matched.album = QStringLiteral("Album");
    matched.bytes = 1000;
    PcTrackFacts fresh;
    fresh.path = base + "/Neu.mp3";
    fresh.title = QStringLiteral("Neu");
    fresh.artist = QStringLiteral("Band");
    fresh.album = QStringLiteral("Album");
    fresh.bytes = 500;
    PcTrackFacts renamed;
    renamed.path = base + "/Umbenannt.mp3";
    renamed.title = QStringLiteral("Neuer Titel");
    renamed.artist = QStringLiteral("Band");
    renamed.album = QStringLiteral("Album");
    renamed.trackNumber = 3;
    renamed.bytes = 800;
    DeviceTrackFacts row_matched;
    row_matched.trackId = 11;
    row_matched.title = QStringLiteral("Lied");
    row_matched.artist = QStringLiteral("Band");
    row_matched.album = QStringLiteral("Album");
    row_matched.bytes = 900;
    DeviceTrackFacts row_gone;
    row_gone.trackId = 12;
    row_gone.title = QStringLiteral("Alt");
    row_gone.artist = QStringLiteral("Band");
    row_gone.album = QStringLiteral("Album");
    row_gone.bytes = 700;
    DeviceTrackFacts row_rename;
    row_rename.trackId = 14;
    row_rename.title = QStringLiteral("Alter Titel");
    row_rename.artist = QStringLiteral("Band");
    row_rename.album = QStringLiteral("Album");
    row_rename.trackNumber = 3;
    row_rename.bytes = 800;

    const auto review = build_library_review({matched, fresh, renamed},
                                             {row_matched, row_gone, row_rename},
                                             SyncMode::mirror);
    require(review_destructive_actions(review, false) ==
                QStringList({QStringLiteral("Titel löschen: 1"),
                             QStringLiteral("Audiodateien ersetzen: 1")}),
            "the destructive actions differ from syncConfirmation.py");
    require(review.hasDestructive(), "the review hides its destructive rows");

    const auto lines = review_lines(review, true);
    require(lines.size() == 4, "the review list lost a row");
    require(lines[0] == QStringLiteral("Add: Band — Neu (500.0 B) — Neu.mp3"),
            "the addition line differs: " + lines[0].toStdString());
    require(lines[2].startsWith(QStringLiteral("Replace file: Band — Lied")),
            "the replacement line differs: " + lines[2].toStdString());
    require(lines[3].contains(QStringLiteral("Title: \"Alter Titel\" → \"Neuer Titel\"")),
            "the metadata detail differs: " + lines[3].toStdString());
    require(review_media_groups(review) == QStringList({QStringLiteral("music (4)")}),
            "the media grouping differs");
}

void check_review_scope() {
    const auto base = QDir::tempPath() + "/deintunes-sync-scope";
    PcTrackFacts known;
    known.path = base + "/Alt.mp3";
    known.title = QStringLiteral("Alt");
    known.bytes = 10;
    PcTrackFacts fresh;
    fresh.path = base + "/Neu.mp3";
    fresh.title = QStringLiteral("Neu");
    fresh.bytes = 20;
    DeviceTrackFacts row;
    row.trackId = 7;
    row.title = QStringLiteral("Alt");
    row.location = QStringLiteral(":iPod_Control:Music:F00:Alt.mp3");
    row.bytes = 10;

    // A manual policy plans nothing (sync_policy.py:169).
    require(build_library_review({fresh}, {row}, SyncMode::manual).empty(),
            "a manual policy produced a plan");

    const auto session = build_library_review({known, fresh}, {row}, SyncMode::session);
    require(session.count(SyncAction::add) == 1, "the session review lost the new file");
    require(session.count(SyncAction::remove) == 0, "a session review plans a removal");
    require(scope_review(session, SyncMode::session,
                         QSet<QString>{folder_key(base + "/none.mp3")}).empty(),
            "the session scope kept a file outside the baseline");
    require(scope_review(session, SyncMode::session, QSet<QString>{folder_key(fresh.path)})
                .count(SyncAction::add) == 1,
            "the session scope dropped the new file");

    // Everything that is already in sync stays silent.
    const auto quiet = build_library_review({known}, {row}, SyncMode::mirror);
    require(quiet.empty() && quiet.matched == 1, "an in-sync library produced rows");
    require(review_summary(quiet, false) == QStringLiteral("Alles ist synchronisiert."),
            "an empty review does not say so");
    require(review_summary(quiet, true) == QStringLiteral("Everything is synchronised."),
            "the English empty review does not say so");
    require(!quiet.hasDestructive(), "an empty review claims destructive rows");
}

void check_binding() {
    SyncReview review;
    bind_review(review, QDir::tempPath() + "/device", QStringLiteral("serial:one"), 7);
    QString error;
    require(validate_review_target(review, QDir::tempPath() + "/device",
                                   QStringLiteral("serial:one"), 7, error),
            "an unchanged target was refused: " + error.toStdString());
    require(!validate_review_target(review, QDir::tempPath() + "/other",
                                    QStringLiteral("serial:one"), 7, error) &&
                error.contains(QStringLiteral("gewechselt")),
            "a different device was accepted");
    require(!validate_review_target(review, QDir::tempPath() + "/device",
                                    QStringLiteral("serial:two"), 7, error) &&
                error.contains(QStringLiteral("Gerätekennung")),
            "a different device key was accepted");
    require(!validate_review_target(review, QDir::tempPath() + "/device",
                                    QStringLiteral("serial:one"), 8, error) &&
                error.contains(QStringLiteral("erneut vergleichen")),
            "a stale database generation was accepted");
}

void check_pc_facts() {
    const auto base = QDir::tempPath() + "/deintunes-sync-facts";
    QDir(base).removeRecursively();
    write_file(base + "/one.mp3", 40);
    write_file(base + "/two.mp3", 60);

    // The injected reader stands in for read_media_tags; the size always comes
    // from the real file.
    const auto reader = [](const QString& file) -> std::optional<PcTagFacts> {
        if (file.endsWith("two.mp3")) return std::nullopt;
        PcTagFacts facts;
        facts.title = QStringLiteral("Titel");
        facts.artist = QStringLiteral("Künstler");
        facts.album = QStringLiteral("Album");
        facts.genre = QStringLiteral("Genre");
        facts.year = 1999;
        facts.trackNumber = 2;
        facts.discNumber = 1;
        return facts;
    };
    QStringList unreadable;
    const auto facts = read_pc_track_facts({base + "/one.mp3", base + "/two.mp3"}, unreadable, reader);
    require(facts.size() == 1, "the tag reader did not filter the unreadable file");
    require(facts[0].bytes == 40, "the file size is not the real one");
    require(facts[0].title == QStringLiteral("Titel") &&
                facts[0].artist == QStringLiteral("Künstler") &&
                facts[0].album == QStringLiteral("Album") && facts[0].year == 1999 &&
                facts[0].trackNumber == 2 && facts[0].discNumber == 1,
            "the tags are not taken over");
    require(unreadable == QStringList({base + "/two.mp3"}),
            "the unreadable file is not reported");
    // A file that no longer exists is reported instead of guessed.
    const auto missing = read_pc_track_facts({base + "/gone.mp3"}, unreadable, reader);
    require(missing.empty() && unreadable.size() == 1, "a missing file was accepted");
    QDir(base).removeRecursively();
}

void check_actions() {
    SyncReview review;
    SyncReviewItem add;
    add.action = SyncAction::add;
    add.sourcePath = QDir::tempPath() + "/deintunes-sync-facts/one.mp3";
    add.bytes = 40;
    SyncReviewItem remove;
    remove.action = SyncAction::remove;
    remove.trackId = 12;
    remove.bytes = 700;
    SyncReviewItem replace;
    replace.action = SyncAction::update_file;
    replace.trackId = 14;
    replace.sourcePath = add.sourcePath;
    replace.bytes = 800;
    SyncReviewItem metadata;
    metadata.action = SyncAction::update_metadata;
    metadata.trackId = 15;
    review.items = {add, remove, replace, metadata};

    const auto base = QDir::tempPath() + "/deintunes-sync-facts";
    QDir(base).removeRecursively();
    write_file(base + "/one.mp3", 40);
    const auto actions = plan_library_sync_actions(review);
    // A replacement carries both actions in one reviewed plan.
    require(actions.remove_track_ids == std::vector<std::uint32_t>({12, 14}),
            "the removals of the plan differ");
    require(actions.add_files == QStringList({base + "/one.mp3", base + "/one.mp3"}),
            "the additions of the plan differ");
    require(actions.update_track_ids == std::vector<std::uint32_t>({0, 14}),
            "the reviewed file update lost its associated removal");
    require(actions.bytes_add == 80 && actions.bytes_remove == 1500,
            "the plan sizes differ");
    require(!actions.empty(), "a filled plan reports itself as empty");

    // A deselected row is not part of the plan.
    SyncReview empty;
    require(plan_library_sync_actions(empty).empty(), "an empty review produced a plan");
    review.items[1].selected = false;
    require(plan_library_sync_actions(review).remove_track_ids ==
                std::vector<std::uint32_t>({14}),
            "a deselected removal reached the plan");
    // A vanished file stays in the plan so the worker can refuse the batch.
    review.items[0].selected = true;
    review.items[0].sourcePath = base + "/gone.mp3";
    require(plan_library_sync_actions(review).add_files.size() == 2,
            "a missing addition was silently dropped from the reviewed plan");
    QDir(base).removeRecursively();
}

QByteArray id3_syncsafe(int value) {
    QByteArray bytes(4, '\0');
    bytes[0] = static_cast<char>((value >> 21) & 0x7f);
    bytes[1] = static_cast<char>((value >> 14) & 0x7f);
    bytes[2] = static_cast<char>((value >> 7) & 0x7f);
    bytes[3] = static_cast<char>(value & 0x7f);
    return bytes;
}

QByteArray id3_text(const char* value) {
    QByteArray payload;
    payload.append('\3'); // UTF-8
    payload += value;
    return payload;
}

QByteArray id3_frame(const char* id, const QByteArray& payload) {
    QByteArray frame(id, 4);
    frame += id3_syncsafe(payload.size());
    frame += QByteArray(2, '\0'); // flags
    frame += payload;
    return frame;
}

// A real MPEG frame the probe accepts; the tag block is optional so the
// title fallback can be exercised.
void write_mp3(const QString& file, bool tags, bool podcast = false) {
    QByteArray bytes;
    if (tags) {
        QByteArray body;
        if (podcast) body += id3_frame("PCST", QByteArray(4, '\0'));
        body += id3_frame("TIT2", id3_text("Tag-Title"));
        body += id3_frame("TPE1", id3_text("Tag-Artist"));
        body += id3_frame("TALB", id3_text("Tag-Album"));
        body += id3_frame("TYER", id3_text("2024"));
        body += id3_frame("TRCK", id3_text("7/12"));
        body += id3_frame("TPOS", id3_text("2/3"));
        bytes.append("ID3", 3);
        bytes.append('\4');
        bytes.append('\0');
        bytes.append('\0');
        bytes += id3_syncsafe(body.size());
        bytes += body;
    }
    QByteArray frame("\xff\xfb\x90\x00", 4);
    frame.resize(417);
    for (int index = 0; index < 20; ++index) bytes += frame;
    QFile out(file);
    require(out.open(QIODevice::WriteOnly | QIODevice::Truncate),
            "cannot create " + file.toStdString());
    require(out.write(bytes) == bytes.size(), "cannot write " + file.toStdString());
}

void check_transfer_sources() {
    const auto base = QDir::tempPath() + "/deintunes-sync-sources";
    QDir(base).removeRecursively();
    require(QDir().mkpath(base), "cannot create the source folder");
    write_mp3(base + "/tagged.mp3", true);
    write_mp3(base + "/episode.mp3", true, true);
    write_mp3(base + "/untagged.mp3", false);
    { QFile out(base + "/broken.mp3");
      require(out.open(QIODevice::WriteOnly), "cannot create the broken tag file");
      require(out.write("ID3\x09\x00\x00\x00\x00\x00\x0a", 10) == 10,
              "cannot write the broken tag file"); }

    LibrarySyncActions actions;
    actions.add_files << base + "/tagged.mp3" << base + "/episode.mp3" << base + "/untagged.mp3"
                      << base + "/broken.mp3" << base + "/gone.mp3" << QString{};
    const auto sources = library_sync_transfer_sources(actions);
    // The empty entry and the file that no longer exists are dropped.
    require(sources.size() == 4, "the missing and empty entries were not dropped");

    // A tagged file keeps every tag the device stores.
    require(sources[0].kind == deintunes::ipod::MediaKind::music, "a music file did not stay music");
    require(sources[0].file.filename() == std::filesystem::path("tagged.mp3"),
            "the source path is wrong");
    require(sources[0].metadata.title == "Tag-Title", "the title tag is not used");
    require(sources[0].metadata.artist == "Tag-Artist", "the artist tag is not used");
    require(sources[0].metadata.album == "Tag-Album", "the album tag is not used");
    require(sources[0].metadata.year == 2024, "the year tag is not used");
    require(sources[0].metadata.track_number == 7, "the track number is not used");
    require(sources[0].metadata.total_tracks == 12, "the total tracks are not used");
    require(sources[0].metadata.disc_number == 2, "the disc number is not used");
    require(sources[0].metadata.total_discs == 3, "the total discs are not used");
    require(sources[0].metadata.filetype == "mp3", "the file type is not taken from the name");

    // The PCST frame marks a podcast; the review keeps the bucket.
    require(sources[1].kind == deintunes::ipod::MediaKind::podcast, "a podcast file did not stay a podcast");
    QStringList unreadable;
    const auto episodes = read_pc_track_facts({base + "/episode.mp3"}, unreadable);
    require(episodes.size() == 1 && episodes.front().mediaType == 4,
            "the preview lost the podcast flag before matching");
    DeviceTrackFacts episode;
    episode.mediaType = 4;
    episode.trackId = 12;
    episode.location = QStringLiteral(":iPod_Control:Music:F00:episode.mp3");
    const auto review = build_library_review(episodes, {episode}, SyncMode::mirror);
    require(review.matched == 1 && review.count(SyncAction::update_file) == 1 &&
                review.countMedia("podcast") == review.items.size(),
            "a podcast was not matched and labelled as a podcast");
    require(library_sync_media_kind(QStringLiteral("Book.M4B"), {}) == deintunes::ipod::MediaKind::audiobook,
            "an untagged M4B file was classified as music");

    // Without tags the file name carries the title, the rest stays empty.
    require(sources[2].metadata.title == "untagged", "the file name is not the title fallback");
    require(sources[2].metadata.artist.empty() && sources[2].metadata.album.empty(),
            "an untagged file invented metadata");
    require(sources[2].metadata.disc_number == 1 && sources[2].metadata.total_discs == 1,
            "a missing disc value is not the device default");

    // A broken tag block neither loses the file nor invents a title.
    require(sources[3].metadata.title == "broken",
            "a broken tag block lost the file name title");
    require(sources[3].kind == deintunes::ipod::MediaKind::music, "a broken tag block changed the bucket");
    QDir(base).removeRecursively();
}

void check_dialog_copy() {
    // The full dialog reads like the reference's settings page: music has the
    // three MODES of sync_policy.py, podcasts add the "rules" mode
    // (sync_policy.py:26) and the explanation names all four.
    require(sync_dialog_title(false) == QStringLiteral("Sync-Einstellungen"),
            "the German dialog title is wrong");
    require(sync_dialog_title(true) == QStringLiteral("Sync settings"),
            "the English dialog title is wrong");
    const auto music = sync_dialog_music_modes(false);
    require(music.size() == 3 && music[0].contains(QStringLiteral("Manuell")) &&
                music[1].contains(QStringLiteral("spiegeln")) && music[2].contains(QStringLiteral("Sitzung")),
            "the music modes differ from the reference");
    require(sync_dialog_music_modes(true).size() == 3, "the English music modes are wrong");
    const auto podcasts = sync_dialog_podcast_modes(false);
    require(podcasts.size() == 4 && podcasts[3].contains(QStringLiteral("Podcast-Regeln")),
            "the podcast modes miss the show rules");
    require(sync_dialog_podcast_modes(true).size() == 4, "the English podcast modes are wrong");
    const auto explanation = sync_dialog_explanation(false);
    require(explanation.contains(QStringLiteral("Manuell")) && explanation.contains(QStringLiteral("Spiegeln")) &&
                explanation.contains(QStringLiteral("Sitzung")) &&
                explanation.contains(QStringLiteral("Podcast-Regeln")),
            "the German explanation does not name every mode");
    const auto english_explanation = sync_dialog_explanation(true);
    require(english_explanation.contains(QStringLiteral("Manual")) &&
                english_explanation.contains(QStringLiteral("show rules")),
            "the English explanation does not name every mode");
    // Only music and podcasts have a mode row: audiobooks, movies, photos and
    // playlists stay manual and keep their local downloads.
    const auto note = sync_dialog_playlist_note(false);
    require(note.contains(QStringLiteral("Playlists bleiben manuell")),
            "the playlist note does not keep playlists manual");
    require(sync_dialog_playlist_note(true).contains(QStringLiteral("playlists remain manual")),
            "the English playlist note does not keep playlists manual");
    MediaFolderEntry flat;
    flat.directory = QStringLiteral("D:/Musik");
    flat.recurse = false;
    require(sync_dialog_folder_line(flat, false).contains(QStringLiteral("ohne Unterordner")),
            "a flat folder line hides its setting");
    require(sync_dialog_no_folders_hint(false).contains(QStringLiteral("Medienordner")),
            "the empty folder hint is wrong");
}

void check_dialog_widgets() {
    // The dialog opens with the stored policy, keeps playlists out and edits
    // the folder list in place.
    QJsonObject stored;
    stored.insert(QStringLiteral("directory"), QStringLiteral("/Musik"));
    stored.insert(QStringLiteral("recurse"), true);
    DeviceSyncPolicy policy;
    policy.music = SyncMode::mirror;
    policy.podcasts = PodcastMode::rules;
    SyncSettingsDialog dialog(policy, QJsonArray{stored}, false);
    require(dialog.objectName() == QStringLiteral("syncSettingsDialog"), "the dialog lost its name");
    auto* music = dialog.findChild<QComboBox*>(QStringLiteral("syncMusicMode"));
    auto* podcasts = dialog.findChild<QComboBox*>(QStringLiteral("syncPodcastMode"));
    require(music != nullptr && podcasts != nullptr, "a mode combo is missing");
    require(music->count() == 3 && podcasts->count() == 4, "a mode combo lost an entry");
    require(music->currentIndex() == 1 && podcasts->currentIndex() == 3,
            "the dialog did not open with the stored modes");
    require(dialog.findChild<QComboBox*>(QStringLiteral("syncPlaylistMode")) == nullptr,
            "playlists gained a mode row instead of staying manual");
    auto* folders = dialog.findChild<QListWidget*>(QStringLiteral("syncFolders"));
    require(folders != nullptr && folders->count() == 1, "the folder list is missing");
    require(dialog.policy().music == SyncMode::mirror && dialog.policy().podcasts == PodcastMode::rules,
            "the dialog lost a stored mode");
    require(dialog.folders().size() == 1, "the dialog lost a stored folder");
}

} // namespace

int main(int argc, char** argv) {
    // Widgets need an application instance; offscreen keeps the test headless.
    QApplication application(argc, argv);
    try {
        check_modes();
        check_media_folders();
        check_policy_document();
        check_device_key();
        check_store();
        check_inventory();
        check_session();
        check_review();
        check_review_copy();
        check_review_rows();
        check_review_scope();
        check_binding();
        check_pc_facts();
        check_actions();
        check_transfer_sources();
        check_dialog_copy();
        check_dialog_widgets();
        std::cout << "Validated the library sync policy, its store, the folder inventory, "
                     "the PC facts, the review and the sync dialog\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

