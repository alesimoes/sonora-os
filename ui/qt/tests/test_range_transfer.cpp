// SPDX-License-Identifier: GPL-3.0-or-later
//
// A time range moved or copied to another track at the same time (ADR-0368),
// from the controller: the inside part lands at x..y on the destination, the
// destination is overwritten, every refusal changes nothing, one undo step
// restores every track, and Cut, Down, Paste keeps the time.
#include <cstdio>
#include <map>
#include <memory>
#include <string>

#include "edit_controller.h"
#include "timeline_document.h"
#include "track_row_geometry.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::model;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

constexpr uint32_t kRate = 48000;
constexpr Frames kBar = 96000;
constexpr Frames kBeat = 24000;
// The range: it cuts every region [kBar, 3 * kBar).
constexpr Frames kFrom = kBar + kBeat;
constexpr Frames kTo = 2 * kBar;
// Row r's region plays its source from kBar + r * kSpacing, so a moved piece
// says where it came from by its source offset.
constexpr Frames kSpacing = 4 * kBar;

constexpr int kStereo = 4;
constexpr int kMidi = 5;
constexpr int kFrozen = 6;

Region make_region(Id id, Frames at, Frames length, Frames offset, Id source, int channels) {
    Region r;
    r.id = id;
    r.name = "R";
    r.position = at;
    r.length = length;
    r.source_offset = offset;
    for (int c = 0; c < channels; ++c) r.channels.push_back({source, static_cast<uint16_t>(c)});
    return r;
}

Frames origin(int row) { return kBar + row * kSpacing; }

// Rows 0-3: mono, one region [kBar, 3 * kBar) each (ids 10..40), row 0 with
// a volume breakpoint inside the range. Row 4: stereo, the same. Row 5:
// MIDI. Row 6: mono, its playlist a Track Freeze's. `crowd` fills row 0's
// range with more short regions than one Compound may hold.
Snapshot rig(bool crowd = false, bool rich = false) {
    Snapshot s = make_empty_session(7, kRate);
    auto pool = std::make_shared<SourcePool>();
    Source mono;
    mono.id = 100;
    mono.path = "Audio Files/Mono.wav";
    mono.length = 40 * kBar;
    Source stereo = mono;
    stereo.id = 101;
    stereo.path = "Audio Files/Stereo.wav";
    stereo.channels = 2;
    pool->sources = {mono, stereo};
    s.sources = pool;
    s.next_id = 2000;
    auto edit = std::make_shared<EditState>(*s.edit);
    for (int row = 0; row <= kStereo; ++row) {
        auto t = std::make_shared<TrackEdit>(*edit->tracks[static_cast<std::size_t>(row)]);
        auto p = std::make_shared<Playlist>(*t->playlists[0]);
        const bool st = row == kStereo;
        if (st) t->channels = 2;
        p->regions = {make_region(10 * (row + 1), kBar, 2 * kBar, origin(row), st ? 101 : 100,
                                  st ? 2 : 1)};
        if (crowd && row == 0) {
            p->regions.clear();
            for (int i = 0; i < 300; ++i) {
                p->regions.push_back(make_region(1000 + i, kFrom + i * 200, 100, i * 200, 100, 1));
            }
        }
        if (rich && row == 0) {
            // Two butted clips inside the range: gain, edge fades, a crossfade.
            Region a = make_region(10, kFrom, kBeat, origin(0) + kBeat, 100, 1);
            a.gain_db = -3.0f;
            a.fade_in.length = 500;
            Region b = make_region(11, kFrom + kBeat, kBeat, origin(0) + 2 * kBeat, 100, 1);
            b.fade_out.length = 500;
            p->regions = {a, b};
            Crossfade x;
            x.left = 10;
            x.right = 11;
            x.length = 1000;
            p->crossfades = {x};
        }
        t->playlists[0] = p;
        if (row == 0) {
            auto lane = std::make_shared<AutomationLane>();
            lane->param = AutomationParam::Volume;
            lane->points = {{kFrom + kBeat, 0.5f}};
            t->automation = {lane};
        }
        edit->tracks[static_cast<std::size_t>(row)] = t;
    }
    auto midi = std::make_shared<TrackEdit>(*edit->tracks[kMidi]);
    midi->kind = TrackKind::Midi;
    edit->tracks[kMidi] = midi;
    auto frozen = std::make_shared<TrackEdit>(*edit->tracks[kFrozen]);
    auto fp = std::make_shared<Playlist>(*frozen->playlists[0]);
    fp->freeze = PlaylistFreeze{};
    fp->regions = {make_region(70, kBar, 2 * kBar, origin(kFrozen), 100, 1)};
    frozen->playlists[0] = fp;
    edit->tracks[kFrozen] = frozen;
    s.edit = edit;
    return s;
}

struct Rig {
    ModelDocument doc;
    EditController c{doc};
    std::string why;
    explicit Rig(bool crowd = false, bool rich = false) : doc(rig(crowd, rich)) {
        c.set_viewport(1000, 700);
        c.set_mode(EditMode::Slip);
    }
    std::size_t depth() const { return doc.history().undo_depth(); }
    const Playlist& playlist(int row) const {
        return *active_playlist(doc.snapshot().edit->tracks[static_cast<std::size_t>(row)].get());
    }
    const Region* playing_from(int row, Frames src) const {
        for (const Region& r : playlist(row).regions) {
            if (r.source_offset == src) return &r;
        }
        return nullptr;
    }
    bool untouched(int row) const {
        const Playlist& p = playlist(row);
        return p.regions.size() == 1 && p.regions[0].position == kBar &&
               p.regions[0].length == 2 * kBar && p.regions[0].source_offset == origin(row);
    }
    // Nothing of the row's own material is left inside [a, b).
    bool emptied(int row, Frames a, Frames b) const {
        for (const Region& r : playlist(row).regions) {
            const bool own = r.source_offset >= origin(row) && r.source_offset < origin(row) + 2 * kBar;
            if (own && r.position < b && r.end() > a) return false;
        }
        return true;
    }
    // Row `to` plays row `from`'s inside part at `at`, exactly the range long.
    bool landed(int to, int from, Frames at) const {
        const Region* m = playing_from(to, origin(from) + (kFrom - kBar));
        return m != nullptr && m->position == at && m->length == kTo - kFrom;
    }
    // The outside parts of row `row` stay where they were.
    bool edges_kept(int row) const {
        const Region* left = playing_from(row, origin(row));
        const Region* right = playing_from(row, origin(row) + (kTo - kBar));
        return left != nullptr && left->position == kBar && left->end() == kFrom &&
               right != nullptr && right->position == kTo && right->end() == 3 * kBar;
    }
    double y_of(int row) const { return c.view().y_of_track(row) + c.view().track_height * 0.75; }
};

int test_move_down_keeps_the_time_and_is_one_undo() {
    Rig r;
    r.c.select_range(0, kFrom, kTo, 1);
    CHECK(r.c.transfer_range(+1, 0, false, r.why));
    CHECK(r.depth() == 1);
    CHECK(r.landed(1, 0, kFrom));
    CHECK(r.edges_kept(0) && r.emptied(0, kFrom, kTo));
    CHECK(r.edges_kept(1) && r.emptied(1, kFrom, kTo));
    CHECK(r.c.selection().track == 1 && r.c.selection().start == kFrom &&
          r.c.selection().end == kTo);
    CHECK(r.c.undo(r.why));
    CHECK(r.untouched(0) && r.untouched(1));
    CHECK(r.c.redo(r.why));
    CHECK(r.landed(1, 0, kFrom) && r.emptied(0, kFrom, kTo));
    return 0;
}

int test_copy_leaves_the_source() {
    Rig r;
    r.c.select_range(0, kFrom, kTo, 1);
    CHECK(r.c.transfer_range(+1, 0, true, r.why));
    CHECK(r.depth() == 1);
    CHECK(r.untouched(0));
    CHECK(r.landed(1, 0, kFrom) && r.edges_kept(1));
    return 0;
}

int test_time_delta_moves_in_time_too() {
    Rig r;
    r.c.select_range(1, kFrom, kTo, 1);
    CHECK(r.c.transfer_range(-1, kBeat, false, r.why));
    CHECK(r.landed(0, 1, kFrom + kBeat));
    CHECK(r.emptied(1, kFrom, kTo));
    CHECK(r.c.selection().track == 0 && r.c.selection().start == kFrom + kBeat);
    return 0;
}

int test_several_tracks_keep_their_offset() {
    Rig r;
    r.c.select_range(0, kFrom, kTo, 1);
    CHECK(r.c.select_tracks({0, 2}));
    CHECK(r.c.transfer_range(+1, 0, false, r.why));
    CHECK(r.depth() == 1);
    CHECK(r.landed(1, 0, kFrom) && r.landed(3, 2, kFrom));
    CHECK((r.c.selected_tracks() == std::vector<int>{1, 3}));

    // Interleaved: 0,1 -> 1,2. Row 1 is cleared once and ends with row 0's
    // piece; row 2 gets row 1's.
    Rig i;
    i.c.select_range(0, kFrom, kTo, 2);
    CHECK(i.c.transfer_range(+1, 0, false, i.why));
    CHECK(i.landed(1, 0, kFrom) && i.landed(2, 1, kFrom));
    CHECK(i.emptied(0, kFrom, kTo) && i.emptied(1, kFrom, kTo) && i.emptied(2, kFrom, kTo));
    CHECK(i.c.undo(i.why));
    for (int row = 0; row < 3; ++row) CHECK(i.untouched(row));

    // Past the last track: refused whole.
    Rig p;
    p.c.select_range(2, kFrom, kTo, 2);
    CHECK(!p.c.transfer_range(+5, 0, false, p.why) && p.why.find("no visible track below") != std::string::npos);
    CHECK(p.depth() == 0 && p.untouched(2) && p.untouched(3));
    return 0;
}

int test_refusals_change_nothing() {
    Rig r;
    const auto refused = [&r](int row, int offset, const char* says) {
        r.c.select_range(row, kFrom, kTo, 1);
        const uint64_t rev = r.doc.snapshot().revision;
        const bool ok = r.c.transfer_range(offset, 0, false, r.why);
        if (ok || r.why.find(says) == std::string::npos) {
            std::fprintf(stderr, "  row %d %+d: %s\n", row, offset, r.why.c_str());
            return false;
        }
        return r.doc.snapshot().revision == rev && r.depth() == 0;
    };
    CHECK(refused(3, +1, "stereo"));          // mono onto stereo
    CHECK(refused(kStereo, -1, "mono"));      // stereo onto mono
    CHECK(refused(kStereo, +1, "MIDI"));
    CHECK(refused(3, +3, "frozen"));       // a frozen destination
    CHECK(refused(kFrozen, -2, "frozen"));  // a frozen source is not emptied
    r.c.set_mode(EditMode::Shuffle);
    CHECK(refused(0, +1, "Shuffle"));
    r.c.set_mode(EditMode::Spot);
    CHECK(refused(0, +1, "Spot"));
    r.c.set_mode(EditMode::Slip);
    CHECK(refused(0, 0, "where it already is"));
    r.c.select_range(0, kFrom, kFrom, 1);
    CHECK(!r.c.transfer_range(+1, 0, false, r.why) && r.why.find("time range") != std::string::npos);

    Rig big(true);
    big.c.select_range(0, kFrom, kTo, 1);
    CHECK(!big.c.transfer_range(+1, 0, false, big.why));
    CHECK(big.depth() == 0 && big.playlist(0).regions.size() == 300);
    return 0;
}

int test_automation_stays_with_a_notice() {
    Rig r;
    r.c.select_range(0, kFrom, kTo, 1);
    CHECK(r.c.transfer_range(+1, 0, false, r.why));
    const std::string note = r.c.take_follow_notice();
    CHECK(note.find("Volume") != std::string::npos && note.find("stays") != std::string::npos);
    const TrackEdit& t0 = *r.doc.snapshot().edit->tracks[0];
    const TrackEdit& t1 = *r.doc.snapshot().edit->tracks[1];
    CHECK(t0.automation.size() == 1 && t1.automation.empty());
    return 0;
}

int test_cut_down_paste_keeps_the_time() {
    Rig r;
    r.c.select_range(0, kFrom, kTo, 1);
    CHECK(r.c.cut(r.why));
    CHECK(r.c.select_next_track(+1, r.why));
    CHECK(r.c.selection().track == 1 && r.c.selection().start == kFrom &&
          r.c.selection().end == kTo);
    CHECK(r.c.paste(r.why));
    CHECK(r.landed(1, 0, kFrom));
    // A click on another track still starts a new selection.
    r.c.select_track(3);
    CHECK(!r.c.selection().has_range());
    return 0;
}

int test_drag_to_the_next_row() {
    Rig r;
    r.c.set_tool(Tool::Grab);
    r.c.select_range(0, kFrom, kTo, 1);
    const double x = r.c.view().x_of(kFrom + kBeat);
    // Shift holds the time through a sideways wobble.
    r.c.set_drag_keys(false, true);
    CHECK(r.c.press(x, r.y_of(0), r.why));
    CHECK(r.c.drag().range);
    r.c.move(x + 30, r.y_of(1));
    CHECK(r.c.drag().row_to == 1);
    CHECK(r.c.release(x + 30, r.y_of(1), r.why));
    CHECK(r.depth() == 1 && r.landed(1, 0, kFrom) && r.emptied(0, kFrom, kTo));

    // Alt copies; a small wobble without Shift stays inside the dead zone.
    Rig c;
    c.c.set_tool(Tool::Grab);
    c.c.select_range(0, kFrom, kTo, 1);
    c.c.set_drag_keys(true, false);
    CHECK(c.c.press(x, c.y_of(0), c.why));
    c.c.move(x + 4, c.y_of(1));
    CHECK(c.c.release(x + 4, c.y_of(1), c.why));
    CHECK(c.untouched(0) && c.landed(1, 0, kFrom));

    // Escape during the drag leaves everything as it was.
    Rig e;
    e.c.set_tool(Tool::Grab);
    e.c.select_range(0, kFrom, kTo, 1);
    CHECK(e.c.press(x, e.y_of(0), e.why));
    e.c.move(x, e.y_of(1));
    e.c.cancel_drag();
    CHECK(e.c.release(x, e.y_of(1), e.why));
    CHECK(e.depth() == 0 && e.untouched(0) && e.untouched(1));
    return 0;
}

// Rows 0 and 2 are shown, row 1 is hidden.
struct HideRow1 final : RowPolicy {
    bool active() const override { return true; }
    RowSpec row(int index, std::uint64_t) const override {
        RowSpec r;
        r.hidden = index == 1;
        return r;
    }
};

int test_hidden_tracks_are_stepped_over() {
    for (const bool copy : {false, true}) {
        Rig r;
        HideRow1 hide;
        r.c.set_row_policy(&hide);
        r.c.select_range(0, kFrom, kTo, 1);
        CHECK(r.c.transfer_range(+1, 0, copy, r.why));
        CHECK(r.untouched(1) && r.landed(2, 0, kFrom));
        CHECK(copy ? r.untouched(0) : r.emptied(0, kFrom, kTo));
        CHECK(r.c.selection().track == 2);
    }
    // Picked 0 and 2 go to 2 and 3; row 2 is cleared once.
    Rig m;
    HideRow1 hide;
    m.c.set_row_policy(&hide);
    m.c.select_range(0, kFrom, kTo, 1);
    CHECK(m.c.select_tracks({0, 2}));
    CHECK(m.c.transfer_range(+1, 0, false, m.why));
    CHECK(m.untouched(1) && m.landed(2, 0, kFrom) && m.landed(3, 2, kFrom));
    // Back up from 2 lands on 0, not on the hidden row.
    Rig u;
    u.c.set_row_policy(&hide);
    u.c.select_range(2, kFrom, kTo, 1);
    CHECK(u.c.transfer_range(-1, 0, false, u.why));
    CHECK(u.untouched(1) && u.landed(0, 2, kFrom));
    return 0;
}

int test_click_inside_a_one_track_range_picks_the_clip() {
    Rig r;
    r.c.set_tool(Tool::Grab);
    r.c.select_range(0, kFrom, kTo, 1);
    const double x = r.c.view().x_of(kFrom + kBeat);
    CHECK(r.c.press(x, r.y_of(0), r.why));
    CHECK(r.c.release(x, r.y_of(0), r.why));
    CHECK(r.depth() == 0 && r.c.selection().region == 10);
    return 0;
}

int test_gain_fades_and_crossfade_travel_unchanged() {
    for (const bool copy : {false, true}) {
        Rig r(false, true);
        r.c.select_range(0, kFrom, kTo, 1);
        CHECK(r.c.transfer_range(+1, 0, copy, r.why));
        const Region* a = r.playing_from(1, origin(0) + kBeat);
        const Region* b = r.playing_from(1, origin(0) + 2 * kBeat);
        CHECK(a != nullptr && a->position == kFrom && a->gain_db == -3.0f &&
              a->fade_in.length == 500);
        CHECK(b != nullptr && b->position == kFrom + kBeat && b->fade_out.length == 500);
        const Playlist& p = r.playlist(1);
        CHECK(p.crossfades.size() == 1 && p.crossfades[0].left == a->id &&
              p.crossfades[0].right == b->id && p.crossfades[0].length == 1000);
        CHECK(copy ? r.playlist(0).crossfades.size() == 1 : r.playlist(0).regions.empty());
    }
    return 0;
}

int test_disjoint_spans_on_one_track() {
    // 0,1 -> 1,2 and past row 1's region: its old and new places are cleared apart.
    Rig r;
    r.c.select_range(0, kFrom, kTo, 2);
    const Frames later = 3 * kBar - kFrom;
    CHECK(r.c.transfer_range(+1, later, false, r.why));
    CHECK(r.landed(1, 0, 3 * kBar) && r.landed(2, 1, 3 * kBar));
    CHECK(r.emptied(1, kFrom, kTo) && r.edges_kept(1));
    // Not past it: one region reaches both places, refused whole.
    Rig s;
    s.c.select_range(0, kFrom, kTo, 2);
    CHECK(!s.c.transfer_range(+1, kTo - kFrom + kBeat, false, s.why));
    CHECK(s.why.find("reaches into both") != std::string::npos && s.depth() == 0);
    return 0;
}

}  // namespace

int main() {
    if (test_move_down_keeps_the_time_and_is_one_undo() != 0) return 1;
    if (test_copy_leaves_the_source() != 0) return 1;
    if (test_time_delta_moves_in_time_too() != 0) return 1;
    if (test_several_tracks_keep_their_offset() != 0) return 1;
    if (test_refusals_change_nothing() != 0) return 1;
    if (test_automation_stays_with_a_notice() != 0) return 1;
    if (test_cut_down_paste_keeps_the_time() != 0) return 1;
    if (test_drag_to_the_next_row() != 0) return 1;
    if (test_hidden_tracks_are_stepped_over() != 0) return 1;
    if (test_click_inside_a_one_track_range_picks_the_clip() != 0) return 1;
    if (test_gain_fades_and_crossfade_travel_unchanged() != 0) return 1;
    if (test_disjoint_spans_on_one_track() != 0) return 1;
    std::printf("test_range_transfer: ok\n");
    return 0;
}
