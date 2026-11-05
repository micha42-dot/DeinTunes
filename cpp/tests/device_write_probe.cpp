// SPDX-License-Identifier: MIT
// Hardware acceptance tool: writes one media file to a real device the same way
// the desktop transfer does, and reports what happened as JSON. A dry run only
// inspects, probes and plans, so it never touches the device.
//
//   device-write-probe --device D:/ --file test.mp3 [--kind music] [--dry-run]
//   device-write-probe --device D:/ --commit-play-counts [--dry-run]
//   device-write-probe --device D:/ --remove-track <id> [--remove-track <id>] [--dry-run]
//   device-write-probe --device D:/ --eject
#include "transfer.hpp"
#include "deintunes/ipod/database_compression.hpp"
#include "deintunes/ipod/device_write.hpp"
#include "deintunes/ipod/eject.hpp"
#include "deintunes/ipod/media_removal.hpp"
#include "deintunes/ipod/media_transfer.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace deintunes;
namespace fs = std::filesystem;

std::string quoted(const std::string& text) {
    std::string out = "\"";
    for (const char ch : text) {
        if (ch == '"' || ch == '\\') out += '\\';
        if (ch == '\n') { out += "\\n"; continue; }
        out += ch;
    }
    return out + "\"";
}

std::vector<std::uint8_t> load_database(const ipod::DeviceInfo& device) {
    std::ifstream input(device.database_path, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("Cannot read the device database");
    const auto end = input.tellg();
    if (end <= 0) throw std::runtime_error("The device database is empty");
    input.seekg(0);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(end));
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("Cannot read the device database completely");
    if (!device.compressed) return bytes;
    return ipod::decode_itunes_database(bytes).bytes;
}

ipod::MediaKind kind_of(const std::string& name) {
    if (name == "podcast") return ipod::MediaKind::podcast;
    if (name == "audiobook") return ipod::MediaKind::audiobook;
    return ipod::MediaKind::music;
}

void print_device(const ipod::DeviceInfo& device) {
    std::cout << "{\"ok\":true,\"has_database\":" << (device.has_database ? "true" : "false")
              << ",\"hashing_scheme\":" << device.hashing_scheme
              << ",\"database_version\":" << device.database_version
              << ",\"compressed\":" << (device.compressed ? "true" : "false")
              << ",\"model\":" << (device.model ? quoted(device.model->family + " / " + device.model->generation) : "null");
}

// The device clock: the Preferences file first, then the header field +0x6C,
// otherwise UTC — never guessed, same order as the rest of the port.
ipod::DeviceTimeContext device_time(const ipod::DeviceInfo& device) {
    std::vector<std::uint8_t> preferences;
    if (std::ifstream pref{device.ipod_control / "Device" / "Preferences", std::ios::binary}; pref)
        preferences.assign(std::istreambuf_iterator<char>(pref), std::istreambuf_iterator<char>());
    std::optional<std::int32_t> offset;
    if (std::ifstream db{device.database_path, std::ios::binary}; db) {
        std::array<char, 0x70> head{};
        db.read(head.data(), static_cast<std::streamsize>(head.size()));
        if (db.gcount() == static_cast<std::streamsize>(head.size()) &&
            std::string_view(head.data(), 4) == "mhbd") {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(head.data() + 0x6c);
            offset = static_cast<std::int32_t>(static_cast<std::uint32_t>(bytes[0]) |
                (static_cast<std::uint32_t>(bytes[1]) << 8) | (static_cast<std::uint32_t>(bytes[2]) << 16) |
                (static_cast<std::uint32_t>(bytes[3]) << 24));
        }
    }
    return ipod::read_device_time_context(preferences, offset);
}

} // namespace

int main(int argc, char** argv) {
    fs::path root, file;
    std::string kind = "music";
    bool dry_run = false, commit_counts = false, eject = false;
    std::vector<std::uint32_t> remove_ids;
    for (int at = 1; at < argc; ++at) {
        const std::string_view argument(argv[at]);
        if (argument == "--device" && at + 1 < argc) root = argv[++at];
        else if (argument == "--file" && at + 1 < argc) file = argv[++at];
        else if (argument == "--kind" && at + 1 < argc) kind = argv[++at];
        else if (argument == "--dry-run") dry_run = true;
        else if (argument == "--commit-play-counts") commit_counts = true;
        else if (argument == "--eject") eject = true;
        else if (argument == "--remove-track" && at + 1 < argc)
            remove_ids.push_back(static_cast<std::uint32_t>(std::stoul(argv[++at])));
    }
    if (root.empty() || (!commit_counts && !eject && remove_ids.empty() && file.empty())) {
        std::cerr << "usage: device-write-probe --device <root> [--file <media> [--kind music|podcast|audiobook]] "
                     "[--commit-play-counts] [--remove-track <id>] [--eject] [--dry-run]\n";
        return 2;
    }

    try {
        if (eject) {
            // The eject path inspects the tree itself, so it also covers a
            // device whose database is missing or unreadable.
            const auto result = ipod::eject_device(root);
            std::cout << "{\"ok\":true,\"ejected\":" << (result.ejected ? "true" : "false")
                      << ",\"refused\":" << (result.refused ? "true" : "false")
                      << ",\"message\":" << quoted(result.message) << "}\n";
            return result.ejected ? 0 : 1;
        }
        const auto device = ipod::inspect_device(root);
        if (!device.has_database) throw std::runtime_error("No iTunesDB on this device");

        if (commit_counts) {
            const auto time = device_time(device);
            const auto entries = ipod::read_play_counts(device.root);
            if (!entries) {
                std::cout << "{\"ok\":true,\"dry_run\":" << (dry_run ? "true" : "false")
                          << ",\"entries\":0,\"committed\":false,\"message\":\"No Play Counts file\"}\n";
                return 0;
            }
            const auto database = ipod::read_database(load_database(device));
            const auto plan = ipod::plan_play_count_commit(database, *entries, time);
            if (dry_run) {
                std::cout << "{\"ok\":true,\"dry_run\":true,\"entries\":" << plan.entries
                          << ",\"has_data\":" << (plan.has_data ? "true" : "false")
                          << ",\"changed_tracks\":" << plan.replacements.size()
                          << ",\"plays\":" << plan.merge.plays << ",\"skips\":" << plan.merge.skips
                          << ",\"ratings\":" << plan.merge.ratings << ",\"changes\":[";
                // Which bytes would move: the field offsets name the counters.
                for (std::size_t at = 0; at < plan.replacements.size(); ++at) {
                    const auto& replacement = plan.replacements[at];
                    const auto row = std::find_if(database.tracks.begin(), database.tracks.end(),
                        [&](const auto& track) { return track.chunk.offset == replacement.source_offset; });
                    if (at) std::cout << ',';
                    std::cout << "{\"track\":" << (row == database.tracks.end()
                        ? 0 : static_cast<std::size_t>(row - database.tracks.begin())) << ",\"offsets\":[";
                    if (row != database.tracks.end()) {
                        const auto original = database.bytes({row->chunk.offset, row->chunk.total_length});
                        bool first = true;
                        for (std::size_t byte = 0; byte < original.size() && byte < replacement.bytes.size(); ++byte)
                            if (original[byte] != replacement.bytes[byte]) {
                                std::cout << (first ? "" : ",") << "[" << byte << "," << int(original[byte])
                                          << "," << int(replacement.bytes[byte]) << "]";
                                first = false;
                            }
                    }
                    std::cout << "]}";
                }
                std::cout << "]}";
                std::cout << '\n';
                return 0;
            }
            const auto result = ipod::commit_play_counts(device, time);
            std::cout << "{\"ok\":true,\"dry_run\":false,\"entries\":" << result.entries
                      << ",\"committed\":" << (result.committed ? "true" : "false")
                      << ",\"changed_tracks\":" << result.changed_tracks << ",\"plays\":" << result.plays
                      << ",\"skips\":" << result.skips << ",\"ratings\":" << result.ratings
                      << ",\"backup\":\"" << result.backup.string() << "\",\"cleared\":[";
            for (std::size_t at = 0; at < result.cleared.size(); ++at) {
                if (at) std::cout << ',';
                std::cout << '"' << result.cleared[at] << '"';
            }
            std::cout << "]}\n";
            return 0;
        }

        if (!remove_ids.empty()) {
            const auto database = ipod::read_database(load_database(device));
            ipod::MediaRemovalOptions options(static_cast<std::int64_t>(std::time(nullptr)));
            options.device_time = device_time(device);
            const auto draft = ipod::prepare_media_removal(database, remove_ids, options);
            if (dry_run) {
                std::cout << "{\"ok\":true,\"dry_run\":true,\"removed\":" << draft.removed.size()
                          << ",\"tracks\":" << draft.database->tracks.size()
                          << ",\"entries\":" << draft.removed_playlist_entries
                          << ",\"albums\":" << draft.removed_albums
                          << ",\"artists\":" << draft.removed_artists << ",\"files\":[";
                for (std::size_t at = 0; at < draft.removed.size(); ++at) {
                    if (at) std::cout << ',';
                    std::cout << quoted(draft.removed[at].device_location);
                }
                std::cout << "]}\n";
                return 0;
            }
            ipod::RemovalCommitRequest request;
            const auto bytes = draft.database->bytes();
            request.database.assign(bytes.begin(), bytes.end());
            for (const auto& removed : draft.removed) request.device_locations.push_back(removed.device_location);
            const auto result = ipod::commit_removal(device, request, {});
            std::cout << "{\"ok\":true,\"dry_run\":false,\"removed\":" << draft.removed.size()
                      << ",\"tracks\":" << draft.database->tracks.size()
                      << ",\"files_removed\":" << result.files_removed
                      << ",\"backup\":" << quoted(result.backup.string()) << "}\n";
            return 0;
        }

        if (dry_run) {
            const auto database = ipod::read_database(load_database(device));
            ipod::TransferSource source;
            source.file = file;
            source.kind = kind_of(kind);
            source.metadata.kind = source.kind;
            const auto plan = ipod::plan_transfer(database, device.root, std::span<const ipod::TransferSource>(&source, 1));
            print_device(device);
            std::cout << ",\"dry_run\":true,\"tracks\":" << database.tracks.size()
                      << ",\"required_bytes\":" << plan.required_bytes
                      << ",\"available_bytes\":" << plan.available_bytes
                      << ",\"device_location\":" << (plan.entries.empty() ? "null" : quoted(plan.entries.front().device_location))
                      << ",\"title\":" << (plan.entries.empty() || plan.entries.front().track.title.empty()
                                               ? "null" : quoted(plan.entries.front().track.title))
                      << ",\"duration_ms\":" << (plan.entries.empty() ? 0 : plan.entries.front().facts.duration_ms)
                      << ",\"size_bytes\":" << (plan.entries.empty() ? 0 : plan.entries.front().facts.size_bytes)
                      << "}\n";
            return 0;
        }

        desktop::qt::TransferController controller;
        ipod::TransferSource source;
        source.file = file;
        source.kind = kind_of(kind);
        source.metadata.kind = source.kind;
        controller.start(device.root, std::vector<ipod::TransferSource>{std::move(source)});
        desktop::qt::TransferProgress progress;
        for (int attempt = 0; attempt < 1200; ++attempt) {
            progress = controller.progress();
            if (!progress.active()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        progress = controller.progress();
        print_device(device);
        std::cout << ",\"dry_run\":false,\"stage\":" << static_cast<int>(progress.stage)
                  << ",\"files\":" << progress.files << ",\"files_done\":" << progress.files_done
                  << ",\"message\":" << quoted(progress.message)
                  << ",\"error\":" << quoted(progress.error) << "}\n";
        return progress.stage == desktop::qt::TransferStage::done ? 0 : 1;
    } catch (const std::exception& error) {
        std::cout << "{\"ok\":false,\"error\":" << quoted(error.what()) << "}\n";
        return 1;
    }
}
