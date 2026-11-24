// SPDX-License-Identifier: MIT
#include "deintunes/ipod/device_models.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace deintunes::ipod;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

void checks() {
    // SysInfo model strings come in several shapes; only the documented ones
    // are normalised, everything else is upper-cased and truncated.
    require(canonical_model_number("xA623") == "MA623", "x-prefix was not normalised");
    require(canonical_model_number("P9804") == "M9804", "non-M prefix was not substituted");
    require(canonical_model_number("MC293") == "MC293", "plain model number changed");
    require(canonical_model_number("M9282") == "M9282", "four-digit model number changed");
    require(canonical_model_number("").empty(), "Empty model string produced a value");
    require(canonical_model_number("abcde") == "ABCDE", "Unknown model string was not upper-cased");
    require(canonical_model_number("abcdefgh") == "ABCDE", "Unknown model string was not truncated");

    const auto classic = device_model("MB029");
    require(classic.has_value(), "Known model number was not found");
    require(classic->family == "iPod Classic" && classic->generation == "6th Gen" &&
                classic->capacity == "80GB" && classic->color == "Silver",
        "Known model row is wrong");
    // The four-character prefix fallback keeps the table order.
    require(device_model("MB029X").has_value() && device_model("MB029X")->model == "MB029",
        "Prefix fallback did not match");
    require(!device_model("ZZZZZ").has_value(), "Unknown model number was invented");
    require(!device_model("").has_value(), "Empty model number was accepted");
    require(device_video_profile(*classic)->width == 640, "Classic lost its video profile");
    require(device_video_profile(*device_model("MA002"))->h264_level == 13,
            "The original video iPod needs a Baseline Level 1.3 profile");
    require(!device_video_profile(*device_model("M9282")), "A monochrome iPod was assigned video playback");
    require(!device_video_profile(DeviceModel{"", "Unknown", "", "", ""}),
            "An unknown model was assigned video playback");

    const auto covers = device_cover_art_formats("iPod Classic", "6th Gen");
    require(!covers.empty(), "Classic 6th Gen lost its cover formats");
    require(std::find(covers.begin(), covers.end(), 1055u) != covers.end(), "Classic formats lack 1055");
    require(device_cover_art_formats("iPod", "1st Gen").empty(), "Artwork-free generation reported formats");
    require(device_cover_art_formats("iPod", "").empty(), "Ambiguous family returned a format list");
    require(device_cover_art_formats("Not an iPod", "1st Gen").empty(), "Unknown family returned formats");
}

int probe() {
    std::string command;
    while (std::cin >> command) {
        std::string encoded;
        std::cin >> encoded;
        const auto decode = [](const std::string& text) {
            std::string out;
            for (std::size_t at = 0; at + 1 < text.size(); at += 2) {
                const auto digit = [](char ch) -> int {
                    if (ch >= '0' && ch <= '9') return ch - '0';
                    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
                    return ch - 'A' + 10;
                };
                out.push_back(static_cast<char>((digit(text[at]) << 4) | digit(text[at + 1])));
            }
            return out;
        };
        if (command == "model") {
            const auto value = decode(encoded == "-" ? "" : encoded);
            if (const auto model = device_model(value)) {
                std::cout << "{\"ok\":true,\"model\":\"" << model->model << "\",\"family\":\"" << model->family
                          << "\",\"generation\":\"" << model->generation << "\",\"capacity\":\"" << model->capacity
                          << "\",\"color\":\"" << model->color << "\"}\n";
            } else {
                std::cout << "{\"ok\":false}\n";
            }
        } else if (command == "artwork") {
            std::string encoded_generation;
            std::cin >> encoded_generation;
            const auto family = decode(encoded == "-" ? "" : encoded);
            const auto generation = decode(encoded_generation == "-" ? "" : encoded_generation);
            std::cout << "{\"ok\":true,\"formats\":[";
            bool first = true;
            for (const auto id : device_cover_art_formats(family, generation)) {
                std::cout << (first ? "" : ",") << id;
                first = false;
            }
            std::cout << "]}\n";
        }
    }
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--probe") return probe();
    try {
        checks();
        std::cout << "Validated device model normalisation, table lookup and cover-art format selection\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
