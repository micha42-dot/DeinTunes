// SPDX-License-Identifier: MIT
#include "deintunes/ipod/podcast_grouping.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/smart_refresh.hpp"
#include <algorithm>
#include <array>
#include <iostream>
#include <limits>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>; using IDs = std::vector<std::uint64_t>;
void require(bool value, const char* text) { if (!value) throw std::runtime_error(text); }
template<class Error, class F> void rejects(F operation, const char* text) {
    try { operation(); } catch (const Error&) { return; } throw std::runtime_error(text);
}
void put(Bytes& bytes, std::size_t at, std::uint32_t value) { for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * i)); }
std::uint32_t word(const Bytes& bytes, std::size_t at) {
    std::uint32_t result = 0; for (unsigned i = 0; i < 4; ++i) result |= static_cast<std::uint32_t>(bytes.at(at + i)) << (8 * i); return result;
}
std::vector<PodcastTrack> tracks() { return {{1,"Show A",101},{2,"Show B",102},{3,"Show A",103},{4," ",104},{5,"",105},{6,"New",106}}; }
RecordDocument playlist(bool grouped = true, bool smart = false) {
    RecordDocument row; row.header.resize(192); std::copy_n("mhyp", 4, row.header.begin()); row.header.back() = 0x53;
    set_record_unsigned(row,"playlist_id",555); set_record_unsigned(row,"playlist_kind_flags",1);
    row.metadata.push_back(write_mhod_text(1,"Podcasts")); row.trailing_bytes = {0x19,0x23}; row.playlist_string_count_bias = 2;
    if (smart) {
        row.metadata.push_back(write_smart_preferences({})); SmartRuleDocument rules;
        SmartRule rule; rule.field = 22; rule.action = 0x10; set_smart_rule_numeric(rule,{3}); rules.root.rules.push_back(rule); row.metadata.push_back(write_smart_rules(rules));
    }
    if (grouped) {
        auto all = tracks(); all.pop_back(); row.entries = write_podcast_group_entries(all,100).entries;
        set_record_unsigned(row.entries[0],"unk0x12",0x8001); set_record_unsigned(row.entries[0],"unk0x24_group_persistent_id",0xfedcba9876543210ULL);
        row.entries[1].header.resize(84,0x73); set_record_unsigned(row.entries[1],"track_persistent_id",101);
        set_record_unsigned(row.entries[1],"mhip_persistent_id",0xffff000011112222ULL); set_record_unsigned(row.entries[1],"timestamp",2082844801);
        row.entries[1].metadata.push_back(write_mhod_text(8,"Opaque-to-grouping episode note")); row.entries[1].trailing_bytes = {0x17,0x38};
    } else for (unsigned id = 1; id <= 5; ++id) row.entries.push_back(read_record(write_playlist_entry({id,id-1})));
    return read_record(write_record(row));
}
DatabaseContent database(bool smart = false) {
    const auto dataset = [](unsigned kind, const std::vector<Bytes>& rows) {
        Bytes bytes(28); std::copy_n("mhsd",4,bytes.begin()); put(bytes,4,16); put(bytes,12,kind);
        std::copy_n(kind == 1 ? "mhlt" : "mhlp",4,bytes.begin()+16); put(bytes,20,12); put(bytes,24,static_cast<std::uint32_t>(rows.size()));
        for (const auto& row : rows) bytes.insert(bytes.end(),row.begin(),row.end()); put(bytes,8,static_cast<std::uint32_t>(bytes.size())); return bytes;
    };
    std::vector<Bytes> media;
    for (const auto& track : tracks()) {
        RecordDocument row; row.header.resize(624); std::copy_n("mhit",4,row.header.begin());
        set_record_unsigned(row,"track_id",track.track_id); set_record_unsigned(row,"db_track_id",track.persistent_id); set_record_unsigned(row,"play_count_1",track.track_id);
        row.metadata.push_back(write_mhod_text(1,"Episode")); if (!track.album.empty()) row.metadata.push_back(write_mhod_text(3,track.album)); media.push_back(write_record(row));
    }
    Bytes bytes(244); std::copy_n("mhbd",4,bytes.begin()); put(bytes,4,244); put(bytes,12,1); put(bytes,16,79); put(bytes,20,3); bytes[32]=2;
    for (const auto& part : {dataset(1,media),dataset(3,{write_record(playlist(true,smart))}),dataset(2,{write_record(playlist(false,smart))})}) bytes.insert(bytes.end(),part.begin(),part.end());
    put(bytes,8,static_cast<std::uint32_t>(bytes.size())); return read_database(std::move(bytes));
}
void canonical_checks() {
    auto all = tracks(); all.pop_back(); const auto result = write_podcast_group_entries(all,100);
    require(result.entries.size()==9 && result.group_count==4 && result.next_entry_id==109,"Fresh group counts or next ID wrong");
    require(word(result.entries[0].header,16)==256 && word(result.entries[0].header,20)==100 && word(result.entries[0].header,24)==0,"Group header wrong");
    require(word(result.entries[2].header,24)==3 && word(result.entries[2].header,32)==100 && word(result.entries[2].metadata[0],24)==102,"Grouped ordering or child position wrong");
    require(result.entries[5].metadata[0] == result.entries[7].metadata[0],"Blank album display fallback differs");
    require(write_podcast_group_entries({},42).next_entry_id==42,"Empty grouping consumed an ID");
    const std::vector<PodcastTrack> one{{1,"A",0}};
    require(!write_podcast_group_entries(one,0xfffffffeU).next_entry_id,"u32 boundary failed");
    rejects<std::out_of_range>([&]{write_podcast_group_entries(one,0xffffffffU);},"ID overflow wrapped");
    rejects<std::invalid_argument>([&]{write_podcast_group_entries(one,0);},"Zero entry ID accepted");
    all.push_back(all[0]); rejects<std::invalid_argument>([&]{write_podcast_group_entries(all,100);},"Repeated episode accepted");
}
void preservation_checks() {
    const auto source = playlist(); const auto before=write_record(source); PodcastGroupingOptions options{100};
    const auto result=materialize_podcast_playlist(source,tracks(),IDs{3,6,1},options);
    require(result.playlist.added_track_ids==std::vector<std::uint32_t>{6} && result.playlist.removed_track_ids==std::vector<std::uint32_t>({2,4,5}),"Episode preview wrong");
    require(result.added_group_ids==std::vector<std::uint32_t>{109} && result.removed_group_ids==std::vector<std::uint32_t>({103,105,107}),"Group preview wrong");
    require(result.allocated_entry_ids==std::vector<std::uint32_t>({109,110}) && result.next_entry_id==111,"Allocator reused old IDs");
    const auto parsed=read_record(result.playlist.bytes);
    require(parsed.metadata==source.metadata && parsed.trailing_bytes==source.trailing_bytes && parsed.header.back()==source.header.back() && parsed.playlist_string_count_bias==2,"Playlist opaque data lost");
    require(write_record(parsed.entries[0])==write_record(source.entries[0]) && write_record(parsed.entries[1])==write_record(source.entries[2]) && write_record(parsed.entries[2])==write_record(source.entries[1]),"Retained group/episode identity or opaque bytes lost");
    require(word(parsed.entries.back().header,24)==6 && word(parsed.entries.back().header,44)==106,"New entry lacks actual persistent identity");
    require(write_record(source)==before,"Input mutated");
    const auto same=materialize_podcast_playlist(source,tracks(),IDs{1,3,2,4,5},options);
    require(!same.playlist.content_changed && !same.playlist.selection_changed && same.playlist.bytes==before,"Unchanged grouped playlist not byte-identical");
    const auto converted=materialize_podcast_playlist(playlist(false),tracks(),IDs{1,6},options);
    require(read_record(converted.playlist.bytes).entries.size()==4 && converted.added_group_ids.size()==2,"Flat conversion failed");
    std::vector<SmartTrack> identities; for(const auto& track:tracks()){SmartTrack id;id.track_id=track.track_id;id.persistent_id=track.persistent_id;identities.push_back(id);}
    require(read_record(materialize_flat_playlist(playlist(false),identities,IDs{1,6}).bytes).entries.size()==2,"Regular flat playlist materialization failed");
    auto empty_group=source; auto extra=write_podcast_group_entries(std::vector<PodcastTrack>{{6,"Empty",106}},999).entries[0]; empty_group.entries.push_back(extra);
    require(materialize_podcast_playlist(empty_group,tracks(),IDs{1,3,2,4,5},options).removed_group_ids==std::vector<std::uint32_t>{999},"Empty group removal not previewed");
}
void rejection_checks() {
    const auto source=playlist(); PodcastGroupingOptions options{100};
    for(const IDs ids:{IDs{0},IDs{999},IDs{1,1},IDs{0x100000000ULL}}) rejects<std::invalid_argument>([&]{materialize_podcast_playlist(source,tracks(),ids,options);},"Invalid episode selection accepted");
    auto broken=source; set_record_unsigned(broken.entries[1],"group_id_ref",999);
    rejects<std::invalid_argument>([&]{materialize_podcast_playlist(broken,tracks(),{},options);},"Dangling group accepted");
    broken=source; set_record_unsigned(broken.entries[1],"group_id",100);
    rejects<std::invalid_argument>([&]{materialize_podcast_playlist(broken,tracks(),{},options);},"Duplicate entry ID accepted");
    broken=source; std::swap(broken.entries[0],broken.entries[1]);
    rejects<std::invalid_argument>([&]{materialize_podcast_playlist(broken,tracks(),{},options);},"Episode before parent accepted");
    broken=source; set_record_unsigned(broken.entries[1],"track_persistent_id",999);
    rejects<std::invalid_argument>([&]{materialize_podcast_playlist(broken,tracks(),{},options);},"Stale persistent identity accepted");
    auto mixed=tracks(); mixed[2].album="Show B";
    // The reference model refuses a group whose members carry different albums;
    // the authoring path flattens such a group before it ever gets here.
    rejects<std::invalid_argument>([&]{materialize_podcast_playlist(source,mixed,{},options);},"Mixed album group accepted");
    // With the database-level option the same list is rebuilt instead: the mixed
    // group's header is dropped and each album text gets its own group.
    auto regroup = options; regroup.flatten_album_variants = true;
    const auto rebuilt_mixed=materialize_podcast_playlist(source,mixed,{},regroup);
    require(rebuilt_mixed.playlist.content_changed&&!rebuilt_mixed.removed_group_ids.empty(),
        "A mixed album group was not rebuilt per album text");
    mixed[0].album="Show B";
    rejects<std::invalid_argument>([&]{materialize_podcast_playlist(source,mixed,{},options);},"Ambiguous duplicate album groups accepted");
    auto opaque=tracks(); opaque[5].album_available=false;
    require(!materialize_podcast_playlist(source,opaque,IDs{1,3,2,4,5},options).playlist.content_changed,"Unrelated opaque album blocked podcast update");
    rejects<std::invalid_argument>([&]{materialize_podcast_playlist(source,opaque,IDs{6},options);},"Selected opaque album guessed empty");
    opaque=tracks();opaque[0].album_available=false;
    rejects<std::invalid_argument>([&]{materialize_podcast_playlist(source,opaque,{},options);},"Existing member opaque album ignored during removal");
    broken=source; broken.entries[1].metadata.push_back(broken.entries[1].metadata[0]);
    rejects<std::invalid_argument>([&]{materialize_podcast_playlist(broken,tracks(),{},options);},"Ambiguous child position accepted");
    broken=source;broken.entries[0].metadata[0].resize(24);put(broken.entries[0].metadata[0],8,24);
    rejects<DatabaseError>([&]{materialize_podcast_playlist(broken,tracks(),{},options);},"Truncated group title accepted");
    broken=source; set_record_unsigned(broken,"master_flag",1);
    rejects<std::invalid_argument>([&]{materialize_podcast_playlist(broken,tracks(),{},options);},"Master playlist accepted");
    std::stop_source stop;stop.request_stop();options.stop=stop.get_token();
    try{materialize_podcast_playlist(source,tracks(),{},options);throw std::runtime_error("Cancellation returned a draft");}
    catch(const DatabaseError& error){require(error.code()==DatabaseErrorCode::cancelled,"Wrong cancellation code");}
}
void database_checks() {
    const auto db=database(); const auto original=std::vector<std::uint8_t>(db.bytes().begin(),db.bytes().end());
    const auto draft=rebuild_podcast_playlist(db,555,IDs{3,6,1}); const auto parsed=read_database(draft.database.bytes);
    require(draft.changed_records==2 && draft.added_group_ids==std::vector<std::uint32_t>{109},"Dataset-specific update/report wrong");
    require(parsed.tracks.size()==6 && original.size()==db.bytes().size() && std::equal(original.begin(),original.end(),db.bytes().begin()),"Membership update deleted tracks or mutated source");
    for(const auto& row:parsed.playlists) require(row.entries.size()==(row.dataset_type==3?5:3),"Grouped and flat datasets have wrong layouts");
    const auto opaque_album = [&](std::size_t index) {
        const auto& chunk=db.tracks.at(index).chunk;
        auto row=read_record(db.bytes({chunk.offset,chunk.total_length}));
        for(auto& object:row.metadata) if(word(object,12)==3) put(object,24,99);
        const std::array<RecordReplacement,1> edit{{{chunk.offset,write_record(row)}}};
        return read_database(rewrite_database_records(db.bytes(),edit).bytes);
    };
    const auto unrelated=opaque_album(5);
    require(!podcast_tracks_from_database(unrelated).back().album_available,"Opaque encoding was interpreted as an album");
    require(!rebuild_podcast_playlist(unrelated,555,IDs{1,2,3,4,5}).database.content_changed,"Unrelated opaque metadata changed or blocked membership");
    rejects<std::invalid_argument>([&]{rebuild_podcast_playlist(unrelated,555,IDs{6});},"Selected opaque source metadata guessed empty");
    const auto existing=opaque_album(0);
    rejects<std::invalid_argument>([&]{rebuild_podcast_playlist(existing,555,{});},"Existing opaque album dropped during removal");
    const auto smart=database(true);SmartPlaylistRefreshOptions options{0};
    const auto single=refresh_primary_smart_playlist(smart,555,options);
    require(single.evaluated && single.changed_records==2 && single.added_group_ids.size()==1,"Smart podcast single update failed");
    const auto batch=refresh_all_primary_smart_playlists(smart,options);
    require(batch.playlists.size()==1 && batch.playlists[0].added_group_ids.size()==1 && batch.database.bytes==single.database.bytes,"Smart podcast batch differs from single refresh");
}
}
int main(){try{canonical_checks();preservation_checks();rejection_checks();database_checks();std::cout<<"Validated podcast group IDs, preservation, flat conversion, corruption checks and smart refresh integration\n";return 0;}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}}
