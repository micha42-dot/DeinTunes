// SPDX-License-Identifier: MIT
#include "deintunes/ipod/mhod_codec.hpp"
#include <algorithm>
#include <iostream>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class Error, class Operation> void rejects(Operation operation, const char* message) {
    try { operation(); }
    catch (const Error&) { return; }
    throw std::runtime_error(message);
}
void put(Bytes& bytes, std::size_t at, std::uint32_t value, bool big = false) {
    for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * (big ? 3 - i : i)));
}
void text_checks() {
    require(write_mhod_text(1, "").empty() && write_mhod_url(15, "").empty(), "Empty metadata emitted");
    const auto text = write_mhod_text(1, "A", {1, 2, 3, 4});
    require(text.size() == 42 && text[12] == 1 && text[16] == 1 && text[20] == 2 && text[24] == 1 && text[28] == 2 &&
            text[32] == 3 && text[36] == 4 && text[40] == 'A' && text[41] == 0, "Text MHOD layout differs");
    const auto long_title = write_mhod_text(1, std::string(2047, 'a') + "\xf0\x9f\x8e\xa7");
    require(long_title.size() == 40 + 4094, "Text budget split a surrogate pair");
    require(write_mhod_text(14, std::string(10000, 'a')).size() == 40 + 8192, "Description budget differs");
    const auto url = write_mhod_url(15, std::string(4095, 'a') + "\xf0\x9f\x8e\xa7");
    require(url.size() == 24 + 4095, "URL budget split a UTF-8 sequence");
    rejects<std::invalid_argument>([] { write_mhod_text(17, "wrong"); }, "Chapter MHOD accepted text layout");
    rejects<std::invalid_argument>([] { write_mhod_url(1, "wrong"); }, "Title MHOD accepted URL layout");
    rejects<DatabaseError>([] { write_mhod_text(1, std::string(16 * 1024 * 1024 + 1, 'a')); }, "Text input budget ignored");
}
void chapter_checks() {
    const std::vector<Chapter> chapters{{123, "A"}};
    auto bytes = write_chapter_data(chapters, {1, 2, 3});
    require(bytes.size() == 128 && bytes[8] == 128 && bytes[12] == 17 && bytes[24] == 1 && bytes[28] == 2 && bytes[32] == 3,
            "Chapter MHOD/preamble layout differs");
    auto parsed = read_chapter_data(bytes);
    require(parsed.root.type == "sean" && parsed.root.children.size() == 2 && parsed.root.children[1].type == "hedr", "Chapter tree layout differs");
    require(parsed.root.children[0].start_ms == 123 && parsed.root.children[0].children[0].text == "A", "Chapter values lost");
    require(write_chapter_data(parsed) == bytes, "Chapter roundtrip changed bytes");
    require(write_chapter_blob(parsed) == Bytes(bytes.begin() + 24, bytes.end()), "SQLite chapter body differs");
    require(write_chapter_blob(read_chapter_blob(write_chapter_blob(parsed))) == write_chapter_blob(parsed), "SQLite chapter body roundtrip differs");
    parsed.source_header.resize(32, 0xa5);
    parsed.source_header[16] = 0xa5;
    parsed.root.trailing_bytes = {1, 2, 3};
    parsed.root.children[0].source_header[16] = 0xff;
    parsed.root.children[0].children[0].trailing_bytes = {4, 5, 6};
    parsed.trailing_bytes = {7, 8, 9};
    ChapterAtom opaque; opaque.type = std::string("\xa9" "ab\0", 4); opaque.payload = {0, 0xff, 1};
    parsed.root.children.insert(parsed.root.children.begin() + 1, opaque);
    bytes = write_chapter_data(parsed);
    require(write_chapter_data(read_chapter_data(bytes)) == bytes, "Opaque chapter data changed");
    parsed = read_chapter_data(bytes);
    parsed.root.children[0].start_ms = 987;
    parsed.root.children[0].children[0].text = "Gr\xc3\xbc\xc3\x9f" "e \xf0\x9f\x8e\xa7";
    const auto edited = read_chapter_data(write_chapter_data(parsed));
    require(edited.root.children[0].start_ms == 987 && edited.root.children[0].children[0].text == parsed.root.children[0].children[0].text, "Chapter edit lost");
    require(edited.root.children[1].payload == opaque.payload && edited.root.children[0].source_header[16] == 0xff &&
            edited.trailing_bytes == parsed.trailing_bytes && edited.root.trailing_bytes == parsed.root.trailing_bytes &&
            edited.root.children[0].children[0].trailing_bytes == parsed.root.children[0].children[0].trailing_bytes,
            "Chapter edit discarded unrelated bytes");
    bytes = write_chapter_data(chapters);
    for (std::size_t n = 0; n < bytes.size(); ++n) {
        Bytes prefix(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(n));
        if (n >= 12) put(prefix, 8, static_cast<std::uint32_t>(n));
        rejects<DatabaseError>([&] { read_chapter_data(prefix); }, "Truncated chapter data accepted");
    }
    auto broken = bytes; put(broken, 76, 1000, true);
    rejects<DatabaseError>([&] { read_chapter_data(broken); }, "Child atom crossed parent boundary");
    broken = bytes; put(broken, 48, 0xffffffff, true);
    rejects<DatabaseError>([&] { read_chapter_data(broken); }, "Impossible atom count accepted");
    ChapterDocument document = read_chapter_data(bytes);
    for (unsigned i = 0; i < 18; ++i) {
        ChapterAtom parent; parent.type = "sean"; parent.children.push_back(std::move(document.root)); document.root = std::move(parent);
    }
    rejects<DatabaseError>([&] { write_chapter_data(document); }, "Chapter write depth budget ignored");
    // Independent deeply nested read vector, bypassing the guarded encoder.
    Bytes body(20); std::copy_n("sean", 4, body.begin() + 4); put(body, 0, 20, true);
    for (unsigned i = 0; i < 18; ++i) {
        Bytes parent(20); std::copy_n("sean", 4, parent.begin() + 4);
        put(parent, 0, static_cast<std::uint32_t>(20 + body.size()), true); put(parent, 12, 1, true);
        parent.insert(parent.end(), body.begin(), body.end()); body = std::move(parent);
    }
    broken.assign(bytes.begin(), bytes.begin() + 36); broken.insert(broken.end(), body.begin(), body.end());
    put(broken, 8, static_cast<std::uint32_t>(broken.size()));
    rejects<DatabaseError>([&] { read_chapter_data(broken); }, "Chapter read depth budget ignored");
    document = read_chapter_data(bytes); document.root.children.resize(4096);
    rejects<DatabaseError>([&] { write_chapter_data(document); }, "Chapter node budget ignored");
    document = read_chapter_data(bytes); document.trailing_bytes.resize(16 * 1024 * 1024);
    rejects<DatabaseError>([&] { write_chapter_data(document); }, "Chapter byte budget ignored");
    std::vector<Chapter> excessive(501);
    rejects<DatabaseError>([&] { write_chapter_data(excessive); }, "Authoring chapter count budget ignored");
}
}
int main() {
    try {
        text_checks(); chapter_checks();
        std::cout << "Validated MHOD text/URL budgets, chapter boundaries, edits and opaque preservation\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
