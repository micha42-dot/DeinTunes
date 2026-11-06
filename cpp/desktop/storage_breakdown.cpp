// SPDX-License-Identifier: MIT
#include "storage_breakdown.hpp"
#include <algorithm>
#include <map>
#include <string>
#include <utility>

namespace deintunes::desktop::qt {
namespace {

// database_storage.py:14 — the shortest chunk header the walk accepts.
constexpr std::size_t k_min_chunk_header = 12;
// The reference recurses without a cap because a real database nests six deep.
// A malformed file must not exhaust the stack, so the port stops here.
constexpr std::size_t k_max_depth = 64;

std::uint32_t u32_at(std::span<const std::uint8_t> data, std::size_t offset) {
    if (offset + 4 > data.size()) return 0;
    return static_cast<std::uint32_t>(data[offset]) |
           (static_cast<std::uint32_t>(data[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(data[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(data[offset + 3]) << 24);
}

std::string type_at(std::span<const std::uint8_t> data, std::size_t offset) {
    if (offset + 4 > data.size()) return {};
    return std::string(reinterpret_cast<const char*>(data.data() + offset), 4);
}

// Python's "{:,}" for the detail lines.
QString group_digits(quint64 value) {
    const auto digits = std::to_string(value);
    QString grouped;
    grouped.reserve(static_cast<int>(digits.size()) + static_cast<int>(digits.size() / 3));
    int count = 0;
    for (auto position = digits.rbegin(); position != digits.rend(); ++position) {
        if (count != 0 && count % 3 == 0) grouped.prepend(QLatin1Char(','));
        grouped.prepend(QLatin1Char(*position));
        ++count;
    }
    return grouped;
}

// database_storage.py:642-651.
QString count_detail(quint64 count, const QString& noun) {
    return group_digits(count) + QLatin1Char(' ') + noun +
           (count == 1 ? QString{} : QStringLiteral("s"));
}

QString mhod_detail(quint64 count, quint64 payload_bytes) {
    auto detail = count_detail(count, QStringLiteral("MHOD"));
    if (payload_bytes)
        detail += QStringLiteral("; ") + group_digits(payload_bytes) + QStringLiteral(" string bytes");
    return detail;
}

struct ChunkRecord {
    std::string chunk_type;
    std::size_t offset = 0;
    quint64 header_length = 0;
    quint64 total_length = 0;
    std::vector<ChunkRecord> children;
    std::optional<std::uint32_t> mhod_type;
    quint64 string_payload_bytes = 0;
};

// database_storage.py:580-603 — how a chunk declares its body and child count.
// The "list" chunks carry their children after a bare header and get their
// length from the walk instead of the header.
std::pair<quint64, quint64> resolve_chunk_shape(std::span<const std::uint8_t> data,
                                                std::size_t offset,
                                                const std::string& chunk_type,
                                                quint64 header_length,
                                                std::uint32_t word3) {
    const auto at_least_header = std::max<quint64>(word3, header_length);
    if (chunk_type == "mhbd")
        return {at_least_header, u32_at(data, offset + 0x14)};
    if (chunk_type == "mhsd") {
        const auto dataset_type = u32_at(data, offset + 0x0C);
        return {at_least_header, dataset_type == 9 ? 0 : 1};
    }
    if (chunk_type == "mhlt" || chunk_type == "mhla" || chunk_type == "mhli" || chunk_type == "mhlp")
        return {header_length, word3};
    if (chunk_type == "mhyp")
        return {at_least_header,
                static_cast<quint64>(u32_at(data, offset + 0x0C)) + u32_at(data, offset + 0x10)};
    if (chunk_type == "mhod")
        return {at_least_header, 0};
    if (chunk_type == "mhit" || chunk_type == "mhia" || chunk_type == "mhii" || chunk_type == "mhip")
        return {at_least_header, u32_at(data, offset + 0x0C)};
    return {at_least_header, 0};
}

// database_storage.py:612-625 — the bytes a string MHOD really spends on text.
quint64 mhod_string_payload_bytes(std::span<const std::uint8_t> data,
                                  std::size_t offset,
                                  quint64 total_length,
                                  std::uint32_t mhod_type) {
    const bool standard_string = (mhod_type > 0 && mhod_type < 15) ||
                                 (mhod_type > 17 && mhod_type < 45) ||
                                 (mhod_type > 199 && mhod_type < 205) || mhod_type == 300;
    if (standard_string) {
        const auto declared = static_cast<quint64>(u32_at(data, offset + 0x1C));
        return std::min(declared, total_length > 0x28 ? total_length - 0x28 : 0);
    }
    if (mhod_type == 15 || mhod_type == 16)
        return total_length > 24 ? total_length - 24 : 0;
    return 0;
}

// database_storage.py:521-577 — one chunk with its children. The walk never
// moves past `boundary` and never reads outside `data`.
std::optional<ChunkRecord> walk_chunk(std::span<const std::uint8_t> data,
                                      std::size_t offset,
                                      std::size_t boundary,
                                      std::size_t depth,
                                      std::size_t& next_offset) {
    next_offset = offset;
    if (depth > k_max_depth) return std::nullopt;
    if (offset + k_min_chunk_header > data.size() || offset >= boundary) return std::nullopt;

    ChunkRecord record;
    record.chunk_type = type_at(data, offset);
    record.offset = offset;
    record.header_length = u32_at(data, offset + 4);
    const auto word3 = u32_at(data, offset + 8);
    if (record.header_length < k_min_chunk_header) return std::nullopt;
    if (offset + static_cast<std::size_t>(record.header_length) > data.size()) {
        next_offset = data.size();
        return std::nullopt;
    }

    const auto shape =
        resolve_chunk_shape(data, offset, record.chunk_type, record.header_length, word3);
    quint64 max_length = std::min<quint64>(shape.first, data.size() - offset);
    const bool list_chunk = record.chunk_type == "mhlt" || record.chunk_type == "mhla" ||
                            record.chunk_type == "mhli" || record.chunk_type == "mhlp";
    // The database and its lists get their reach from the walk, not the header:
    // a list is exactly its header, a database exactly the rest of the file.
    if (record.chunk_type == "mhbd") max_length = data.size() - offset;
    if (list_chunk) max_length = record.header_length;

    std::size_t child_offset = offset + static_cast<std::size_t>(record.header_length);
    std::size_t child_boundary = boundary;
    if (!list_chunk)
        child_boundary = max_length
                             ? std::min<std::size_t>(data.size(), offset + static_cast<std::size_t>(max_length))
                             : boundary;
    for (quint64 index = 0; index < shape.second; ++index) {
        std::size_t next = child_offset;
        auto child = walk_chunk(data, child_offset, child_boundary, depth + 1, next);
        if (!child || next <= child_offset) break;
        record.children.push_back(std::move(*child));
        child_offset = next;
    }
    if (list_chunk)
        max_length = std::max<quint64>(record.header_length, child_offset - offset);

    record.total_length = max_length;
    if (record.chunk_type == "mhod") {
        record.mhod_type = u32_at(data, offset + 0x0C);
        record.string_payload_bytes =
            mhod_string_payload_bytes(data, offset, max_length, *record.mhod_type);
    }
    next_offset = offset + static_cast<std::size_t>(max_length);
    return record;
}

struct DataObjectAccumulator {
    std::optional<std::uint32_t> mhod_type;
    quint64 bytes_used = 0;
    quint64 count = 0;
    quint64 payload_bytes = 0;
};

struct ContainerAccumulator {
    QString label;
    QString kind = QStringLiteral("container");
    quint64 bytes_used = 0;
    quint64 header_bytes = 0;
    quint64 count = 0;
    std::map<QString, DataObjectAccumulator> data_objects;
    std::map<QString, ContainerAccumulator> children;
};

// database_storage.py:416-442 — children are grouped by their readable label,
// so all tracks of a list share one accumulator and `count` counts them.
void accumulate_container(ContainerAccumulator& accumulator, const ChunkRecord& chunk) {
    accumulator.bytes_used += chunk.total_length;
    accumulator.header_bytes += chunk.header_length;
    ++accumulator.count;
    for (const auto& child : chunk.children) {
        if (child.chunk_type == "mhod") {
            auto& stats = accumulator.data_objects[storage_mhod_label(child.mhod_type)];
            if (!stats.mhod_type) stats.mhod_type = child.mhod_type;
            stats.bytes_used += child.total_length;
            ++stats.count;
            stats.payload_bytes += child.string_payload_bytes;
            continue;
        }
        const auto label = storage_chunk_label(child.chunk_type);
        auto found = accumulator.children.find(label);
        if (found == accumulator.children.end()) {
            ContainerAccumulator fresh;
            fresh.label = label;
            found = accumulator.children.emplace(label, std::move(fresh)).first;
        }
        accumulate_container(found->second, child);
    }
}

// database_storage.py:503-518 — one leaf per MHOD type, largest first.
std::vector<StorageBreakdownNode> data_object_nodes(
    const std::map<QString, DataObjectAccumulator>& data_objects) {
    std::vector<std::pair<QString, const DataObjectAccumulator*>> ordered;
    ordered.reserve(data_objects.size());
    for (const auto& entry : data_objects) ordered.emplace_back(entry.first, &entry.second);
    std::sort(ordered.begin(), ordered.end(), [](const auto& left, const auto& right) {
        if (left.second->bytes_used != right.second->bytes_used)
            return left.second->bytes_used > right.second->bytes_used;
        return left.first.toLower() < right.first.toLower();
    });
    std::vector<StorageBreakdownNode> nodes;
    nodes.reserve(ordered.size());
    for (const auto& entry : ordered) {
        StorageBreakdownNode node;
        node.label = entry.first;
        node.bytes = entry.second->bytes_used;
        node.detail = mhod_detail(entry.second->count, entry.second->payload_bytes);
        node.kind = QStringLiteral("mhod");
        node.mhod_type = entry.second->mhod_type;
        nodes.push_back(std::move(node));
    }
    return nodes;
}

// database_storage.py:444-500 — Header, grouped data objects, the child
// containers largest first, and whatever the walk could not attribute.
StorageBreakdownNode container_node(const ContainerAccumulator& accumulator,
                                    const QString& detail,
                                    const QString& kind) {
    StorageBreakdownNode node;
    node.label = accumulator.label;
    node.bytes = accumulator.bytes_used;
    node.detail = detail.isEmpty() ? count_detail(accumulator.count, QStringLiteral("chunk"))
                                   : detail;
    node.kind = kind.isEmpty() ? accumulator.kind : kind;

    if (accumulator.header_bytes) {
        StorageBreakdownNode header;
        header.label = QStringLiteral("Header");
        header.bytes = accumulator.header_bytes;
        header.detail = count_detail(accumulator.count, QStringLiteral("chunk"));
        header.kind = QStringLiteral("chunk_header");
        node.children.push_back(std::move(header));
    }

    quint64 data_object_total = 0;
    quint64 data_object_count = 0;
    for (const auto& entry : accumulator.data_objects) {
        data_object_total += entry.second.bytes_used;
        data_object_count += entry.second.count;
    }
    if (!accumulator.data_objects.empty()) {
        StorageBreakdownNode group;
        group.label = QStringLiteral("Data objects");
        group.bytes = data_object_total;
        group.detail = count_detail(data_object_count, QStringLiteral("MHOD"));
        group.kind = QStringLiteral("mhod_group");
        group.children = data_object_nodes(accumulator.data_objects);
        node.children.push_back(std::move(group));
    }

    std::vector<std::pair<QString, const ContainerAccumulator*>> ordered;
    ordered.reserve(accumulator.children.size());
    quint64 child_total = 0;
    for (const auto& entry : accumulator.children) {
        ordered.emplace_back(entry.first, &entry.second);
        child_total += entry.second.bytes_used;
    }
    std::sort(ordered.begin(), ordered.end(), [](const auto& left, const auto& right) {
        if (left.second->bytes_used != right.second->bytes_used)
            return left.second->bytes_used > right.second->bytes_used;
        return left.first.toLower() < right.first.toLower();
    });
    for (const auto& entry : ordered)
        node.children.push_back(container_node(*entry.second, QString{}, QString{}));

    const auto accounted = accumulator.header_bytes + data_object_total + child_total;
    if (accumulator.bytes_used > accounted) {
        StorageBreakdownNode rest;
        rest.label = QStringLiteral("Unattributed bytes");
        rest.bytes = accumulator.bytes_used - accounted;
        rest.detail = QStringLiteral("Padding, unsupported payloads, or unread chunk bodies.");
        rest.kind = QStringLiteral("unknown");
        node.children.push_back(std::move(rest));
    }
    return node;
}

// database_storage.py:214-244 — the text one string MHOD stores.
std::optional<StorageFieldValue> decode_field_value(std::span<const std::uint8_t> data,
                                                    const ChunkRecord& record) {
    if (!record.mhod_type || !is_truncatable_mhod_type(*record.mhod_type)) return std::nullopt;

    std::size_t payload_start = record.offset + static_cast<std::size_t>(record.header_length);
    std::size_t payload_end = record.offset + static_cast<std::size_t>(record.total_length);
    if (payload_start > data.size() || payload_start > payload_end) return std::nullopt;

    bool utf8 = false;
    if (*record.mhod_type == 15 || *record.mhod_type == 16) {
        payload_end = std::min(payload_end, data.size());
        utf8 = true;
    } else {
        payload_start = record.offset + 0x28;
        const auto declared = static_cast<std::size_t>(u32_at(data, record.offset + 0x1C));
        payload_end = std::min({payload_end, payload_start + declared, data.size()});
        if (payload_start > payload_end) return std::nullopt;
        utf8 = u32_at(data, record.offset + 0x18) == 2;
    }
    const auto payload = data.subspan(payload_start, payload_end - payload_start);

    QString text;
    if (utf8) {
        text = QString::fromUtf8(reinterpret_cast<const char*>(payload.data()),
                                 static_cast<int>(payload.size()));
    } else {
        // Little-endian UTF-16 without an alignment assumption; a trailing odd
        // byte is dropped, the way Python's "errors=replace" tolerates it.
        text.reserve(static_cast<int>(payload.size() / 2));
        for (std::size_t index = 0; index + 1 < payload.size(); index += 2)
            text.append(QChar(static_cast<char16_t>(static_cast<unsigned>(payload[index]) |
                                                   (static_cast<unsigned>(payload[index + 1]) << 8))));
    }
    while (!text.isEmpty() && text.back() == QChar(u'\0')) text.chop(1);

    StorageFieldValue value;
    value.value = std::move(text);
    value.bytes = static_cast<quint64>(payload.size());
    return value;
}

void collect_field_values(std::span<const std::uint8_t> data,
                          const ChunkRecord& record,
                          std::uint32_t mhod_type,
                          std::vector<StorageFieldValue>& values) {
    if (record.chunk_type == "mhod" && record.mhod_type && *record.mhod_type == mhod_type) {
        if (auto value = decode_field_value(data, record)) values.push_back(std::move(*value));
    }
    for (const auto& child : record.children)
        collect_field_values(data, child, mhod_type, values);
}

} // namespace

const StorageBreakdownNode* StorageBreakdownNode::find(const QString& wanted) const {
    if (label == wanted) return this;
    for (const auto& child : children)
        if (const auto* found = child.find(wanted)) return found;
    return nullptr;
}

// itunesdb_shared/constants.py:121-135.
QString storage_chunk_label(std::string_view chunk_type) {
    struct Label {
        std::string_view chunk;
        const char* readable;
    };
    static constexpr Label labels[] = {
        {"mhbd", "Database"},       {"mhsd", "Dataset"},
        {"mhlt", "Track List"},     {"mhlp", "Playlist or Podcast List"},
        {"mhla", "Album List"},     {"mhli", "Artist List"},
        {"mhlp_smart", "Smart Playlist List"},
        {"mhia", "Album Item"},     {"mhii", "Artist Item"},
        {"mhit", "Track Item"},     {"mhyp", "Playlist"},
        {"mhod", "Data Object"},    {"mhip", "Playlist Item"},
    };
    for (const auto& entry : labels)
        if (entry.chunk == chunk_type) return QString::fromLatin1(entry.readable);
    return QString::fromStdString(std::string{chunk_type});
}

// database_storage.py:124-141.
bool is_truncatable_mhod_type(std::uint32_t mhod_type) {
    switch (mhod_type) {
    case 7: case 8: case 10: case 13: case 14:
    case 18: case 20: case 21: case 24: case 25: return true;
    default: return false;
    }
}

// itunesdb_shared/constants.py:154-212.
QString storage_mhod_label(std::optional<std::uint32_t> mhod_type) {
    if (!mhod_type) return QStringLiteral("Unknown MHOD");
    switch (*mhod_type) {
    case 1: return QStringLiteral("Title");
    case 2: return QStringLiteral("Location");
    case 3: return QStringLiteral("Album");
    case 4: return QStringLiteral("Artist");
    case 5: return QStringLiteral("Genre");
    case 6: return QStringLiteral("Filetype");
    case 7: return QStringLiteral("eq_setting");
    case 8: return QStringLiteral("Comment");
    case 9: return QStringLiteral("Category");
    case 10: return QStringLiteral("Lyrics");
    case 12: return QStringLiteral("Composer");
    case 13: return QStringLiteral("Grouping");
    case 14: return QStringLiteral("Description Text");
    case 15: return QStringLiteral("Podcast Enclosure URL");
    case 16: return QStringLiteral("Podcast RSS URL");
    case 17: return QStringLiteral("Chapter Data");
    case 18: return QStringLiteral("Subtitle");
    case 19: return QStringLiteral("Show");
    case 20: return QStringLiteral("Episode");
    case 21: return QStringLiteral("TV Network");
    case 22: return QStringLiteral("Album Artist");
    case 23: return QStringLiteral("Sort Artist");
    case 24: return QStringLiteral("Track Keywords");
    case 25: return QStringLiteral("Show Locale");
    case 26: return QStringLiteral("iTunes Store Asset Info");
    case 27: return QStringLiteral("Sort Title");
    case 28: return QStringLiteral("Sort Album");
    case 29: return QStringLiteral("Sort Album Artist");
    case 30: return QStringLiteral("Sort Composer");
    case 31: return QStringLiteral("Sort Show");
    case 32: return QStringLiteral("Unknown for Video Track");
    case 33: return QStringLiteral("Unknown (33)");
    case 34: return QStringLiteral("Unknown (34)");
    case 35: return QStringLiteral("Unknown (35)");
    case 36: return QStringLiteral("Unknown (36)");
    case 37: return QStringLiteral("Content Provider");
    case 38: return QStringLiteral("Unknown (38)");
    case 39: return QStringLiteral("Copyright");
    case 40: return QStringLiteral("Unknown (40)");
    case 41: return QStringLiteral("Unknown (41)");
    case 42: return QStringLiteral("Encoding Quality Descriptor");
    case 43: return QStringLiteral("Purchase Account");
    case 44: return QStringLiteral("Purchaser Name");
    case 50: return QStringLiteral("Smart Playlist Data");
    case 51: return QStringLiteral("Smart Playlist Rules");
    case 52: return QStringLiteral("Library Playlist Index");
    case 53: return QStringLiteral("Library Playlist Jump Table");
    case 55: return QStringLiteral("Playlist Property Plist");
    case 100: return QStringLiteral("Column Size or Playlist Order");
    case 102: return QStringLiteral("Playlist Settings (binary)");
    case 200: return QStringLiteral("Album (Used by Album Item)");
    case 201: return QStringLiteral("Artist (Used by Album Item)");
    case 202: return QStringLiteral("Sort Artist (Used by Album Item)");
    case 203: return QStringLiteral("Podcast URL (Used by Album Item)");
    case 204: return QStringLiteral("Show (Used by Album Item)");
    case 300: return QStringLiteral("Artist (Used by Artist Item)");
    default: break;
    }
    return QStringLiteral("MHOD %1").arg(*mhod_type);
}

StorageBreakdownNode build_classic_storage_tree(std::span<const std::uint8_t> data,
                                               quint64 physical_bytes) {
    // database_storage.py:382-413.
    StorageBreakdownNode failure;
    failure.label = QStringLiteral("iTunesDB");
    failure.bytes = data.size();
    failure.kind = QStringLiteral("error");
    if (data.size() < k_min_chunk_header) {
        failure.detail = QStringLiteral("File is too small to inspect.");
        return failure;
    }
    std::size_t next_offset = 0;
    const auto root = walk_chunk(data, 0, data.size(), 0, next_offset);
    if (!root) {
        failure.detail = QStringLiteral("Could not read chunk headers.");
        return failure;
    }

    QString detail = group_digits(data.size()) + QStringLiteral(" logical bytes");
    if (physical_bytes != data.size())
        detail = group_digits(physical_bytes) + QStringLiteral(" physical bytes; ") + detail;

    ContainerAccumulator accumulator;
    accumulator.label = QStringLiteral("iTunesDB");
    accumulator.kind = QStringLiteral("classic_database");
    accumulate_container(accumulator, *root);
    return container_node(accumulator, detail, QStringLiteral("classic_database"));
}

std::vector<StorageFieldValue> read_storage_field_values(std::span<const std::uint8_t> data,
                                                        std::uint32_t mhod_type) {
    // database_storage.py:170-197.
    std::vector<StorageFieldValue> values;
    if (!is_truncatable_mhod_type(mhod_type)) return values;
    if (data.size() < k_min_chunk_header) return values;
    std::size_t next_offset = 0;
    const auto root = walk_chunk(data, 0, data.size(), 0, next_offset);
    if (!root) return values;
    collect_field_values(data, *root, mhod_type, values);
    return values;
}

} // namespace deintunes::desktop::qt

