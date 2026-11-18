// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fades, Trim to the insertion point and Consolidate on a selection that
// spans several tracks: each is one undo step on every track, or a refusal
// that names the track and changes none (ui.editing.commands).
#include <cstdio>
#include <memory>
#include <string>

#include "consolidate_send.h"
#include "edit_controller.h"
#include "timeline_document.h"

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

Region make_region(Id id, const char* name, Frames at, Frames length) {
    Region r;
    r.id = id;
    r.name = name;
    r.position = at;
    r.length = length;
    r.source_offset = at;  // handles both sides: the source is 20 bars
    r.channels = {{100, 0}};
    return r;
}

// Tracks 0-2: one region, bars [1, 3), ids 10, 20, 30. Track 3: a MIDI
// track with nothing on it.
Snapshot rig(bool grouped) {
    Snapshot s = make_empty_session(4, kRate);
    auto pool = std::make_shared<SourcePool>();
    Source take;
    take.id = 100;
    take.path = "Audio Files/Take 1.wav";
    take.length = 20 * kBar;
    pool->sources.push_back(take);
    s.sources = pool;
    s.next_id = 200;
    auto edit = std::make_shared<EditState>(*s.edit);
    for (int row = 0; row < 3; ++row) {
        auto t = std::make_shared<TrackEdit>(*edit->tracks[row]);
        auto p = std::make_shared<Playlist>(*t->playlists[0]);
        p->regions = {make_region(10 * (row + 1), "R", kBar, 2 * kBar)};
        // A clip in a group does not ripple under Shuffle.
        if (grouped && row == 2) p->regions[0].clip_group = 77;
        t->playlists[0] = p;
        edit->tracks[row] = t;
    }
    auto midi = std::make_shared<TrackEdit>(*edit->tracks[3]);
    midi->kind = TrackKind::Midi;
    edit->tracks[3] = midi;
    s.edit = edit;
    return s;
}

std::size_t crossfades_on(const ModelDocument& d, int row) {
    return active_playlist(d.snapshot().edit->tracks[row].get())->crossfades.size();
}

struct Rig {
    ModelDocument doc;
    EditController c;
    std::string why;
    explicit Rig(bool grouped = false) : doc(rig(grouped)), c(doc) { c.set_viewport(1000, 200); }
    std::size_t depth() const { return doc.history().undo_depth(); }
    const Region* region(Id id) const { return find_region(doc.snapshot(), id); }
    Id playlist(int row) const { return doc.snapshot().edit->tracks[row]->active_playlist; }
    bool undo() { return c.undo(why); }
    bool has(const char* text) const { return why.find(text) != std::string::npos; }
    std::string name(int row) const { return doc.snapshot().edit->tracks[row]->name; }
};

int test_fade_to_start_end() {
    Rig r;
    r.c.select_range(0, 2 * kBar, 2 * kBar, 3);
    CHECK(r.c.fade_to_start(r.why) && r.depth() == 1);
    for (const Id id : {10, 20, 30}) CHECK(r.region(id)->fade_in.length == kBar);
    CHECK(r.undo() && r.depth() == 0);
    for (const Id id : {10, 20, 30}) CHECK(r.region(id)->fade_in.length == 0);

    CHECK(r.c.fade_to_end(r.why) && r.depth() == 1);
    for (const Id id : {10, 20, 30}) CHECK(r.region(id)->fade_out.length == kBar);
    CHECK(r.undo());

    // A track with nothing under the point is skipped; the rest still fade.
    r.c.select_range(0, 2 * kBar, 2 * kBar, 3);
    CHECK(r.doc.submit(MoveRegion{r.playlist(1), 20, 6 * kBar}, r.why));
    const std::size_t before = r.depth();
    CHECK(r.c.fade_to_start(r.why) && r.depth() == before + 1);
    CHECK(r.region(10)->fade_in.length == kBar && r.region(20)->fade_in.length == 0 &&
          r.region(30)->fade_in.length == kBar);
    return 0;
}

int test_refused_track_refuses_all() {
    Rig r;
    // Track 1's region has a long fade-out, so a fade-in of a bar cannot fit.
    CHECK(r.doc.submit(SetFade{r.playlist(1), 20, FadeEnd::Out, Fade{kBar + kBar * 3 / 4, FadeShape::Linear}},
                       r.why));
    const uint64_t rev = r.doc.snapshot().revision;
    r.c.select_range(0, 2 * kBar, 2 * kBar, 3);
    CHECK(!r.c.fade_to_start(r.why) && r.has(r.name(1).c_str()) && r.has("run into"));
    CHECK(r.doc.snapshot().revision == rev);
    CHECK(r.region(10)->fade_in.length == 0 && r.region(30)->fade_in.length == 0);

    r.c.select_range(0, kBar / 2, kBar + kBar / 2, 3);
    CHECK(!r.c.fade_selection(r.why) && r.has(r.name(1).c_str()) && r.has("Nothing was faded"));
    CHECK(r.doc.snapshot().revision == rev);

    // A MIDI track in the selection refuses the gesture, naming it.
    r.c.select_range(0, kBar / 2, kBar + kBar / 2, 4);
    CHECK(!r.c.fade_selection(r.why) && r.has(r.name(3).c_str()) && r.has("MIDI"));
    r.c.select_range(0, 2 * kBar, 2 * kBar, 4);
    CHECK(!r.c.fade_to_end(r.why) && r.has(r.name(3).c_str()) && r.has("MIDI"));
    CHECK(!r.c.trim_start_to_insertion(r.why) && r.has(r.name(3).c_str()) && r.has("MIDI"));
    CHECK(r.doc.snapshot().revision == rev);
    return 0;
}

int test_fading_a_selection() {
    Rig r;
    r.c.select_range(0, kBar / 2, kBar + kBar / 2, 3);
    CHECK(r.c.fade_selection(r.why) && r.depth() == 1);
    for (const Id id : {10, 20, 30}) CHECK(r.region(id)->fade_in.length == kBar / 2);
    CHECK(r.undo());
    for (const Id id : {10, 20, 30}) CHECK(r.region(id)->fade_in.length == 0);

    return 0;
}

int test_batch_over_cuts_and_regions() {
    Rig r;
    // A cut at 2 bars on tracks 0 and 1: one crossfade each, one undo step.
    const Id right0 = r.doc.reserve_id();
    CHECK(r.doc.submit(SplitRegion{r.playlist(0), 10, 2 * kBar, right0}, r.why));
    CHECK(r.doc.submit(SplitRegion{r.playlist(1), 20, 2 * kBar, r.doc.reserve_id()}, r.why));
    const std::size_t base = r.depth();
    r.c.select_range(0, 2 * kBar - kBeat, 2 * kBar + kBeat, 2);
    CHECK(r.c.fade_selection(r.why) && r.depth() == base + 1);
    CHECK(crossfades_on(r.doc, 0) == 1 && crossfades_on(r.doc, 1) == 1);
    CHECK(r.undo());
    CHECK(crossfades_on(r.doc, 0) == 0 && crossfades_on(r.doc, 1) == 0);

    // Two cuts on one track: both get a crossfade, not a refusal.
    CHECK(r.doc.submit(SplitRegion{r.playlist(0), right0, 2 * kBar + kBar / 2, r.doc.reserve_id()}, r.why));
    const std::size_t two = r.depth();
    r.c.select_range(0, 2 * kBar - kBeat, 2 * kBar + kBar / 2 + kBeat, 1);
    CHECK(r.c.fade_selection(r.why) && r.depth() == two + 1);
    CHECK(crossfades_on(r.doc, 0) == 2);
    CHECK(r.undo() && crossfades_on(r.doc, 0) == 0);

    // A range over two regions' ends and starts fades each of them.
    Rig q;
    const Id bid = q.doc.reserve_id();
    CHECK(q.doc.submit(PlaceRegion{q.playlist(0), make_region(bid, "B", 4 * kBar, kBar)}, q.why));
    const std::size_t d = q.depth();
    q.c.select_range(0, 2 * kBar + kBar / 2, 4 * kBar + kBar / 2, 1);
    CHECK(q.c.fade_selection(q.why) && q.depth() == d + 1);
    CHECK(q.region(10)->fade_out.length == kBar / 2 && q.region(bid)->fade_in.length == kBar / 2);
    CHECK(q.undo() && q.region(10)->fade_out.length == 0 && q.region(bid)->fade_in.length == 0);
    return 0;
}

int test_dialog_on_several_tracks() {
    Rig r;
    r.c.select_range(0, kBar / 2, kBar + kBar / 2, 3);
    FadeTarget t;
    CHECK(r.c.fade_target(t, r.why) && t.kind == FadeTarget::Kind::FadeIn);
    CHECK(r.c.apply_fades(FadeSettings{FadeShape::SCurve, kBeat, Align::Post}, r.why));
    CHECK(r.depth() == 1);
    for (const Id id : {10, 20, 30}) {
        CHECK(r.region(id)->fade_in.length == kBeat && r.region(id)->fade_in.shape == FadeShape::SCurve);
    }
    CHECK(r.c.fade_target(t, r.why) && t.existing);
    CHECK(r.c.remove_fades(r.why) && r.depth() == 2);
    for (const Id id : {10, 20, 30}) CHECK(r.region(id)->fade_in.length == 0);
    CHECK(!r.c.remove_fades(r.why) && r.has("no fade"));
    CHECK(r.undo() && r.region(20)->fade_in.length == kBeat);
    return 0;
}

int test_trim_on_several_tracks() {
    Rig r;
    r.c.select_range(0, kBar + kBar / 2, kBar + kBar / 2, 3);
    CHECK(r.c.trim_start_to_insertion(r.why) && r.depth() == 1);
    for (const Id id : {10, 20, 30}) {
        CHECK(r.region(id)->position == kBar + kBar / 2 && r.region(id)->end() == 3 * kBar);
    }
    CHECK(r.undo());
    for (const Id id : {10, 20, 30}) CHECK(r.region(id)->position == kBar);
    CHECK(r.c.trim_end_to_insertion(r.why) && r.depth() == 1);
    for (const Id id : {10, 20, 30}) CHECK(r.region(id)->end() == kBar + kBar / 2);

    // Nothing under the point on any selected track: refused, by count.
    CHECK(r.undo());
    r.c.select_range(0, 8 * kBar, 8 * kBar, 3);
    CHECK(!r.c.trim_start_to_insertion(r.why) && r.has("any of the 3 selected tracks"));
    CHECK(r.depth() == 0);

    // Shuffle: a grouped clip on one track refuses all of them, naming it.
    Rig g(true);
    Rig& r2 = g;
    r2.c.set_mode(EditMode::Shuffle);
    const uint64_t rev = r2.doc.snapshot().revision;
    r2.c.select_range(0, kBar + kBar / 2, kBar + kBar / 2, 3);
    CHECK(!r2.c.trim_start_to_insertion(r2.why) && r2.has(r2.name(2).c_str()) && r2.has("grouped"));
    CHECK(r2.doc.snapshot().revision == rev && r2.region(10)->position == kBar);
    return 0;
}

int test_consolidate_on_several_tracks() {
    Rig r;
    std::vector<EditController::ConsolidateRequest> req;
    r.c.select_range(0, kBar, 2 * kBar, 1);
    CHECK(r.c.consolidate_request(req, r.why) && req.size() == 1 && req[0].start == kBar);
    // ADR-0288: every track of the range, sent as one batch; an engine
    // without the capability keeps the one-track refusal.
    r.c.select_range(0, kBar, 2 * kBar, 3);
    CHECK(r.c.consolidate_request(req, r.why) && req.size() == 3);
    const auto send = [](const QString&, const QString&) {};
    CHECK(!send_consolidate(send, req, false, "the consolidated file", r.why) &&
          r.has("one track at a time") && r.has("Nothing was consolidated"));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_fade_to_start_end();
    failed += test_refused_track_refuses_all();
    failed += test_fading_a_selection();
    failed += test_batch_over_cuts_and_regions();
    failed += test_dialog_on_several_tracks();
    failed += test_trim_on_several_tracks();
    failed += test_consolidate_on_several_tracks();
    if (failed == 0) std::printf("ui_edit_multitrack: ok\n");
    return failed == 0 ? 0 : 1;
}
