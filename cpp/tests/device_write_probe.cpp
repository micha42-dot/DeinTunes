// SPDX-License-Identifier: MIT
// Hardware acceptance tool: writes one media file to a real device the same way
// the desktop transfer does, and reports what happened as JSON. A dry run only
// inspects, probes and plans, so it never touches the device.
//
//   device-write-probe --device D:/ --file test.mp3 [--kind music] [--dry-run]
#include "transfer.hpp"
#include "deintunes/ipod/database_compression.hpp"
#include "deintunes/ipod/device_write.hpp"
#include "deintunes/ipod/media_transfer.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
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

} // namespace

int main(int argc, char** argv) {
    fs::path root, file;
    std::string kind = "music";
    bool dry_run = false;
    for (int at = 1; at < argc; ++at) {
        const std::string_view argument(argv[at]);
        if (argument == "--device" && at + 1 < argc) root = argv[++at];
        else if (argument == "--file" && at + 1 < argc) file = argv[++at];
        else if (argument == "--kind" && at + 1 < argc) kind = argv[++at];
        else if (argument == "--dry-run") dry_run = true;
    }
    if (root.empty() || file.empty()) {
        std::cerr << "usage: device-write-probe --device <root> --file <media> [--kind music|podcast|audiobook] [--dry-run]\n";
        return 2;
    }

    try {
        const auto device = ipod::inspect_device(root);
        if (!device.has_database) throw std::runtime_error("No iTunesDB on this device");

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
