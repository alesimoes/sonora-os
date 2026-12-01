// SPDX-License-Identifier: GPL-3.0-or-later
//
// SetPlaylistRegions (ADR-0353 Decision 5): an audio playlist's regions and
// crossfades replaced as a whole, as Sync Tracks' edit. What it accepts
// (cuts with new ids, moves), each refusal leaving the session as it was,
// one undo step, the codec and its cap, and the size of Sync Tracks' edit:
// 40 tracks of 300 regions, timed and measured, never asserted on time.
#include <chrono>
#include <cstdio>
#include <string>

#include "model_test.h"
#include "sonora/model/op_codec.h"

using namespace model_test;

namespace {

bool refused(History& h, const Operation& op, const char* says) {
    const Snapshot before = h.current();
    std::string error;
    if (h.apply(op, error)) {
        std::fprintf(stderr, "  applied, expected \"%s\"\n", says);
        return false;
    }
    return mentions(error, says) && h.current() == before;
}

const Playlist* playlist(const Snapshot& s, Id id) {
    for (const auto& t : s.edit->tracks)
        for (const auto& p : t->playlists)
            if (p->id == id) return p.get();
    return nullptr;
}

constexpr Frames kSecond = 48000;

// Gtr (mono) holding A [0, 10 s) and B [10 s, 20 s) of one 60 s source,
// each with a second of handle; Bass (mono) holding one region.
struct Rig {
    History h{new_session(settings())};
    AddTrack gtr, bass;
    Id source = 0, a = 0, b = 0, bass_region = 0;
};

int build(Rig& s) {
    Ids ids(s.h.current());
    s.gtr = add_track(ids, "Gtr");
    s.bass = add_track(ids, "Bass");
    CHECK_APPLY(s.h, s.gtr);
    CHECK_APPLY(s.h, s.bass);
    const AddSource src = add_source(ids, 60 * kSecond, 1, s.gtr.track);
    s.source = src.source.id;
    CHECK_APPLY(s.h, src);
    s.a = ids();
    CHECK_APPLY(s.h, (PlaceRegion{s.gtr.playlist, region(s.a, s.source, 0, 10 * kSecond,
                                                         kSecond), 0}));
    s.b = ids();
    CHECK_APPLY(s.h, (PlaceRegion{s.gtr.playlist,
                                  region(s.b, s.source, 10 * kSecond, 10 * kSecond,
                                         12 * kSecond), 0}));
    s.bass_region = ids();
    CHECK_APPLY(s.h, (PlaceRegion{s.bass.playlist,
                                  region(s.bass_region, s.source, 0, kSecond, 0), 0}));
    return 0;
}

// A cut at 5 s: A keeps its first half and its id, the second half is a
// new region joined to it by a crossfade.
SetPlaylistRegions split_like(const Rig& s, Id fresh) {
    SetPlaylistRegions op;
    op.playlist = s.gtr.playlist;
    op.regions = {region(s.a, s.source, 0, 5 * kSecond, kSecond),
                  region(fresh, s.source, 5 * kSecond, 5 * kSecond, 6 * kSecond),
                  region(s.b, s.source, 10 * kSecond, 10 * kSecond, 12 * kSecond)};
    op.crossfades = {Crossfade{s.a, fresh, 64, Align::Centre, FadeShape::EqualPower}};
    return op;
}

int test_split_like() {
    Rig s;
    if (build(s) != 0) return 1;
    const Snapshot before = s.h.current();
    const Id fresh = before.next_id + 4;   // any id at or above next_id
    const SetPlaylistRegions op = split_like(s, fresh);
    CHECK_APPLY(s.h, op);
    const Snapshot after = s.h.current();
    const Playlist* p = playlist(after, s.gtr.playlist);
    CHECK(p != nullptr && p->regions == op.regions && p->crossfades == op.crossfades);
    CHECK(p->name == "Gtr.01");
    CHECK(after.next_id == fresh + 1);
    CHECK(invariants_hold(after));
    // Bass's playlist is shared, not copied.
    CHECK(playlist(after, s.bass.playlist) == playlist(before, s.bass.playlist));
    // Undo restores the edit; next_id stays, so no id is ever handed out twice.
    CHECK(s.h.undo());
    CHECK(*s.h.current().edit == *before.edit);
    CHECK(s.h.current().next_id == after.next_id);
    CHECK(s.h.redo());
    CHECK(*s.h.current().edit == *after.edit);
    return 0;
}

// The second half moved 100 frames later, leaving a gap; B moved by 20 ms
// under a fresh id, A's old id gone.
int test_move_like() {
    Rig s;
    if (build(s) != 0) return 1;
    const Snapshot before = s.h.current();
    const Id n1 = before.next_id, n2 = before.next_id + 1;
    SetPlaylistRegions op;
    op.playlist = s.gtr.playlist;
    op.regions = {region(n1, s.source, 100, 10 * kSecond, kSecond),
                  region(n2, s.source, 10 * kSecond + 960, 10 * kSecond, 12 * kSecond)};
    op.regions[0].fade_in = Fade{480, FadeShape::Linear};
    op.regions[0].gain_line = {{kSecond, -3.0f}, {2 * kSecond, 0.0f}};
    CHECK_APPLY(s.h, op);
    const Snapshot after = s.h.current();
    CHECK(playlist(after, s.gtr.playlist)->regions == op.regions);
    CHECK(playlist(after, s.gtr.playlist)->crossfades.empty());
    CHECK(after.next_id == n2 + 1);
    CHECK(invariants_hold(after));
    // Undo restores the edit; next_id stays, so no id is ever handed out twice.
    CHECK(s.h.undo());
    CHECK(*s.h.current().edit == *before.edit);
    CHECK(s.h.current().next_id == after.next_id);
    CHECK(s.h.redo());
    CHECK(*s.h.current().edit == *after.edit);
    // Emptying a playlist is a replacement too, and moves no id.
    CHECK_APPLY(s.h, (SetPlaylistRegions{s.gtr.playlist, {}, {}}));
    CHECK(playlist(s.h.current(), s.gtr.playlist)->regions.empty());
    CHECK(s.h.current().next_id == after.next_id);
    return 0;
}

int test_refusals() {
    Rig s;
    if (build(s) != 0) return 1;
    const Id fresh = s.h.current().next_id;
    const auto edited = [&](auto&& change) {
        SetPlaylistRegions op = split_like(s, fresh);
        change(op);
        return Operation{op};
    };
    CHECK(refused(s.h, edited([](auto& o) { o.playlist = 9999; }), "does not exist"));
    CHECK(refused(s.h, edited([](auto& o) { std::swap(o.regions[0], o.regions[2]); }),
                  "is not sorted by position"));
    CHECK(refused(s.h, edited([](auto& o) { o.regions[1].position -= 10; }), "overlaps"));
    CHECK(refused(s.h, edited([](auto& o) { o.regions[2].length = 0; }),
                  "length must be greater than 0"));
    CHECK(refused(s.h, edited([](auto& o) { o.regions[0].position = -1; }),
                  "position must not be negative"));
    CHECK(refused(s.h, edited([](auto& o) { o.regions[0].source_offset = -1; }),
                  "source_offset must not be negative"));
    CHECK(refused(s.h, edited([&](auto& o) { o.regions[2].channels.push_back({s.source, 0}); }),
                  "source entries for a 1-channel track"));
    CHECK(refused(s.h, edited([](auto& o) { o.regions[2].channels[0].source = 9999; }),
                  "source 9999 does not exist"));
    CHECK(refused(s.h, edited([](auto& o) { o.regions[2].source_offset = 55 * kSecond; }),
                  "past the end of source"));
    CHECK(refused(s.h, edited([](auto& o) {
                      o.regions[2].fade_in.length = 6 * kSecond;
                      o.regions[2].fade_out.length = 6 * kSecond;
                  }),
                  "longer than the region"));
    CHECK(refused(s.h, edited([](auto& o) { o.regions[1].fade_out.length = 5 * kSecond; }),
                  "overlaps the crossfade at its start"));
    CHECK(refused(s.h, edited([](auto& o) {
                      o.regions[2].gain_line = {{10, 0.0f}, {5, 0.0f}};
                  }),
                  "gain_line points must be in increasing order"));
    CHECK(refused(s.h, edited([](auto& o) { o.regions[2].loop = 2; }),
                  "a loop repeat must belong to a clip group"));
    CHECK(refused(s.h, edited([&](auto& o) { o.regions[2].id = s.a; }), "appears twice"));
    // An id below next_id that this playlist does not hold is another
    // object's: here Bass's region.
    CHECK(refused(s.h, edited([&](auto& o) { o.regions[1].id = s.bass_region; }),
                  "is already taken"));
    CHECK(refused(s.h, edited([](auto& o) { o.regions[1].id = 0; }), "0 is not one"));
    CHECK(refused(s.h, edited([&](auto& o) { o.crossfades[0].right = s.b; }), "do not butt"));
    CHECK(refused(s.h, edited([](auto& o) { o.crossfades[0].right = 9999; }),
                  "is not on this playlist"));
    CHECK(refused(s.h, edited([](auto& o) { o.regions[1].source_offset = 0; }),
                  "frames of handle before its start"));
    CHECK(refused(s.h, edited([](auto& o) { o.crossfades[0].length = 0; }),
                  "length must be greater than 0"));
    CHECK(refused(s.h, edited([](auto& o) { o.crossfades.push_back(o.crossfades[0]); }),
                  "a second crossfade"));
    CHECK(refused(s.h, edited([&](auto& o) {
                      // Make B butt the new region, and list its crossfade first.
                      o.regions[2].position = 10 * kSecond;
                      o.crossfades.insert(o.crossfades.begin(),
                                          Crossfade{fresh, s.b, 64, Align::Centre,
                                                    FadeShape::EqualPower});
                  }),
                  "crossfades are not sorted by position"));
    // A MIDI playlist holds ticks, not frames.
    Ids ids(s.h.current());
    AddTrack keys;
    keys.track = ids();
    keys.playlist = ids();
    keys.name = "Keys";
    keys.playlist_name = "Keys.01";
    keys.kind = TrackKind::Midi;
    keys.channels = 0;
    CHECK_APPLY(s.h, keys);
    CHECK(refused(s.h, (SetPlaylistRegions{keys.playlist, {}, {}}), "is a MIDI playlist"));
    // The cap, before anything else is looked at.
    SetPlaylistRegions big;
    big.playlist = s.gtr.playlist;
    big.regions.resize(kMaxPlaylistRegions + 1);
    CHECK(refused(s.h, big, "at most 65536"));
    return 0;
}

int test_codec() {
    Rig s;
    if (build(s) != 0) return 1;
    SetPlaylistRegions op = split_like(s, 99);
    op.regions[0].gain_line = {{0, -2.0f}, {100, 1.5f}};
    op.regions[1].clip_group = op.regions[1].id;
    op.regions[1].loop = 0;
    op.regions[2].fade_out = Fade{30, FadeShape::SCurve};
    std::string bytes, error;
    CHECK(encode_operation(op, bytes, error));
    Operation back;
    CHECK(decode_operation(bytes, back, error));
    const auto* got = get_if<SetPlaylistRegions>(&back);
    CHECK(got != nullptr && got->playlist == op.playlist);
    CHECK(got->regions == op.regions && got->crossfades == op.crossfades);
    std::string again;
    CHECK(encode_operation(back, again, error) && again == bytes);
    return 0;
}

std::string many(const char* item, std::size_t n) {
    std::string out;
    for (std::size_t i = 0; i < n; ++i) out += (i == 0 ? "" : ",") + std::string(item);
    return out;
}

int test_decoder_cap() {
    // Refused by count before any element is read, so empty objects do.
    const std::string over = "{\"op\":\"SetPlaylistRegions\",\"playlist\":3,\"regions\":[" +
                             many("{}", kMaxPlaylistRegions + 1) + "],\"crossfades\":[]}";
    Operation out;
    std::string error;
    CHECK(!decode_operation(over, out, error));
    CHECK(mentions(error, "at most 65536 regions"));
    const std::string xs = "{\"op\":\"SetPlaylistRegions\",\"playlist\":3,\"regions\":[],"
                           "\"crossfades\":[" + many("{}", kMaxPlaylistRegions + 1) + "]}";
    CHECK(!decode_operation(xs, out, error));
    CHECK(mentions(error, "at most 65536 crossfades"));
    // At the cap the count passes and the elements are read.
    const std::string at = "{\"op\":\"SetPlaylistRegions\",\"playlist\":3,\"regions\":[" +
                           many("{}", kMaxPlaylistRegions) + "],\"crossfades\":[]}";
    CHECK(!decode_operation(at, out, error));
    CHECK(error.find("at most") == std::string::npos);
    return 0;
}

// Mirrors contracts/api's wire::kMaxModelBytes, the cap on an Edit
// command's operation bytes; common/model may not include the wire.
constexpr std::size_t kWireOpBytes = std::size_t{64} << 20;

double micros(std::chrono::steady_clock::time_point since) {
    return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - since)
        .count();
}

// Sync Tracks' edit at its expected size: one compound, 40 tracks, each cut
// into 300 butting regions joined by crossfades.
int test_sync_tracks_sized_edit() {
    constexpr std::size_t kTracks = 40, kPieces = 300;
    constexpr Frames kPiece = 4800, kHandle = 2400;
    History h{new_session(settings())};
    Ids ids(h.current());
    std::vector<Id> playlists, firsts, sources;
    for (std::size_t t = 0; t < kTracks; ++t) {
        const AddTrack tr = add_track(ids, "T" + std::to_string(t));
        CHECK_APPLY(h, tr);
        const AddSource src = add_source(ids, kPieces * kPiece + 2 * kHandle, 1, tr.track);
        CHECK_APPLY(h, src);
        const Id first = ids();
        CHECK_APPLY(h, (PlaceRegion{tr.playlist,
                                    region(first, src.source.id, 0, kPieces * kPiece, kHandle),
                                    0}));
        playlists.push_back(tr.playlist);
        firsts.push_back(first);
        sources.push_back(src.source.id);
    }
    const Snapshot before = h.current();
    Ids fresh(before);
    Compound c;
    c.label = "Sync Tracks";
    for (std::size_t t = 0; t < kTracks; ++t) {
        SetPlaylistRegions op;
        op.playlist = playlists[t];
        for (std::size_t k = 0; k < kPieces; ++k) {
            const Id id = k == 0 ? firsts[t] : fresh();
            const Frames at = static_cast<Frames>(k) * kPiece;
            op.regions.push_back(region(id, sources[t], at, kPiece, at + kHandle));
            if (k > 0) {
                op.crossfades.push_back(Crossfade{op.regions[k - 1].id, id, 96, Align::Centre,
                                                  FadeShape::EqualPower});
            }
        }
        c.ops.emplace_back(std::move(op));
    }
    std::string bytes, error;
    CHECK(encode_operation(Operation{c}, bytes, error));
    std::printf("  sync-tracks edit: %zu tracks x %zu regions, encoded %zu bytes "
                "(wire cap %zu, %.2f%%)\n",
                kTracks, kPieces, bytes.size(), kWireOpBytes,
                100.0 * static_cast<double>(bytes.size()) / static_cast<double>(kWireOpBytes));
    CHECK(bytes.size() < kWireOpBytes);

    auto t0 = std::chrono::steady_clock::now();
    CHECK_APPLY(h, Operation{c});
    const double apply_us = micros(t0);
    const Snapshot after = h.current();
    CHECK(after.next_id == fresh.next);
    t0 = std::chrono::steady_clock::now();
    CHECK(h.undo());
    const double undo_us = micros(t0);
    CHECK(*h.current().edit == *before.edit);
    t0 = std::chrono::steady_clock::now();
    CHECK(h.redo());
    const double redo_us = micros(t0);
    CHECK(*h.current().edit == *after.edit);
    CHECK(invariants_hold(after));
    std::printf("  apply %.0f us, undo %.0f us, redo %.0f us (printed, never asserted)\n",
                apply_us, undo_us, redo_us);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    int run = 0;
    const auto t = [&](int (*f)()) {
        ++run;
        failed += f();
    };
    t(test_split_like);
    t(test_move_like);
    t(test_refusals);
    t(test_codec);
    t(test_decoder_cap);
    t(test_sync_tracks_sized_edit);
    if (failed != 0) {
        std::fprintf(stderr, "model_playlist_regions: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("model_playlist_regions: %d passed\n", run);
    return 0;
}
