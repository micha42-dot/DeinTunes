// SPDX-License-Identifier: MIT
#include "device_playlist_edit.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/podcast_grouping.hpp"
#include "deintunes/ipod/smart_materialization.hpp"
#include "deintunes/ipod/database_rebuild.hpp"
#include "deintunes/ipod/playlist_authoring.hpp"
#include <QByteArray>
#include <QJsonArray>
#include <algorithm>
#include <set>

namespace deintunes::desktop::qt {
namespace {
using Bytes = std::vector<std::uint8_t>;
std::uint64_t number(const ipod::DatabaseContent& db, const ipod::RecordIndex& row, const char* name) {
    const auto value = db.field(row, name);
    return value ? std::get<std::uint64_t>(*value) : 0;
}
std::uint32_t type(const Bytes& bytes) {
    if (bytes.size() < 16) throw std::invalid_argument("Truncated playlist metadata");
    return bytes[12] | std::uint32_t(bytes[13]) << 8 | std::uint32_t(bytes[14]) << 16 | std::uint32_t(bytes[15]) << 24;
}
QString encoded(const ipod::SmartRule& rule) {
    ipod::SmartRuleDocument doc; doc.root.rules.push_back(rule);
    const auto bytes = ipod::write_smart_rules(doc);
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size())).toBase64());
}
ipod::SmartRule original(const QJsonObject& extra) {
    if (!extra.contains("native_rule")) return {};
    const auto bytes = QByteArray::fromBase64(extra.value("native_rule").toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    const auto doc = ipod::read_smart_rules({reinterpret_cast<const std::uint8_t*>(bytes.constData()), static_cast<std::size_t>(bytes.size())});
    if (doc.root.rules.size() != 1) throw std::invalid_argument("Invalid retained smart rule");
    return doc.root.rules[0];
}
SmartRuleGroup ui_group(const ipod::SmartRules& rules) {
    SmartRuleGroup group; group.conjunction = rules.conjunction ? "OR" : "AND";
    for (const auto& rule : rules.rules) {
        SmartRuleEntry entry;
        if (rule.group) {
            entry.is_group = true; entry.group = std::make_shared<SmartRuleGroup>(ui_group(*rule.group));
            entry.group->extra.insert("native_rule", encoded(rule));
        } else {
            entry.rule.field_id = rule.field; entry.rule.action_id = rule.action;
            entry.rule.extra.insert("native_rule", encoded(rule));
            if (const auto text = ipod::smart_rule_text(rule)) entry.rule.string_value = QString::fromStdString(*text);
            else if (const auto value = ipod::smart_rule_numeric(rule)) {
                entry.rule.from_value = value->from_value; entry.rule.to_value = value->to_value;
                entry.rule.from_units = value->from_units; entry.rule.to_units = value->to_units;
                entry.rule.from_date = value->from_date; entry.rule.to_date = value->to_date;
            }
        }
        group.entries.push_back(std::move(entry));
    }
    return group;
}
ipod::SmartRules native_group(const SmartRuleGroup& group, ipod::SmartRules base = {}) {
    base.conjunction = group.conjunction == "OR" ? 1 : 0; base.rules.clear();
    for (const auto& entry : group.entries) {
        if (entry.is_group && entry.group) {
            auto rule = original(entry.group->extra);
            rule.field = 0; rule.action = 1; rule.marker = 0x01000000;
            rule.group = native_group(*entry.group, rule.group.value_or(ipod::SmartRules{}));
            base.rules.push_back(std::move(rule));
        } else {
            auto rule = original(entry.rule.extra);
            const bool unchanged = rule.field == entry.rule.field_id && rule.action == entry.rule.action_id;
            rule.field = entry.rule.field_id; rule.action = entry.rule.action_id; rule.group.reset();
            const auto* field = smart_field(rule.field);
            if (field && field->type == SmartFieldType::string) {
                if (!unchanged || ipod::smart_rule_text(rule) != entry.rule.string_value.toStdString())
                    ipod::set_smart_rule_text(rule, entry.rule.string_value.toStdString());
            } else {
                auto value = unchanged ? ipod::smart_rule_numeric(rule).value_or(ipod::SmartNumericValue{}) : ipod::SmartNumericValue{};
                value.from_value = entry.rule.from_value; value.to_value = entry.rule.to_value;
                value.from_units = entry.rule.from_units; value.to_units = entry.rule.to_units;
                value.from_date = entry.rule.from_date; value.to_date = entry.rule.to_date;
                ipod::set_smart_rule_numeric(rule, value);
            }
            base.rules.push_back(std::move(rule));
        }
    }
    return base;
}
const ipod::PlaylistRecord& primary(const ipod::DatabaseContent& db, std::uint64_t id) {
    const ipod::PlaylistRecord* result = nullptr;
    for (const auto& row : db.playlists) if (row.dataset_type == 2 && number(db, row.record.chunk, "playlist_id") == id) {
        if (result) throw std::invalid_argument("Duplicate primary playlist identity");
        result = &row;
    }
    if (!result) throw std::invalid_argument("Primary device playlist is missing");
    return *result;
}
ipod::RecordDocument record(const ipod::DatabaseContent& db, const ipod::PlaylistRecord& row) {
    return ipod::read_record(db.bytes({row.record.chunk.offset, row.record.chunk.total_length}));
}
}
QJsonObject device_playlist_payload(const ipod::DatabaseContent& db, std::uint64_t id) {
    const auto& row = primary(db, id); QJsonObject result; const Bytes* preferences = nullptr; const Bytes* rules = nullptr;
    const auto doc = record(db, row);
    for (const auto& object : row.record.metadata) if (object.type == 1 && object.text) result.insert("Title", QString::fromStdString(*object.text));
    for (const auto& object : doc.metadata) {
        const auto kind = type(object);
        if (kind == 50) { if (preferences) throw std::invalid_argument("Duplicate smart preferences"); preferences = &object; }
        if (kind == 51) { if (rules) throw std::invalid_argument("Duplicate smart rules"); rules = &object; }
    }
    if (bool(preferences) != bool(rules)) throw std::invalid_argument("Incomplete device smart playlist");
    if (preferences) {
        const auto prefs = ipod::read_smart_preferences(*preferences);
        SmartPreferences ui; ui.check_rules = prefs.check_rules; ui.check_limits = prefs.check_limits; ui.live_update = prefs.live_update;
        ui.limit_type = prefs.limit_type; ui.limit_sort = prefs.limit_sort | (prefs.reverse_sort.value_or(0) ? 0x80000000u : 0u);
        ui.limit_value = prefs.limit_value; ui.match_checked_only = prefs.match_checked_only.value_or(0);
        result.insert("smart_playlist_data", smart_preferences_json(ui));
        result.insert("smart_playlist_rules", smart_rules_json(ui_group(ipod::read_smart_rules(*rules).root)));
    }
    return result;
}
DevicePlaylistDraft edit_device_playlist(const ipod::DatabaseContent& db, std::uint64_t id,
    const QJsonObject& payload, std::span<const std::uint64_t> members, const ipod::DeviceTimeContext& time, std::int64_t now) {
    const auto& row = primary(db, id);
    if (number(db, row.record.chunk, "master_flag") || (number(db, row.record.chunk, "playlist_kind_flags") & 0x100) || number(db, row.record.chunk, "mhsd5_type"))
        throw std::invalid_argument("Built-in or folder playlists cannot be edited as media playlists");
    const auto title = payload.value("Title").toString().trimmed();
    if (title.isEmpty() || title.size() > 2048) throw std::invalid_argument("Playlist name is empty or too long");
    const auto old_payload = device_playlist_payload(db, id);
    const bool smart = old_payload.contains("smart_playlist_rules");
    if (smart != payload.contains("smart_playlist_rules")) throw std::invalid_argument("A playlist edit cannot change its kind");
    const auto source_doc = record(db, row);
    std::vector<ipod::RecordReplacement> edits; std::set<std::uint32_t> datasets;
    bool grouped = false;
    for (const auto& copy : db.playlists) if (number(db, copy.record.chunk, "playlist_id") == id) {
        if (!datasets.insert(copy.dataset_type).second) throw std::invalid_argument("Ambiguous playlist copies");
        if (number(db, copy.record.chunk, "master_flag") || number(db, copy.record.chunk, "mhsd5_type")) throw std::invalid_argument("A built-in playlist copy cannot be replaced");
        grouped |= copy.dataset_type == 3 && (number(db, copy.record.chunk, "playlist_kind_flags") & 1);
        auto document = record(db, copy);
        for (std::size_t i = 0; i < document.metadata.size(); ++i) {
            auto& object = document.metadata[i]; const auto kind = type(object);
            if (kind == 1 && title != old_payload.value("Title").toString()) object = ipod::write_mhod_text(1, title.toStdString());
            if (smart && (kind == 50 || kind == 51)) {
                const auto original_doc = std::find_if(source_doc.metadata.begin(), source_doc.metadata.end(), [&](const auto& bytes) { return type(bytes) == kind; });
                if (original_doc == source_doc.metadata.end() || *original_doc != object) throw std::invalid_argument("Conflicting device smart playlist copies");
                if (kind == 50) {
                    auto prefs = ipod::read_smart_preferences(object);
                    const auto updated = smart_preferences_of(payload.value("smart_playlist_data").toObject());
                    prefs.live_update = updated.live_update; prefs.check_rules = updated.check_rules; prefs.check_limits = updated.check_limits;
                    prefs.limit_type = updated.limit_type; prefs.limit_sort = updated.limit_sort; prefs.limit_value = updated.limit_value;
                    prefs.match_checked_only = updated.match_checked_only; prefs.reverse_sort = updated.reverse_sort;
                    object = ipod::write_smart_preferences(prefs);
                } else {
                    auto rules = ipod::read_smart_rules(object);
                    rules.root = native_group(parse_smart_rules(payload.value("smart_playlist_rules").toObject()), rules.root);
                    object = ipod::write_smart_rules(rules);
                }
            }
        }
        if (std::none_of(document.metadata.begin(), document.metadata.end(), [](const auto& object) { return type(object) == 1; }))
            document.metadata.push_back(ipod::write_mhod_text(1, title.toStdString()));
        edits.push_back({copy.record.chunk.offset, ipod::write_record(document)});
    }
    auto rewritten = ipod::rewrite_database_records(db.bytes(), edits);
    auto updated = ipod::read_database(std::move(rewritten.bytes));
    DevicePlaylistDraft result;
    if (smart) {
        QJsonObject lookup;
        for (const auto& list : updated.playlists) if (list.dataset_type == 2) lookup.insert(QString::number(static_cast<std::int64_t>(number(updated, list.record.chunk, "playlist_id"))), device_playlist_payload(updated, number(updated, list.record.chunk, "playlist_id")));
        if (smart_preferences_of(payload.value("smart_playlist_data").toObject()).check_rules && smart_playlist_cycle(parse_smart_rules(payload.value("smart_playlist_rules").toObject()), lookup))
            throw std::invalid_argument("Device playlist rules contain a cycle");
        ipod::SmartPlaylistRefreshOptions options(now); options.device_time = time; options.mode = ipod::SmartRefreshMode::explicit_refresh;
        auto refreshed = ipod::refresh_primary_smart_playlist(updated, id, options);
        result.database = std::move(refreshed.database); result.added = std::move(refreshed.added_track_ids); result.removed = std::move(refreshed.removed_track_ids);
    } else if (grouped) {
        auto refreshed = ipod::rebuild_podcast_playlist(updated, id, members);
        result.database = std::move(refreshed.database); result.added = std::move(refreshed.added_track_ids); result.removed = std::move(refreshed.removed_track_ids);
    } else {
        const auto tracks = ipod::smart_tracks_from_database(updated, time); edits.clear();
        for (const auto& copy : updated.playlists) if (number(updated, copy.record.chunk, "playlist_id") == id) {
            auto refreshed = ipod::materialize_flat_playlist(record(updated, copy), tracks, members, {}, true);
            if (copy.dataset_type == 2) { result.added = refreshed.added_track_ids; result.removed = refreshed.removed_track_ids; }
            edits.push_back({copy.record.chunk.offset, std::move(refreshed.bytes)});
        }
        result.database = ipod::rewrite_database_records(updated.bytes(), edits);
    }
    result.database.content_changed = !std::equal(result.database.bytes.begin(), result.database.bytes.end(), db.bytes().begin(), db.bytes().end());
    return result;
}

DevicePlaylistDraft copy_smart_playlist_to_device(const ipod::DatabaseContent& db, std::uint64_t id,
    const QJsonObject& payload, const ipod::DeviceTimeContext& time, std::int64_t now) {
    const auto rules = payload.value("smart_playlist_rules");
    if (!id || !rules.isObject()) throw std::invalid_argument("A stored Smart Playlist is required");
    validate_smart_rules_shape(rules.toObject());
    if (payload.value("local_order").toString() == "longest")
        throw std::invalid_argument("This iPod rule format cannot express the local longest-first order");

    const auto existing = std::find_if(db.playlists.begin(), db.playlists.end(), [&](const auto& row) {
        return number(db, row.record.chunk, "playlist_id") == id;
    });
    if (existing != db.playlists.end()) return edit_device_playlist(db, id, payload, {}, time, now);

    const auto title = payload.value("Title").toString().trimmed();
    ipod::NewPlaylistAuthoringOptions authoring;
    authoring.database_id = static_cast<std::uint32_t>(db.index.database_id);
    authoring.timestamp_unix = now;
    authoring.device_time = time;
    authoring.allow_empty = true;
    auto row = ipod::read_record(ipod::author_new_playlist_row({id, title.toStdString(), {}}, authoring));
    row.metadata.push_back(ipod::write_smart_preferences(smart_preferences_of(payload.value("smart_playlist_data").toObject())));
    ipod::SmartRuleDocument document;
    document.root = smart_rules_of(rules.toObject());
    row.metadata.push_back(ipod::write_smart_rules(document));
    const auto bytes = ipod::write_record(row);

    std::vector<ipod::DatabaseListEdit> edits;
    std::set<std::uint32_t> seen;
    for (const auto& dataset : db.index.datasets) {
        if (dataset.type != 2 && dataset.type != 3) continue;
        if (!seen.insert(dataset.type).second) throw std::invalid_argument("Ambiguous device playlist dataset");
        ipod::DatabaseListEdit edit{dataset.chunk.offset, {}};
        for (const auto& record : dataset.records) edit.records.push_back(ipod::ExistingDatabaseRecord{record.offset});
        edit.records.push_back(bytes);
        edits.push_back(std::move(edit));
    }
    if (!seen.contains(2)) throw std::invalid_argument("Primary device playlist dataset is missing");
    auto draft = ipod::rebuild_database_lists(db.bytes(), edits);
    const auto with_rules = ipod::read_database(std::move(draft.draft.bytes));
    auto result = edit_device_playlist(with_rules, id, payload, {}, time, now);
    result.database.content_changed = true;
    return result;
}
}
