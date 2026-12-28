// SPDX-License-Identifier: GPL-3.0-or-later
//
// apply(): each Phase 2 operation, the four overwrite cases, the punch-in,
// and the refusals. Every successful result is checked against the full
// invariant set, and every undoable one is undone back to the exact value.
#include "model_test.h"

using namespace model_test;

namespace {

// One mono track holding region R = [100000, 500000) of a 1,000,000-frame
// source, starting 200000 frames in: handles on both sides.
struct Base {
    History h{new_session(settings())};
    Id track = 0, playlist = 0, source = 0, r = 0;
    std::shared_ptr<const EditState> before_edit;
};

int make_base(Base& b) {
    Ids ids(b.h.current());
    const AddTrack t = add_track(ids, "Vox");
    b.track = t.track;
    b.playlist = t.playlist;
    CHECK_APPLY(b.h, t);
    const AddSource s = add_source(ids, 1'000'000, 1, b.track);
    b.source = s.source.id;
    CHECK_APPLY(b.h, s);
    b.r = ids();
    CHECK_APPLY(b.h, (PlaceRegion{b.playlist, region(b.r, b.source, 100000, 400000, 200000)}));
    b.before_edit = b.h.current().edit;
    CHECK(invariants_hold(b.h.current()));
    return 0;
}

// Places a fresh region of a fresh source over [a, b) and returns the
// playlist; undo must give back the base edit, pointer for pointer.
int place_and_undo(Frames a, Frames b, Id split, Playlist& out) {
    Base base;
    if (make_base(base) != 0) return 1;
    Ids ids(base.h.current());
    const AddSource s = add_source(ids, 1'000'000);
    CHECK_APPLY(base.h, s);
    const Id n = ids();
    const Id split_id = split != 0 ? ids() : 0;
    CHECK_APPLY(base.h, (PlaceRegion{base.playlist, region(n, s.source.id, a, b - a), split_id}));
    CHECK(invariants_hold(base.h.current()));
    out = playlist_of(base.h.current(), 0);
    CHECK(find(out, n) != nullptr);
    CHECK(base.h.undo());
    CHECK(base.h.current().edit == base.before_edit);
    CHECK(*base.h.current().edit == *base.before_edit);
    // Undo removed the region, never the source.
    CHECK(base.h.current().sources->find(s.source.id) != nullptr);
    return 0;
}

int test_overwrite_four_cases() {
    Playlist p;
    // 1. R entirely inside [a, b): removed.
    CHECK(place_and_undo(50000, 600000, 0, p) == 0);
    CHECK(p.regions.size() == 1);

    // 2. R straddles a: cut to end at a.
    CHECK(place_and_undo(300000, 700000, 0, p) == 0);
    CHECK(p.regions.size() == 2);
    CHECK(p.regions[0].position == 100000 && p.regions[0].length == 200000);
    CHECK(p.regions[0].source_offset == 200000);

    // 3. R straddles b: cut to start at b, the audio staying where it was.
    CHECK(place_and_undo(0, 200000, 0, p) == 0);
    CHECK(p.regions.size() == 2);
    CHECK(p.regions[1].position == 200000 && p.regions[1].length == 300000);
    CHECK(p.regions[1].source_offset == 300000);

    // 4. R spans both: split, the right part under the operation's id.
    CHECK(place_and_undo(200000, 300000, 1, p) == 0);
    CHECK(p.regions.size() == 3);
    CHECK(p.regions[0].position == 100000 && p.regions[0].end() == 200000);
    CHECK(p.regions[2].position == 300000 && p.regions[2].end() == 500000);
    CHECK(p.regions[2].source_offset == 400000);
    CHECK(p.regions[2].id != p.regions[0].id);
    return 0;
}

int test_split_needs_an_id() {
    Base b;
    CHECK(make_base(b) == 0);
    Ids ids(b.h.current());
    const AddSource s = add_source(ids, 1'000'000);
    CHECK_APPLY(b.h, s);
    std::string err;
    const Snapshot before = b.h.current();
    CHECK(!b.h.apply(PlaceRegion{b.playlist, region(ids(), s.source.id, 200000, 1000)}, err));
    CHECK(mentions(err, "split id"));
    // A refused operation changes nothing.
    CHECK(b.h.current() == before);
    return 0;
}

// The Phase 2 exit criterion, in model terms: punch over R in [A, B), with
// centred crossfades at both ends drawing on R's material past the cut and
// on the take's handle, then undo while "rolling".
int test_punch_in_and_undo() {
    Base b;
    CHECK(make_base(b) == 0);
    const Frames A = 200000, B = 300000, H = 48000, X = 240;
    Ids ids(b.h.current());
    // The take was captured from A - H to B + H.
    const AddSource take = add_source(ids, (B - A) + 2 * H, 1, b.track);
    CHECK_APPLY(b.h, take);
    const Id n = ids();
    const Id r2 = ids();
    RecordTake op;
    op.track = b.track;
    op.playlist = b.playlist;
    op.region = region(n, take.source.id, A, B - A, H);
    op.split_right_id = r2;
    op.crossfades = {Crossfade{b.r, n, X, Align::Centre, FadeShape::EqualPower},
                     Crossfade{n, r2, X, Align::Centre, FadeShape::EqualPower}};
    CHECK_APPLY(b.h, op);
    const Snapshot& s = b.h.current();
    CHECK(invariants_hold(s));
    const Playlist& p = playlist_of(s, 0);
    CHECK(p.regions.size() == 3);
    CHECK(p.regions[0].id == b.r && p.regions[0].end() == A);
    CHECK(p.regions[1].id == n && p.regions[1].position == A && p.regions[1].end() == B);
    CHECK(p.regions[2].id == r2 && p.regions[2].position == B &&
          p.regions[2].source_offset == 200000 + (B - 100000));
    CHECK(p.crossfades.size() == 2);
    CHECK(p.crossfades[0].left == b.r && p.crossfades[0].right == n);
    CHECK(p.crossfades[1].left == n && p.crossfades[1].right == r2);

    // One undo restores R whole, and only the edit moves: the take stays.
    CHECK(b.h.undo());
    CHECK(*b.h.current().edit == *b.before_edit);
    CHECK(b.h.current().sources->find(take.source.id) != nullptr);
    CHECK(b.h.redo());
    CHECK(playlist_of(b.h.current(), 0) == p);
    return 0;
}

// A split inside a crossfade's span breaks it: the spec drops the crossfade
// and splits, as Trim, Move and Remove do, rather than refusing the split.
int test_split_inside_a_crossfade_drops_it() {
    Base b;
    CHECK(make_base(b) == 0);
    const Frames A = 200000, B = 300000, H = 48000, X = 240;
    Ids ids(b.h.current());
    const AddSource take = add_source(ids, (B - A) + 2 * H, 1, b.track);
    CHECK_APPLY(b.h, take);
    const Id n = ids();
    RecordTake op;
    op.track = b.track;
    op.playlist = b.playlist;
    op.region = region(n, take.source.id, A, B - A, H);
    op.split_right_id = ids();
    op.crossfades = {Crossfade{b.r, n, X, Align::Centre, FadeShape::EqualPower}};
    CHECK_APPLY(b.h, op);
    CHECK(playlist_of(b.h.current(), 0).crossfades.size() == 1);

    CHECK_APPLY(b.h, (SplitRegion{b.playlist, n, A + 50, b.h.current().next_id}));
    const Playlist& p = playlist_of(b.h.current(), 0);
    CHECK(p.regions.size() == 4);
    CHECK(p.crossfades.empty());
    CHECK(invariants_hold(b.h.current()));
    return 0;
}

int test_crossfade_without_handle_is_refused() {
    Base b;
    CHECK(make_base(b) == 0);
    Ids ids(b.h.current());
    const AddSource take = add_source(ids, 100000);
    CHECK_APPLY(b.h, take);
    const Id n = ids();
    RecordTake op;
    op.track = b.track;
    op.playlist = b.playlist;
    // source_offset 0: no handle before the take's start.
    op.region = region(n, take.source.id, 200000, 100000, 0);
    op.split_right_id = ids();
    op.crossfades = {Crossfade{b.r, n, 240, Align::Centre, FadeShape::EqualPower}};
    std::string err;
    const Snapshot before = b.h.current();
    CHECK(!b.h.apply(op, err));
    CHECK(mentions(err, "handle"));
    CHECK(b.h.current() == before);
    // A "post" crossfade needs no handle on the right, so it is accepted.
    op.crossfades[0].align = Align::Post;
    CHECK_APPLY(b.h, op);
    CHECK(invariants_hold(b.h.current()));
    return 0;
}

// ADR-0021: what a gesture places on short handles. The model refuses a
// crossfade past a handle; fit_crossfade is how the gesture asks for one
// that fits instead, keeping the placement the selection chose.
int test_fit_crossfade_to_short_handles() {
    const auto fit = [](Align a, Frames len, Frames before, Frames after, Crossfade& x) {
        x = Crossfade{1, 2, len, a, FadeShape::EqualPower};
        return fit_crossfade(x, before, after);
    };
    Crossfade x;
    // Room enough: untouched.
    CHECK(fit(Align::Centre, 101, 50, 51, x) && x.length == 101 && x.align == Align::Centre);
    CHECK(fit(Align::Pre, 100, 100, 0, x) && x.length == 100 && x.align == Align::Pre);
    CHECK(fit(Align::Post, 100, 0, 100, x) && x.length == 100 && x.align == Align::Post);
    // Pre and post shorten on their own side and never move.
    CHECK(fit(Align::Pre, 100, 30, 1000, x) && x.length == 30 && x.align == Align::Pre);
    CHECK(fit(Align::Post, 100, 1000, 30, x) && x.length == 30 && x.align == Align::Post);
    CHECK(!fit(Align::Pre, 100, 0, 1000, x) && x.length == 100);
    CHECK(!fit(Align::Post, 100, 1000, 0, x) && x.length == 100);
    // Centred: the longest centred length the shorter side allows, the odd
    // frame after the cut.
    CHECK(fit(Align::Centre, 100, 1000, 20, x) && x.length == 40 && x.align == Align::Centre);
    CHECK(fit(Align::Centre, 100, 20, 1000, x) && x.length == 41 && x.align == Align::Centre);
    Frames before = 0, after = 0;
    crossfade_extent(x, before, after);
    CHECK(before == 20 && after == 21);
    // Nothing on one side: to the other, as pre or post.
    CHECK(fit(Align::Centre, 100, 60, 0, x) && x.length == 60 && x.align == Align::Pre);
    CHECK(fit(Align::Centre, 100, 0, 1000, x) && x.length == 100 && x.align == Align::Post);
    CHECK(!fit(Align::Centre, 100, 0, 0, x) && x.length == 100 && x.align == Align::Centre);

    // The handles, from the pool: the left region's source past its end,
    // the right one's before its start; the shortest channel counts.
    SourcePool pool;
    Source s1, s2;
    s1.id = 1;
    s1.length = 5000;
    s2.id = 2;
    s2.length = 4500;
    pool.sources = {s1, s2};
    Region l = region(10, 1, 0, 3000, 500);
    l.channels.push_back({2, 0});
    const Region r = region(11, 1, 3000, 1000, 70);
    crossfade_handles(l, r, pool, before, after);
    CHECK(before == 70 && after == 1000);
    l.channels[1].source = 99;  // missing: no handle, never a negative one
    crossfade_handles(l, r, pool, before, after);
    CHECK(after == 0);
    return 0;
}

int test_record_take_on_the_wrong_track() {
    Base b;
    CHECK(make_base(b) == 0);
    Ids ids(b.h.current());
    const AddSource take = add_source(ids, 1000);
    CHECK_APPLY(b.h, take);
    RecordTake op;
    op.track = b.track + 1000;
    op.playlist = b.playlist;
    op.region = region(ids(), take.source.id, 0, 1000);
    std::string err;
    CHECK(!b.h.apply(op, err));
    CHECK(mentions(err, "is not on track"));
    return 0;
}

int test_move_trim_split_remove() {
    Base b;
    CHECK(make_base(b) == 0);
    std::string err;

    // Move: the audio moves with the region.
    CHECK_APPLY(b.h, (MoveRegion{b.playlist, b.r, 600000, 0}));
    const Region* r = find(playlist_of(b.h.current(), 0), b.r);
    CHECK(r != nullptr && r->position == 600000 && r->source_offset == 200000);

    // Trim the end past the source's last frame: refused, by name.
    CHECK(!b.h.apply(TrimRegion{b.playlist, b.r, Edge::End, 600000 + 900000}, err));
    CHECK(mentions(err, "past the end of source"));
    // Trim the start before the source's first frame: refused.
    CHECK(!b.h.apply(TrimRegion{b.playlist, b.r, Edge::Start, 300000}, err));
    CHECK(mentions(err, "frames of source before its start"));
    // A trim inside the handle keeps every frame where it was.
    CHECK_APPLY(b.h, (TrimRegion{b.playlist, b.r, Edge::Start, 500000}));
    r = find(playlist_of(b.h.current(), 0), b.r);
    CHECK(r->position == 500000 && r->source_offset == 100000 && r->length == 500000);

    // Split: left keeps the id, right takes the new one; same audio.
    const Id rid = b.h.current().next_id;
    CHECK(!b.h.apply(SplitRegion{b.playlist, b.r, 500000, rid}, err));
    CHECK(mentions(err, "not inside"));
    CHECK_APPLY(b.h, (SplitRegion{b.playlist, b.r, 700000, rid}));
    const Playlist& p = playlist_of(b.h.current(), 0);
    CHECK(p.regions.size() == 2);
    CHECK(p.regions[0].end() == 700000 && p.regions[1].position == 700000);
    CHECK(p.regions[1].source_offset == 300000);
    CHECK(invariants_hold(b.h.current()));

    // A move onto another region overwrites what it lands on.
    CHECK_APPLY(b.h, (MoveRegion{b.playlist, rid, 550000, 0}));
    CHECK(invariants_hold(b.h.current()));
    CHECK(playlist_of(b.h.current(), 0).regions.size() == 2);

    CHECK_APPLY(b.h, (RemoveRegion{b.playlist, rid}));
    CHECK(find(playlist_of(b.h.current(), 0), rid) == nullptr);
    CHECK(!b.h.apply(RemoveRegion{b.playlist, rid}, err));

    // Five undoable steps since the base; undo them all.
    for (int i = 0; i < 5; ++i) CHECK(b.h.undo());
    CHECK(*b.h.current().edit == *b.before_edit);
    return 0;
}

int test_fades_crossfades_playlists_markers_tracks() {
    Base b;
    CHECK(make_base(b) == 0);
    Ids ids(b.h.current());
    std::string err;

    CHECK_APPLY(b.h, (SetFade{b.playlist, b.r, FadeEnd::In, Fade{480, FadeShape::SCurve}}));
    CHECK(!b.h.apply(SetFade{b.playlist, b.r, FadeEnd::Out, Fade{400000, FadeShape::Linear}},
                     err));
    CHECK(mentions(err, "longer than the region"));

    // Two butting regions of one source, then a crossfade between them.
    // The second starts 500 frames into the source: room for a centred
    // 960-frame crossfade (480 before the cut), not for a "pre" one.
    const Id second = ids();
    CHECK_APPLY(b.h, (PlaceRegion{b.playlist, region(second, b.source, 500000, 100000, 500)}));
    CHECK_APPLY(b.h, (SetCrossfade{b.playlist, Crossfade{b.r, second, 960, Align::Centre,
                                                         FadeShape::EqualPower}}));
    CHECK(playlist_of(b.h.current(), 0).crossfades.size() == 1);
    // Refused when the right region has no material before its start.
    CHECK(!b.h.apply(SetCrossfade{b.playlist, Crossfade{b.r, second, 960, Align::Pre,
                                                        FadeShape::Linear}},
                     err));
    CHECK(mentions(err, "handle before its start"));
    // Moving one side apart drops the crossfade by the same rule.
    CHECK_APPLY(b.h, (MoveRegion{b.playlist, second, 700000, 0}));
    CHECK(playlist_of(b.h.current(), 0).crossfades.empty());
    CHECK(b.h.undo());
    CHECK_APPLY(b.h, (RemoveCrossfade{b.playlist, b.r, second}));
    CHECK(playlist_of(b.h.current(), 0).crossfades.empty());

    // Playlists.
    const Id alt_id = b.h.current().next_id;
    CHECK_APPLY(b.h, (AddPlaylist{b.track, alt_id, "Vox.02"}));
    CHECK_APPLY(b.h, (SetActivePlaylist{b.track, alt_id}));
    CHECK(playlist_of(b.h.current(), 0).regions.empty());
    CHECK(!b.h.apply(SetActivePlaylist{b.track, 999999}, err));

    // Markers stay sorted.
    const Id m1 = b.h.current().next_id;
    CHECK_APPLY(b.h, (AddMarker{Marker{m1, 9600000, "Chorus", 0}}));
    CHECK_APPLY(b.h, (AddMarker{Marker{m1 + 1, 4800, "Verse", 0}}));
    CHECK(b.h.current().edit->markers->markers.front().id == m1 + 1);
    CHECK_APPLY(b.h, (MoveMarker{m1 + 1, 99999999}));
    CHECK(b.h.current().edit->markers->markers.back().id == m1 + 1);
    CHECK_APPLY(b.h, (RemoveMarker{m1}));
    CHECK(b.h.current().edit->markers->markers.size() == 1);
    CHECK_APPLY(b.h, (SetMarkerRange{m1 + 1, 48000, 96000}));
    CHECK(b.h.current().edit->markers->markers[0].position == 48000);
    CHECK(b.h.current().edit->markers->markers[0].length == 96000);

    // Tracks: names, order, and a second track left untouched by edits.
    Ids more(b.h.current());
    const AddTrack t2 = add_track(more, "Gtr", 2);
    CHECK_APPLY(b.h, t2);
    CHECK_APPLY(b.h, (SetTrackName{b.track, "Lead Vox"}));
    CHECK_APPLY(b.h, (ReorderTracks{{t2.track, b.track}}));
    CHECK(b.h.current().edit->tracks[0]->id == t2.track);
    CHECK(!b.h.apply(ReorderTracks{{t2.track, t2.track}}, err));
    CHECK(mentions(err, "named twice"));
    CHECK(!b.h.apply(SetTrackName{b.track, "\xFF"}, err));
    CHECK(invariants_hold(b.h.current()));
    return 0;
}

int test_mix_and_settings_are_not_edits() {
    Base b;
    CHECK(make_base(b) == 0);
    const std::size_t depth = b.h.undo_depth();
    TrackMix m = *b.h.current().mix.find(b.track);
    m.gain_db = -2.5f;
    m.pan = 0.25f;
    CHECK_APPLY(b.h, SetMix{m});
    MonitorBus bus;
    bus.outputs = {{2, 3}};
    CHECK_APPLY(b.h, SetMonitorBus{bus});
    SessionSettings st = b.h.current().settings;
    st.transport.punch = {{200000, 300000}};
    CHECK_APPLY(b.h, SetSettings{st});
    // No undo step for any of them, and undo of the region keeps the fader.
    CHECK(b.h.undo_depth() == depth);
    CHECK(b.h.undo());
    CHECK(b.h.current().mix.find(b.track)->gain_db == -2.5f);
    CHECK(b.h.current().settings.transport.punch[0] == 200000);

    std::string err;
    m.pan = 2.0f;
    CHECK(!b.h.apply(SetMix{m}, err));
    CHECK(mentions(err, "pan"));
    st.sample_rate = 44100;
    CHECK(!b.h.apply(SetSettings{st}, err));
    CHECK(mentions(err, "sample rate"));

    // These reach the audio thread as coefficients: a finite but huge
    // gain is inf there, and inf times a silent sample is NaN.
    m.pan = 0.0f;
    m.gain_db = kMaxGainDb;
    CHECK_APPLY(b.h, SetMix{m});
    m.gain_db = kMinGainDb;
    CHECK_APPLY(b.h, SetMix{m});
    for (const float g : {kMaxGainDb + 0.5f, kMinGainDb - 0.5f, 1e30f, -1e30f}) {
        m.gain_db = g;
        CHECK(!b.h.apply(SetMix{m}, err));
        CHECK(mentions(err, "gain_db"));
        bus.gain_db = g;
        CHECK(!b.h.apply(SetMonitorBus{bus}, err));
        CHECK(mentions(err, "gain_db"));
    }
    bus.gain_db = 0.0f;
    // A positive law is a negative exponent: inf at a hard pan.
    for (const float law : {0.5f, kMinPanLawDb - 0.5f, 1e30f}) {
        bus.pan_law_db = law;
        CHECK(!b.h.apply(SetMonitorBus{bus}, err));
        CHECK(mentions(err, "pan_law_db"));
    }
    bus.pan_law_db = 0.0f;
    CHECK_APPLY(b.h, SetMonitorBus{bus});
    bus.pan_law_db = kMinPanLawDb;
    CHECK_APPLY(b.h, SetMonitorBus{bus});

    Ids ids(b.h.current());
    Region loud = region(ids(), b.source, 600000, 1000, 0);
    loud.gain_db = 1e30f;
    CHECK(!b.h.apply(PlaceRegion{b.playlist, loud}, err));
    CHECK(mentions(err, "gain_db"));
    loud.gain_db = kMaxGainDb;
    CHECK_APPLY(b.h, (PlaceRegion{b.playlist, loud}));
    return 0;
}

int test_ids_and_sources() {
    Base b;
    CHECK(make_base(b) == 0);
    std::string err;
    AddSource s;
    s.source.id = b.source;   // taken
    s.source.path = "Audio Files/x.wav";
    s.source.length = 10;
    CHECK(!b.h.apply(s, err));
    CHECK(mentions(err, "already taken"));
    s.source.id = b.h.current().next_id;
    s.source.path = "../outside.wav";
    CHECK(!b.h.apply(s, err));
    CHECK(mentions(err, "component"));
    s.source.path = "/abs.wav";
    CHECK(!b.h.apply(s, err));
    CHECK(mentions(err, "absolute"));
    s.source.path = "Audio Files/take_3.wav";   // the base source's path
    CHECK(!b.h.apply(s, err));
    CHECK(mentions(err, "already source"));
    // A region on a channel the source does not have.
    Region r = region(b.h.current().next_id, b.source, 0, 10);
    r.channels[0].channel = 1;
    CHECK(!b.h.apply(PlaceRegion{b.playlist, r}, err));
    CHECK(mentions(err, "has no channel 1"));
    // A mono region on a stereo track.
    Ids ids(b.h.current());
    const AddTrack st = add_track(ids, "Stereo", 2);
    CHECK_APPLY(b.h, st);
    CHECK(!b.h.apply(PlaceRegion{st.playlist, region(ids(), b.source, 0, 10)}, err));
    CHECK(mentions(err, "2-channel track"));
    return 0;
}

// apply() is pure: the input is not modified, and the result shares every
// track the operation did not touch.
int test_purity_and_sharing() {
    Base b;
    CHECK(make_base(b) == 0);
    Ids ids(b.h.current());
    CHECK_APPLY(b.h, add_track(ids, "Other"));
    const Snapshot before = b.h.current();
    const EditState deep_copy = *before.edit;
    Snapshot after;
    std::string err;
    CHECK(apply(before, MoveRegion{b.playlist, b.r, 0, 0}, after, err));
    CHECK(*before.edit == deep_copy);
    CHECK(after.revision == before.revision + 1);
    CHECK(after.edit->tracks[1] == before.edit->tracks[1]);   // shared
    CHECK(after.edit->tracks[0] != before.edit->tracks[0]);   // copied
    CHECK(after.edit->markers == before.edit->markers);
    CHECK(after.sources == before.sources);
    // The same operation on the same snapshot gives an equal snapshot:
    // what lets a replica check itself against the engine.
    Snapshot again;
    CHECK(apply(before, MoveRegion{b.playlist, b.r, 0, 0}, again, err));
    CHECK(again == after);
    return 0;
}

// R = [100000, 500000) and S = [500000, 600000) butting, S 500 frames into
// the source: room for a centred 960-frame crossfade, 480 frames each side.
int make_butting(Base& b, Id& s) {
    if (make_base(b) != 0) return 1;
    s = b.h.current().next_id;
    CHECK_APPLY(b.h, (PlaceRegion{b.playlist, region(s, b.source, 500000, 100000, 500)}));
    return 0;
}

const Crossfade kCentre960{0, 0, 960, Align::Centre, FadeShape::EqualPower};

Crossfade centre_960(Id left, Id right) {
    Crossfade x = kCentre960;
    x.left = left;
    x.right = right;
    return x;
}

// The engine multiplies a fade and a crossfade that cover the same frames,
// so a crossfade reaching into the fade at its region's other end is
// refused, from either side and in either order (BACKLOG Track 3 item 1).
int test_crossfade_over_the_other_ends_fade_is_refused() {
    Base b;
    Id s = 0;
    CHECK(make_butting(b, s) == 0);
    std::string err;

    // S's fade-out leaves 400 frames at its start; the crossfade needs 480.
    CHECK_APPLY(b.h, (SetFade{b.playlist, s, FadeEnd::Out, Fade{100000 - 400, FadeShape::Linear}}));
    Snapshot before = b.h.current();
    CHECK(!b.h.apply(SetCrossfade{b.playlist, centre_960(b.r, s)}, err));
    CHECK(mentions(err, "fade-out overlaps the crossfade at its start"));
    CHECK(b.h.current() == before);
    // Exactly meeting it is not an overlap.
    CHECK_APPLY(b.h, (SetFade{b.playlist, s, FadeEnd::Out, Fade{100000 - 480, FadeShape::Linear}}));
    CHECK_APPLY(b.h, (SetCrossfade{b.playlist, centre_960(b.r, s)}));
    CHECK(invariants_hold(b.h.current()));
    // The fade cannot then grow into it either.
    before = b.h.current();
    CHECK(!b.h.apply(SetFade{b.playlist, s, FadeEnd::Out, Fade{100000 - 479, FadeShape::Linear}},
                     err));
    CHECK(mentions(err, "fade-out overlaps the crossfade at its start"));
    CHECK(b.h.current() == before);

    // The left region's fade-in against the crossfade at its end.
    CHECK_APPLY(b.h, (RemoveCrossfade{b.playlist, b.r, s}));
    CHECK_APPLY(b.h, (SetFade{b.playlist, b.r, FadeEnd::In, Fade{400000 - 400, FadeShape::Linear}}));
    before = b.h.current();
    CHECK(!b.h.apply(SetCrossfade{b.playlist, centre_960(b.r, s)}, err));
    CHECK(mentions(err, "fade-in overlaps the crossfade at its end"));
    CHECK(b.h.current() == before);

    // No client can write it either: the invariant the loader checks.
    Snapshot bad = b.h.current();
    auto edit = std::make_shared<EditState>(*bad.edit);
    auto track = std::make_shared<TrackEdit>(*edit->tracks[0]);
    Playlist p = *track->playlists[0];
    p.crossfades.push_back(centre_960(b.r, s));
    track->playlists[0] = std::make_shared<const Playlist>(std::move(p));
    edit->tracks[0] = std::move(track);
    bad.edit = std::move(edit);
    CHECK(!check_invariants(bad, err));
    CHECK(mentions(err, "fade-in overlaps the crossfade at its end"));
    return 0;
}

// A fade the crossfade leaves room for is not refused later by an edit that
// shrinks the region: the fade shortens to meet the crossfade, as a fade
// shortens to fit a trimmed region.
int test_trim_shortens_a_fade_into_the_crossfade() {
    Base b;
    Id s = 0;
    CHECK(make_butting(b, s) == 0);
    CHECK_APPLY(b.h, (SetFade{b.playlist, s, FadeEnd::Out, Fade{100000 - 480, FadeShape::Linear}}));
    CHECK_APPLY(b.h, (SetCrossfade{b.playlist, centre_960(b.r, s)}));
    CHECK_APPLY(b.h, (TrimRegion{b.playlist, s, Edge::End, 550000}));
    const Playlist& p = playlist_of(b.h.current(), 0);
    CHECK(p.crossfades.size() == 1);
    const Region* r = find(p, s);
    CHECK(r != nullptr && r->length == 50000 && r->fade_out.length == 50000 - 480);
    CHECK(invariants_hold(b.h.current()));
    return 0;
}

// Clearing a crossfade brings back the fade kept under it. One that runs
// into the crossfade at the region's other end shortens to meet it, as on an
// edge edit: the operator never saw that fade and cannot edit it while the
// other end is crossfaded, so refusing would leave no way out (PR #69
// review, note 2).
int test_clearing_a_crossfade_shortens_the_fade_it_reveals() {
    Base b;
    Id s = 0;
    CHECK(make_butting(b, s) == 0);
    Ids ids(b.h.current());
    const Id t = ids();
    CHECK_APPLY(b.h, (PlaceRegion{b.playlist, region(t, b.source, 600000, 100000, 700000)}));
    CHECK_APPLY(b.h, (SetFade{b.playlist, s, FadeEnd::In, Fade{99600, FadeShape::Linear}}));
    CHECK_APPLY(b.h, (SetCrossfade{b.playlist, centre_960(b.r, s)}));
    CHECK_APPLY(b.h, (SetCrossfade{b.playlist, centre_960(s, t)}));
    const Snapshot before = b.h.current();
    CHECK_APPLY(b.h, (RemoveCrossfade{b.playlist, b.r, s}));
    const Playlist& p = playlist_of(b.h.current(), 0);
    CHECK(p.crossfades.size() == 1 && p.crossfades[0].left == s);
    const Region* r = find(p, s);
    CHECK(r != nullptr && r->fade_in.length == 100000 - 480);
    CHECK(invariants_hold(b.h.current()));
    // One undo step: the crossfade and the full fade come back together.
    CHECK(b.h.undo());
    CHECK(*b.h.current().edit == *before.edit);
    return 0;
}

// A punch near the start of a region with a long fade-in: the take's
// crossfade wins and the fade-in shortens. Refusing would lose the take.
int test_punch_shortens_the_fade_it_meets() {
    Base b;
    CHECK(make_base(b) == 0);
    CHECK_APPLY(b.h, (SetFade{b.playlist, b.r, FadeEnd::In, Fade{150000, FadeShape::Linear}}));
    const Frames A = 200000, B = 300000, H = 48000, X = 240;
    Ids ids(b.h.current());
    const AddSource take = add_source(ids, (B - A) + 2 * H, 1, b.track);
    CHECK_APPLY(b.h, take);
    const Id n = ids();
    RecordTake op;
    op.track = b.track;
    op.playlist = b.playlist;
    op.region = region(n, take.source.id, A, B - A, H);
    op.split_right_id = ids();
    op.crossfades = {Crossfade{b.r, n, X, Align::Centre, FadeShape::EqualPower}};
    CHECK_APPLY(b.h, op);
    const Region* r = find(playlist_of(b.h.current(), 0), b.r);
    CHECK(r != nullptr && r->length == A - 100000);
    CHECK(r->fade_in.length == (A - 100000) - X / 2);
    CHECK(invariants_hold(b.h.current()));
    return 0;
}

// Shuffle's ripple: the tail moves as one, the gaps between its regions
// stay, one undo step puts it back, and what would overlap is refused.
int test_shift_regions() {
    Base b;
    CHECK(make_base(b) == 0);
    Ids ids(b.h.current());
    const AddSource s2 = add_source(ids, 1'000'000, 1, b.track);
    CHECK_APPLY(b.h, s2);
    const Id second = ids();
    CHECK_APPLY(b.h, (PlaceRegion{b.playlist, region(second, s2.source.id, 600000, 100000)}));
    const Id third = ids();
    CHECK_APPLY(b.h, (PlaceRegion{b.playlist, region(third, s2.source.id, 800000, 50000)}));
    const auto before = b.h.current().edit;

    CHECK_APPLY(b.h, (ShiftRegions{b.playlist, 600000, -50000}));
    Playlist p = playlist_of(b.h.current(), 0);
    CHECK(p.regions.size() == 3);
    CHECK(find(p, b.r)->position == 100000);
    CHECK(find(p, second)->position == 550000);
    CHECK(find(p, third)->position == 750000);
    CHECK(invariants_hold(b.h.current()));
    CHECK(b.h.undo());
    CHECK(*b.h.current().edit == *before);

    CHECK_APPLY(b.h, (ShiftRegions{b.playlist, 600000, 25000}));
    p = playlist_of(b.h.current(), 0);
    CHECK(find(p, second)->position == 625000 && find(p, third)->position == 825000);
    CHECK(invariants_hold(b.h.current()));
    CHECK(b.h.undo());

    std::string err;
    const auto refused = [&](ShiftRegions op) {
        const auto edit = b.h.current().edit;
        const bool ok = b.h.apply(op, err);
        return !ok && b.h.current().edit == edit && !err.empty();
    };
    CHECK(refused({b.playlist, 600000, 0}));
    CHECK(refused({b.playlist, 600000, -150000}));    // onto the region that stays
    CHECK(refused({b.playlist, 0, -100001}));              // before frame 0
    CHECK(refused({b.playlist, 900000, 10}));         // nothing starts there
    CHECK(refused({b.playlist, 600000, kMaxInteger}));  // past the timeline
    CHECK(refused({b.playlist + 99, 0, 10}));         // no such playlist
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
    t(test_overwrite_four_cases);
    t(test_split_needs_an_id);
    t(test_punch_in_and_undo);
    t(test_split_inside_a_crossfade_drops_it);
    t(test_crossfade_without_handle_is_refused);
    t(test_fit_crossfade_to_short_handles);
    t(test_record_take_on_the_wrong_track);
    t(test_move_trim_split_remove);
    t(test_fades_crossfades_playlists_markers_tracks);
    t(test_mix_and_settings_are_not_edits);
    t(test_ids_and_sources);
    t(test_purity_and_sharing);
    t(test_crossfade_over_the_other_ends_fade_is_refused);
    t(test_trim_shortens_a_fade_into_the_crossfade);
    t(test_punch_shortens_the_fade_it_meets);
    t(test_clearing_a_crossfade_shortens_the_fade_it_reveals);
    t(test_shift_regions);
    if (failed != 0) {
        std::fprintf(stderr, "model_apply: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("model_apply: %d passed\n", run);
    return 0;
}
