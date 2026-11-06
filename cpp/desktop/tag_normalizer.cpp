// SPDX-License-Identifier: MIT
#include "tag_normalizer.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <algorithm>

namespace deintunes::desktop::qt {
namespace {

// ipodTagNormalizer.py _CONTROL_RE / _SPACE_RE. Python matches str patterns in
// Unicode mode, so the whitespace class uses Unicode properties as well.
const QRegularExpression& control_re() {
    static const QRegularExpression re(QStringLiteral("[\\x00-\\x08\\x0b\\x0c\\x0e-\\x1f]"));
    return re;
}
const QRegularExpression& space_re() {
    static const QRegularExpression re(QStringLiteral("\\s+"), QRegularExpression::UseUnicodePropertiesOption);
    return re;
}
// _LEADING_ARTICLE_RE: ^(a|an|the)\s+(.+)$
const QRegularExpression& leading_article_re() {
    static const QRegularExpression re(QStringLiteral("^(a|an|the)\\s+(.+)$"),
                                       QRegularExpression::CaseInsensitiveOption |
                                           QRegularExpression::UseUnicodePropertiesOption);
    return re;
}
// _FEAT_IN_TITLE_RE: \s(?:\(|\[)?(?:feat\.?|ft\.?|featuring)\s+.+(?:\)|\])?\s*$
const QRegularExpression& feat_in_title_re() {
    static const QRegularExpression re(
        QStringLiteral("\\s(?:\\(|\\[)?(?:feat\\.?|ft\\.?|featuring)\\s+.+(?:\\)|\\])?\\s*$"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    return re;
}
// _featured_suffix_from_artist strips this prefix before the remainder is used.
const QRegularExpression& featured_prefix_re() {
    static const QRegularExpression re(QStringLiteral("^(?:feat\\.?|ft\\.?|featuring|with)\\s+"),
                                       QRegularExpression::CaseInsensitiveOption);
    return re;
}

QString q(std::string_view value) { return QString::fromUtf8(value.data(), static_cast<int>(value.size())); }

// _norm: _clean_text(value).casefold(). The folded form is also the group key.
QString norm(std::string_view value) { return q(clean_tag_text(value)).toCaseFolded(); }

const std::string& text_of(const TagScanTrack& track, TagField field) {
    switch (field) {
    case TagField::title: return track.title;
    case TagField::artist: return track.artist;
    case TagField::album: return track.album;
    case TagField::album_artist: return track.album_artist;
    case TagField::composer: return track.composer;
    case TagField::sort_title: return track.sort_title;
    case TagField::sort_artist: return track.sort_artist;
    case TagField::sort_album: return track.sort_album;
    case TagField::sort_album_artist: return track.sort_album_artist;
    case TagField::sort_composer: return track.sort_composer;
    case TagField::sort_show: return track.sort_show;
    case TagField::compilation_flag: break;
    }
    return track.title;
}

} // namespace

std::string_view tag_field_key(TagField field) noexcept {
    switch (field) {
    case TagField::title: return "Title";
    case TagField::artist: return "Artist";
    case TagField::album: return "Album";
    case TagField::album_artist: return "Album Artist";
    case TagField::composer: return "Composer";
    case TagField::sort_title: return "Sort Title";
    case TagField::sort_artist: return "Sort Artist";
    case TagField::sort_album: return "Sort Album";
    case TagField::sort_album_artist: return "Sort Album Artist";
    case TagField::sort_composer: return "Sort Composer";
    case TagField::sort_show: return "Sort Show";
    case TagField::compilation_flag: return "compilation_flag";
    }
    return {};
}

std::uint32_t tag_field_mhod_type(TagField field) noexcept {
    // generated_fields.hpp smart_host_fields metadata_type column.
    switch (field) {
    case TagField::title: return 1;
    case TagField::album: return 3;
    case TagField::artist: return 4;
    case TagField::composer: return 12;
    case TagField::album_artist: return 22;
    case TagField::sort_artist: return 23;
    case TagField::sort_title: return 27;
    case TagField::sort_album: return 28;
    case TagField::sort_album_artist: return 29;
    case TagField::sort_composer: return 30;
    case TagField::sort_show: return 31;
    case TagField::compilation_flag: return 0;
    }
    return 0;
}

std::string clean_tag_text(std::string_view value) {
    if (value.empty()) return {};
    auto text = q(value);
    text.remove(control_re());
    text.replace(space_re(), QStringLiteral(" "));
    return text.trimmed().toStdString();
}

namespace {

// Counter(values).most_common(1)[0][0]: most frequent, ties keep first appearance.
QString most_common_by_frequency(const QStringList& values) {
    if (values.isEmpty()) return {};
    QString best = values.first();
    qsizetype best_count = 0;
    QSet<QString> seen;
    for (const auto& candidate : values) {
        if (seen.contains(candidate)) continue;
        seen.insert(candidate);
        const auto count = values.count(candidate);
        if (count > best_count) { best = candidate; best_count = count; }
    }
    return best;
}

// _most_common_text: sorted by (-count, casefold, original); first element wins.
QString most_common_text(const QStringList& values) {
    if (values.isEmpty()) return {};
    QStringList unique;
    QSet<QString> seen;
    for (const auto& value : values) {
        if (seen.contains(value)) continue;
        seen.insert(value);
        unique << value;
    }
    std::sort(unique.begin(), unique.end(), [&values](const QString& left, const QString& right) {
        const auto left_count = values.count(left), right_count = values.count(right);
        if (left_count != right_count) return left_count > right_count;
        const auto left_fold = left.toCaseFolded(), right_fold = right.toCaseFolded();
        if (left_fold != right_fold) return left_fold < right_fold;
        return left < right;
    });
    return unique.first();
}

// _intelligent_sort_value: "The Beatles" -> "Beatles, The".
QString intelligent_sort_value(std::string_view value) {
    const auto text = q(clean_tag_text(value));
    const auto match = leading_article_re().match(text);
    if (!match.hasMatch()) return text;
    return match.captured(2) + QStringLiteral(", ") + match.captured(1);
}

// _featured_suffix_from_artist: "feat. Eminem" -> "Eminem".
QString featured_suffix_from_artist(std::string_view text) {
    QString stripped = q(clean_tag_text(text));
    stripped.remove(featured_prefix_re());
    static const QString brackets = QStringLiteral(" ()[]");
    while (!stripped.isEmpty() && brackets.contains(stripped.front())) stripped.remove(0, 1);
    while (!stripped.isEmpty() && brackets.contains(stripped.back())) stripped.chop(1);
    return stripped;
}

// _TagFixAccumulator: a queue that reports the *pending* value for a field and
// collapses a change back to "no change" when it equals the source value again.
class Accumulator {
public:
    explicit Accumulator(const std::vector<TagScanTrack>& tracks) : tracks_(tracks) {}

    QString current(std::size_t index, TagField field) const {
        if (field == TagField::compilation_flag)
            return compilation_.contains(index) || tracks_[index].compilation_flag ? QStringLiteral("1")
                                                                                   : QStringLiteral("0");
        if (const auto found = changes_.find(index); found != changes_.end()) {
            if (const auto edit = found->second.find(field); edit != found->second.end()) return q(edit->second);
        }
        return q(text_of(tracks_[index], field));
    }

    void queue(std::size_t index, TagField field, const QString& value) {
        if (field == TagField::compilation_flag) {
            const bool want = value == QStringLiteral("1");
            if (current(index, field) == value) return;
            if (tracks_[index].compilation_flag == want) { compilation_.erase(index); return; }
            compilation_.insert(index);
            return;
        }
        if (current(index, field) == value) return;
        const auto source = q(text_of(tracks_[index], field));
        auto& track_changes = changes_[index];
        if (source == value) {
            track_changes.erase(field);
            if (track_changes.empty()) changes_.erase(index);
            return;
        }
        track_changes[field] = value.toStdString();
    }

    std::map<std::size_t, TagChanges> changes() const {
        std::map<std::size_t, TagChanges> result;
        for (const auto& [index, text] : changes_) result[index].text = text;
        for (const auto index : compilation_) result[index].compilation_flag = true;
        return result;
    }

private:
    const std::vector<TagScanTrack>& tracks_;
    std::map<std::size_t, std::map<TagField, std::string>> changes_;
    std::set<std::size_t> compilation_;
};

// _current_clean / _current_norm.
QString current_clean(const Accumulator& acc, std::size_t index, TagField field) {
    return q(clean_tag_text(acc.current(index, field).toStdString()));
}
QString current_norm(const Accumulator& acc, std::size_t index, TagField field) {
    return norm(acc.current(index, field).toStdString());
}

namespace {

using IndexGroup = std::vector<std::size_t>;
using AlbumKey = std::pair<QString, QString>;

// _album_groups: (norm Album, norm Album Artist or norm Artist) -> track indices.
std::map<AlbumKey, IndexGroup> album_groups(const Accumulator& acc, const std::vector<TagScanTrack>& tracks) {
    std::map<AlbumKey, IndexGroup> groups;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        const auto album = current_norm(acc, i, TagField::album);
        auto album_artist = current_norm(acc, i, TagField::album_artist);
        if (album_artist.isEmpty()) album_artist = current_norm(acc, i, TagField::artist);
        groups[AlbumKey{album, album_artist}].push_back(i);
    }
    return groups;
}

// _album_title_groups: norm Album -> track indices; an empty album never groups.
std::map<QString, IndexGroup> album_title_groups(const Accumulator& acc, const std::vector<TagScanTrack>& tracks) {
    std::map<QString, IndexGroup> groups;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        const auto album = current_norm(acc, i, TagField::album);
        if (!album.isEmpty()) groups[album].push_back(i);
    }
    return groups;
}

// _queue_text_cleanup: compare each scanned text field against its cleaned form.
void queue_text_cleanup(Accumulator& acc, const std::vector<TagScanTrack>& tracks, std::size_t index) {
    static constexpr std::array<TagField, k_tag_text_fields> fields{
        TagField::title, TagField::artist, TagField::album, TagField::album_artist, TagField::composer,
        TagField::sort_title, TagField::sort_artist, TagField::sort_album, TagField::sort_album_artist,
        TagField::sort_composer, TagField::sort_show};
    for (const auto field : fields) {
        const auto source = q(text_of(tracks[index], field));
        const auto cleaned = q(clean_tag_text(text_of(tracks[index], field)));
        if (cleaned != source) acc.queue(index, field, cleaned);
    }
}

// _is_compilation_group: any track already carries a truthy compilation flag,
// including one queued earlier in this run.
bool is_compilation_group(const Accumulator& acc, const IndexGroup& group) {
    for (const auto index : group)
        if (acc.current(index, TagField::compilation_flag) == QStringLiteral("1")) return true;
    return false;
}

// _queue_compilation_fields: stable album artist plus the compilation flag.
void queue_compilation_fields(Accumulator& acc, const IndexGroup& group) {
    for (const auto index : group) {
        acc.queue(index, TagField::album_artist, QStringLiteral("Various Artists"));
        acc.queue(index, TagField::compilation_flag, QStringLiteral("1"));
    }
}

// _queue_explicit_compilation_normalization.
void queue_explicit_compilation_normalization(Accumulator& acc, const IndexGroup& group) {
    if (!is_compilation_group(acc, group)) return;
    queue_compilation_fields(acc, group);
}

// _queue_inferred_compilation_marking.
void queue_inferred_compilation_marking(Accumulator& acc, const IndexGroup& group) {
    QSet<QString> artists, album_artists;
    for (const auto index : group) {
        const auto artist = current_norm(acc, index, TagField::artist);
        if (!artist.isEmpty()) artists.insert(artist);
        const auto album_artist = current_norm(acc, index, TagField::album_artist);
        if (!album_artist.isEmpty()) album_artists.insert(album_artist);
    }
    bool is_various = false;
    for (const auto& value : album_artists)
        if (value == QStringLiteral("various artists") || value == QStringLiteral("various") ||
            value == QStringLiteral("va")) { is_various = true; break; }
    if (artists.size() <= 1 && !is_various) return;
    if (!is_various && !album_artists.isEmpty()) return;
    queue_compilation_fields(acc, group);
}

// _queue_album_artist_unification: one canonical album artist per album group.
void queue_album_artist_unification(Accumulator& acc, const IndexGroup& group) {
    QStringList album_artists;
    for (const auto index : group) {
        const auto album_artist = current_clean(acc, index, TagField::album_artist);
        if (!album_artist.isEmpty()) album_artists << album_artist;
    }
    if (album_artists.isEmpty()) return;
    const auto canonical = most_common_by_frequency(album_artists);
    for (const auto index : group) {
        const auto artist = current_clean(acc, index, TagField::artist);
        if (!artist.isEmpty() && artist != canonical) acc.queue(index, TagField::artist, canonical);
        if (current_clean(acc, index, TagField::album_artist) != canonical)
            acc.queue(index, TagField::album_artist, canonical);
    }
}

// _queue_featured_artist_cleanup: move "feat." suffixes from Artist into Title.
void queue_featured_artist_cleanup(Accumulator& acc, const IndexGroup& group) {
    QStringList album_artists;
    for (const auto index : group) {
        const auto album_artist = current_clean(acc, index, TagField::album_artist);
        if (!album_artist.isEmpty()) album_artists << album_artist;
    }
    const auto canonical = most_common_by_frequency(album_artists);
    if (canonical.isEmpty()) return;
    static const QString separators = QStringLiteral(" -_/,+;&");
    for (const auto index : group) {
        const auto artist = current_clean(acc, index, TagField::artist);
        const auto title = current_clean(acc, index, TagField::title);
        if (artist.isEmpty() || artist == canonical) continue;
        if (!artist.toCaseFolded().startsWith(canonical.toCaseFolded())) continue;
        QString remainder = artist.mid(canonical.size());
        while (!remainder.isEmpty() && separators.contains(remainder.front())) remainder.remove(0, 1);
        while (!remainder.isEmpty() && separators.contains(remainder.back())) remainder.chop(1);
        if (remainder.isEmpty()) continue;
        const auto featured = featured_suffix_from_artist(remainder.toStdString());
        if (featured.isEmpty() || feat_in_title_re().match(title).hasMatch()) continue;
        acc.queue(index, TagField::artist, canonical);
        acc.queue(index, TagField::title, title + QStringLiteral(" (feat. ") + featured + QLatin1Char(')'));
    }
}

// _queue_unique_album_edits_for_collisions: disambiguate duplicate album titles
// by appending the artist, but only when the album carries an Album Artist.
void queue_unique_album_edits_for_collisions(Accumulator& acc, const std::vector<TagScanTrack>& tracks) {
    // album key -> artist -> track indices; presence remembers an Album Artist.
    std::map<QString, std::map<QString, IndexGroup>> by_album;
    std::map<QString, bool> album_artist_presence;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        const auto album = current_clean(acc, i, TagField::album);
        if (album.isEmpty()) continue;
        const auto album_key = norm(album.toStdString());
        const auto album_artist = current_clean(acc, i, TagField::album_artist);
        if (!album_artist.isEmpty()) album_artist_presence[album_key] = true;
        auto artist = album_artist;
        if (artist.isEmpty()) artist = current_clean(acc, i, TagField::artist);
        if (artist.isEmpty()) artist = QStringLiteral("Unknown Artist");
        by_album[album_key][artist].push_back(i);
    }
    for (const auto& [album_key, artist_groups] : by_album) {
        if (artist_groups.size() <= 1) continue;
        if (!album_artist_presence[album_key]) continue;
        for (const auto& [artist, indices] : artist_groups) {
            for (const auto index : indices) {
                const auto album = current_clean(acc, index, TagField::album);
                if (album.isEmpty() || artist.isEmpty()) continue;
                if (album.contains(QLatin1Char('(') + artist + QLatin1Char(')'))) continue;
                acc.queue(index, TagField::album, album + QStringLiteral(" (") + artist + QLatin1Char(')'));
            }
        }
    }
}

// _canonical_sort_value: prefer the generated "Body, Article" form; otherwise keep
// the most common existing sort value.
QString canonical_sort_value(const QString& display, const QStringList& existing_sorts) {
    const auto generated = intelligent_sort_value(display.toStdString());
    if (generated != display) return generated;
    if (!existing_sorts.isEmpty()) return most_common_text(existing_sorts);
    return generated;
}

// _queue_sort_pair_consistency: one sort value per distinct display value.
void queue_sort_pair_consistency(Accumulator& acc, const std::vector<TagScanTrack>& tracks,
                                 TagField display_field, TagField sort_field) {
    std::map<QString, IndexGroup> groups;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        const auto display_norm = current_norm(acc, i, display_field);
        if (!display_norm.isEmpty()) groups[display_norm].push_back(i);
    }
    for (const auto& [key, group] : groups) {
        QStringList displays;
        for (const auto index : group) {
            const auto display = current_clean(acc, index, display_field);
            if (!display.isEmpty()) displays << display;
        }
        if (displays.isEmpty()) continue;
        const auto display = most_common_text(displays);
        QStringList existing_sorts;
        for (const auto index : group) {
            const auto sort = current_clean(acc, index, sort_field);
            if (!sort.isEmpty()) existing_sorts << sort;
        }
        const auto canonical = canonical_sort_value(display, existing_sorts);
        if (canonical.isEmpty()) continue;
        for (const auto index : group)
            if (current_clean(acc, index, sort_field) != canonical) acc.queue(index, sort_field, canonical);
    }
}

// _queue_library_sort_consistency: the four display/sort pairs of the reference.
void queue_library_sort_consistency(Accumulator& acc, const std::vector<TagScanTrack>& tracks) {
    static constexpr std::array<std::pair<TagField, TagField>, 4> pairs{{
        {TagField::artist, TagField::sort_artist},
        {TagField::album_artist, TagField::sort_album_artist},
        {TagField::album, TagField::sort_album},
        {TagField::composer, TagField::sort_composer},
    }};
    for (const auto& [display, sort] : pairs) queue_sort_pair_consistency(acc, tracks, display, sort);
}

} // namespace

} // namespace

std::size_t TagFixSuggestion::changed_field_count() const noexcept {
    std::size_t count = 0;
    for (const auto& [index, changes] : changes_by_index) count += changes.size();
    return count;
}

TagProfile ipod_tag_profile(std::string_view family, std::string_view generation, bool uses_sqlite_db,
                            bool is_shuffle) {
    const auto family_text = q(family), generation_text = q(generation);
    const auto family_norm = family_text.toCaseFolded(), generation_norm = generation_text.toCaseFolded();
    TagProfile profile;
    profile.uses_sqlite_db = uses_sqlite_db;
    profile.is_shuffle = is_shuffle;
    // ipod_tag_profile: Cover Flow needs a classic, a 3rd-5th generation nano or a touch.
    profile.has_cover_flow = family_norm.contains(QStringLiteral("classic")) ||
                             (family_norm.contains(QStringLiteral("nano")) &&
                              (generation_norm.contains(QStringLiteral("3rd")) ||
                               generation_norm.contains(QStringLiteral("4th")) ||
                               generation_norm.contains(QStringLiteral("5th")))) ||
                             family_norm.contains(QStringLiteral("touch"));
    if (is_shuffle)
        profile.detail =
            "Shuffle: No visual browser, but VoiceOver still benefits from clean artist/title text.";
    else if (uses_sqlite_db)
        profile.detail = "SQLite Device: Newer nano databases are less dependent on legacy grouping, but tag "
                         "cleanup still reduces menu clutter.";
    else if (profile.has_cover_flow)
        profile.detail = "Cover Flow Device: Albums are listed by artist and album, while the rest of the OS "
                         "follows legacy grouping rules; Artist, album, composer, sort, and compilation fields "
                         "drive the visible browser more than Album Artist.";
    else
        profile.detail = "Legacy Grouping: Artist, album, composer, sort, and compilation fields drive the "
                         "visible browser more than Album Artist.";
    QStringList parts;
    if (!family_text.isEmpty()) parts << family_text;
    if (!generation_text.isEmpty()) parts << generation_text;
    const auto label = parts.join(QLatin1Char(' '));
    profile.label = label.isEmpty() ? "Generic iPod" : label.toStdString();
    profile.supports_album_artist_reliably = uses_sqlite_db || family_norm.contains(QStringLiteral("touch"));
    return profile;
}

namespace {

// Single text object of one type; two objects of a type are ambiguous and stay
// empty, matching desktop_library.cpp text() and read_media_tags' contract.
std::string scan_text(const ipod::MediaRecord& record, std::uint32_t type) {
    const ipod::MetadataObject* found = nullptr;
    for (const auto& object : record.metadata) {
        if (object.type != type) continue;
        if (found) return {};
        found = &object;
    }
    return found && found->text ? *found->text : std::string{};
}

} // namespace

std::vector<TagScanTrack> read_tag_scan_tracks(const ipod::DatabaseContent& database) {
    std::vector<TagScanTrack> tracks;
    tracks.reserve(database.tracks.size());
    for (const auto& record : database.tracks) {
        TagScanTrack track;
        track.chunk = record.chunk;
        // generated_fields.hpp smart_host_fields metadata_type column.
        track.title = scan_text(record, 1);
        track.album = scan_text(record, 3);
        track.artist = scan_text(record, 4);
        track.composer = scan_text(record, 12);
        track.album_artist = scan_text(record, 22);
        track.sort_artist = scan_text(record, 23);
        track.sort_title = scan_text(record, 27);
        track.sort_album = scan_text(record, 28);
        track.sort_album_artist = scan_text(record, 29);
        track.sort_composer = scan_text(record, 30);
        track.sort_show = scan_text(record, 31);
        if (const auto flag = database.field(record.chunk, "compilation_flag");
            flag && std::holds_alternative<std::uint64_t>(*flag))
            track.compilation_flag = std::get<std::uint64_t>(*flag) != 0;
        tracks.push_back(std::move(track));
    }
    return tracks;
}

TagFixSuggestion suggest_ipod_library_tag_fixes(std::span<const TagScanTrack> tracks, const TagProfile& profile) {
    TagFixSuggestion suggestion;
    suggestion.profile = profile;
    // The accumulator holds a reference to the scanned vector, so copy it first.
    const std::vector<TagScanTrack> source(tracks.begin(), tracks.end());
    Accumulator acc(source);
    for (std::size_t i = 0; i < source.size(); ++i) queue_text_cleanup(acc, source, i);
    if (!profile.is_shuffle) {
        if (!profile.supports_album_artist_reliably) {
            for (const auto& [album, group] : album_title_groups(acc, source))
                queue_inferred_compilation_marking(acc, group);
        }
        for (const auto& [key, group] : album_groups(acc, source))
            queue_explicit_compilation_normalization(acc, group);
        if (!profile.supports_album_artist_reliably) {
            for (const auto& [key, group] : album_groups(acc, source))
                if (!is_compilation_group(acc, group)) queue_featured_artist_cleanup(acc, group);
            for (const auto& [key, group] : album_groups(acc, source))
                if (!is_compilation_group(acc, group)) queue_album_artist_unification(acc, group);
            queue_unique_album_edits_for_collisions(acc, source);
        }
        queue_library_sort_consistency(acc, source);
    }
    // ipodTagNormalizer.py warnings for profiles that group by Artist only.
    if (!profile.supports_album_artist_reliably)
        suggestion.warnings.push_back(
            "Album Artist is preserved, but this profile treats Artist as the safer iPod grouping field.");
    if (profile.has_cover_flow)
        suggestion.warnings.push_back(
            "Cover Flow devices are sensitive to Artist+Album differences and same-name albums.");
    suggestion.changes_by_index = acc.changes();
    return suggestion;
}

TagFixDraft apply_ipod_tag_fixes(const ipod::DatabaseContent& database,
                                 std::span<const TagScanTrack> tracks,
                                 const TagFixSuggestion& suggestion) {
    TagFixDraft result;
    std::vector<ipod::RecordReplacement> replacements;
    replacements.reserve(suggestion.changes_by_index.size());
    for (const auto& [index, changes] : suggestion.changes_by_index) {
        if (index >= tracks.size()) continue;
        const auto& chunk = tracks[index].chunk;
        if (chunk.magic != "mhit" || chunk.total_length == 0) continue;
        // Edit the record the scan pointed at, not a guessed one.
        ipod::RecordDocument document =
            ipod::read_record(database.bytes({chunk.offset, chunk.total_length}));
        // Replace the text MHODs in place; a missing type is appended. An empty
        // value drops the object instead of writing an empty MHOD.
        for (const auto& [field, value] : changes.text) {
            const auto type = tag_field_mhod_type(field);
            if (type == 0) continue;
            const auto bytes = ipod::write_mhod_text(type, value);
            bool replaced = false;
            for (auto& object : document.metadata) {
                if (object.size() < 16) continue;
                // The MHOD type is the little-endian word at offset 12.
                const auto object_type = static_cast<std::uint32_t>(object[12]) |
                                         (static_cast<std::uint32_t>(object[13]) << 8) |
                                         (static_cast<std::uint32_t>(object[14]) << 16) |
                                         (static_cast<std::uint32_t>(object[15]) << 24);
                if (object_type != type) continue;
                object = bytes;
                replaced = true;
                break;
            }
            if (!replaced && !bytes.empty()) document.metadata.push_back(bytes);
        }
        // A field that cleaned to empty leaves no MHOD behind.
        document.metadata.erase(
            std::remove_if(document.metadata.begin(), document.metadata.end(),
                           [](const std::vector<std::uint8_t>& object) { return object.empty(); }),
            document.metadata.end());
        if (changes.compilation_flag.has_value())
            ipod::set_record_unsigned(document, "compilation_flag",
                                      *changes.compilation_flag ? 1 : 0);
        replacements.push_back({chunk.offset, ipod::write_record(document)});
    }
    result.rewritten_records = replacements.size();
    result.draft = ipod::rewrite_database_records(database.bytes(), replacements);
    return result;
}

} // namespace deintunes::desktop::qt
