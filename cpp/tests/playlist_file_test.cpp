// SPDX-License-Identifier: MIT
// Local M3U editing: membership changes must keep everything else a media
// player wrote, only touch the file when the text really changes, and refuse
// unknown formats. The --print/--edit modes feed the Python parity harness.
#include "playlist_file.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>
#if defined(_WIN32)
#include <windows.h>
#endif

using namespace deintunes::desktop::qt;
namespace fs = std::filesystem;

namespace {

// argv is wide on Windows; every path is carried as UTF-8 in this test.
std::string utf8_of(const wchar_t* text) {
    const auto size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string bytes(static_cast<std::size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, bytes.data(), size, nullptr, nullptr);
    return bytes;
}

fs::path fs_path(const std::string& utf8) {
#if defined(_WIN32)
    if (!utf8.empty()) {
        const auto size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
        if (size > 0) {
            std::wstring wide(static_cast<std::size_t>(size), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), size);
            return fs::path(wide);
        }
    }
#endif
    return fs::path(utf8);
}

std::string text_of(const fs::path& path) {
    const auto bytes = path.u8string();
    return std::string(bytes.begin(), bytes.end());
}

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
template <class F>
void rejects(F operation, const char* message) {
    try {
        operation();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error(message);
}

struct Temporary {
    fs::path path;
    Temporary() {
        std::random_device device;
        path = fs::temp_directory_path() /
               ("deintunes-playlist-" + std::to_string(device()) + std::to_string(device()));
        fs::create_directories(path);
    }
    ~Temporary() {
        std::error_code error;
        fs::remove_all(path, error);
    }
};

std::string read(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

void write(const fs::path& file, const std::string& bytes) {
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

fs::path touch(const fs::path& folder, const std::string& name) {
    const auto file = folder / name;
    write(file, "audio");
    return file;
}

void checks() {
    Temporary temp;
    const auto media = temp.path / "media";
    fs::create_directories(media);
    const auto first = touch(media, "Erste.mp3");
    const auto second = touch(media, "Zweite.mp3");
    const auto third = touch(media, "Dritte.mp3");

    // ── Editing keeps tags, comments, foreign entries and the newline style ──
    const auto playlist = temp.path / "Liste.m3u";
    write(playlist, "#EXTM3U\r\n#EXTINF:123,Erste\r\n" + text_of(first) + "\r\n" +
                        "http://example.invalid/stream.mp3\r\n" + text_of(second) + "\r\n");
    const auto entries = edit_m3u(playlist, {third}, {second});
    require(entries.size() == 2 && entries[0] == text_of(first), "The edited entries are wrong");
    // Streaming entries are not local files, so they are not part of the list —
    // but the text must keep them.
    require(entries[1] == text_of(third), "The added entry is missing");
    const auto text = read(playlist);
    require(text.find("#EXTM3U\r\n#EXTINF:123,Erste\r\n") == 0, "The header or tag block was lost");
    bool crlf_only = true;
    for (std::size_t at = 0; at < text.size(); ++at)
        if (text[at] == '\n' && (at == 0 || text[at - 1] != '\r')) crlf_only = false;
    require(crlf_only, "The newline style was lost");
    require(text.find("http://example.invalid/stream.mp3") != std::string::npos,
            "A streaming entry was rewritten");
    require(text.find(text_of(second.filename())) == std::string::npos, "The removed entry survived");
    require(text.find(text_of(third.filename())) != std::string::npos, "The added entry was not written");

    // ── A second edit without changes must not touch the file ──
    const auto before = read(playlist);
    const auto stable = edit_m3u(playlist, {third}, {second});
    require(stable.size() == 2 && read(playlist) == before, "An unchanged playlist was rewritten");

    // ── A UTF-8 BOM survives and relatives resolve against the folder ──
    const auto bom_playlist = temp.path / "Bom.m3u8";
    write(bom_playlist, "\xEF\xBB\xBF" "#EXTM3U\nmedia/Erste.mp3\n");
    const auto bom_entries = parse_m3u(bom_playlist);
    require(bom_entries.size() == 1 && bom_entries[0] == text_of(first), "A relative entry was not resolved");
    edit_m3u(bom_playlist, {second});
    const auto bom_text = read(bom_playlist);
    require(bom_text.size() > 3 && bom_text.compare(0, 3, "\xEF\xBB\xBF") == 0, "The UTF-8 BOM was dropped");

    // ── Missing entries, unknown formats and bad paths are handled ──
    const auto gone = temp.path / "Gone.m3u";
    write(gone, text_of(temp.path / "missing.mp3") + "\n");
    require(parse_m3u(gone).size() == 1, "A missing entry must stay listed");
    require(!edit_m3u(gone).empty(), "A missing entry must survive an edit");
    rejects([&] { parse_m3u(temp.path / "Liste.pls"); }, "A foreign extension was parsed");
    rejects([&] { edit_m3u(temp.path / "Liste.pls"); }, "A foreign extension was edited");
    rejects([&] { edit_m3u(playlist, {temp.path / "missing.mp3"}); }, "A missing file was added");
}

void format_checks() {
    Temporary temp;
    const auto media = temp.path / "media";
    std::filesystem::create_directories(media);
    const auto first = touch(media, "Erste.mp3");
    const auto second = touch(media, "Zweite.mp3");
    const auto third = touch(media, "Dritte.mp3");

    // ── PLS: FileN= entries, case-insensitive, ascending, streams skipped ──
    const auto pls = temp.path / "Liste.pls";
    write(pls, "[playlist]\r\nfile3=" + text_of(third) + "\r\nFile1=\"" + text_of(first) + "\"\r\n" +
                   "File2=http://example.invalid/x.mp3\r\nfile4=media/Zweite.mp3\r\nNumberOfEntries=4\r\n");
    const auto pls_entries = parse_playlist(pls);
    require(pls_entries.size() == 3 && pls_entries[0] == text_of(first) &&
                pls_entries[1] == text_of(third) && pls_entries[2] == text_of(second),
            "The PLS entries are wrong");

    // ── XSPF: namespace, CDATA, a location outside the list, a stream ──
    const auto xspf = temp.path / "Liste.xspf";
    write(xspf, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                "<playlist version=\"1\" xmlns=\"http://xspf.org/ns/0/\">\n"
                "  <location>" + text_of(second) + "</location>\n"
                "  <trackList>\n"
                "    <track><location><![CDATA[" + text_of(first) + "]]></location></track>\n"
                "    <track><location>file:///" + text_of(second) + "</location></track>\n"
                "    <track><location>http://example.invalid/y.mp3</location></track>\n"
                "  </trackList>\n"
                "</playlist>\n");
    const auto xspf_entries = parse_playlist(xspf);
    require(xspf_entries.size() == 2 && xspf_entries[0] == text_of(first) &&
                xspf_entries[1] == text_of(second),
            "The XSPF entries are wrong");
    rejects([&] { parse_playlist(temp.path / "Liste.txt"); }, "An unknown playlist format was parsed");

    // ── existence resolution: plain, quoted, escaped, file URI ──
    require(resolve_existing_playlist_path(text_of(first)) == text_of(first), "A plain path was not resolved");
    require(resolve_existing_playlist_path("\"" + text_of(first) + "\"") == text_of(first),
            "A quoted path was not resolved");
    const auto spaced = touch(media, "Mit Leerzeichen.mp3");
    std::string encoded;
    for (const char ch : "file:///" + text_of(spaced)) {
        if (ch == ' ') encoded += "%20";
        else encoded += ch;
    }
    require(resolve_existing_playlist_path(encoded) == text_of(spaced),
            "A percent-escaped URI was not resolved");
#if defined(_WIN32)
    for (const auto* uri : {"file://C%3A%5CMusic%5CTrack%201.mp3", "file://C:/Music/Track%201.mp3",
                            "file:///C:/Music/Track%201.mp3", "file://localhost/C:/Music/Track%201.mp3"})
        require(resolve_playlist_entry(uri, temp.path) == R"(C:\Music\Track 1.mp3)",
                "A Windows file URI lost the drive letter or its escaped characters");
#endif
    require(resolve_existing_playlist_path("http://example.invalid/x.mp3") == std::nullopt,
            "A stream resolved to a file");
    require(resolve_existing_playlist_path(text_of(temp.path / "missing.mp3")) == std::nullopt,
            "A missing file was resolved");
}

int probe(const std::vector<std::string>& arguments) {
    fs::path playlist;
    std::vector<fs::path> add, remove;
    std::string resolve;
    bool any = false;
    for (std::size_t at = 2; at < arguments.size(); ++at) {
        const auto& argument = arguments[at];
        if (argument == "--print" && at + 1 < arguments.size()) playlist = fs_path(arguments[++at]);
        else if (argument == "--print-any" && at + 1 < arguments.size()) {
            playlist = fs_path(arguments[++at]);
            any = true;
        } else if (argument == "--resolve" && at + 1 < arguments.size()) resolve = arguments[++at];
        else if (argument == "--edit" && at + 1 < arguments.size()) playlist = fs_path(arguments[++at]);
        else if (argument == "--add" && at + 1 < arguments.size()) add.push_back(fs_path(arguments[++at]));
        else if (argument == "--remove" && at + 1 < arguments.size()) remove.push_back(fs_path(arguments[++at]));
    }
    if (!resolve.empty()) {
        const auto found = resolve_existing_playlist_path(resolve);
        std::cout << (found ? *found : std::string("none")) << '\n';
        return 0;
    }
    if (playlist.empty()) throw std::invalid_argument("Missing playlist path");
    const auto entries = add.empty() && remove.empty()
                             ? (any ? parse_playlist(playlist) : parse_m3u(playlist))
                             : edit_m3u(playlist, add, remove);
    for (const auto& entry : entries) std::cout << entry << '\n';
    return 0;
}

int run(const std::vector<std::string>& arguments) {
    try {
        if (arguments.size() > 1 && arguments[1] == "--probe") return probe(arguments);
        checks();
        format_checks();
        std::cout << "Validated local M3U editing: tags, comments, streams, missing entries, BOM, newlines, "
                     "refusals; PLS/XSPF parsing and entry resolution\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

} // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> arguments;
    for (int at = 0; at < argc; ++at) arguments.push_back(utf8_of(argv[at]));
    return run(arguments);
}
#else
int main(int argc, char** argv) {
    return run(std::vector<std::string>(argv, argv + argc));
}
#endif
