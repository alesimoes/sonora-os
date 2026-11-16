// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fade tool: the Fades dialog's controller side (what the selection would
// fade, the shape, length and alignment it applies, removal), the Smart Tool's
// crossfade drag from a cut, and the edit.fades commands with their held
// notices. The model and fit_crossfade have their own tests; these hold the
// ways in to them.
#include <QGuiApplication>
#include <QSignalSpy>
#include <QTest>
#include <cstdio>
#include <memory>
#include <string>

#include "edit_controller.h"
#include "peak_source.h"
#include "session_model.h"
#include "sonora/command.h"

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

Region make_region(Id id, const char* name, Frames at, Frames length, Frames offset, Id source) {
    Region r;
    r.id = id;
    r.name = name;
    r.position = at;
    r.length = length;
    r.source_offset = offset;
    r.channels = {{source, 0}};
    return r;
}

// Track 1: A [1, 3) bars out of a long source, so a cut made inside it has
// handles both sides. Track 2: C and D butt at 2 bars, each on a source as
// long as the clip, so there is no handle to crossfade over.
Snapshot rig() {
    Snapshot s = make_empty_session(2, kRate);
    auto pool = std::make_shared<SourcePool>();
    for (const Id id : {Id(100), Id(101), Id(102)}) {
        Source take;
        take.id = id;
        take.path = "Audio Files/Take " + std::to_string(id) + ".wav";
        take.length = id == 100 ? 20 * kBar : kBar;
        pool->sources.push_back(take);
    }
    s.sources = pool;
    s.next_id = 200;
    auto edit = std::make_shared<EditState>(*s.edit);
    const auto put = [&](int row, std::vector<Region> regions) {
        auto t = std::make_shared<TrackEdit>(*edit->tracks[row]);
        auto p = std::make_shared<Playlist>(*t->playlists[0]);
        p->regions = std::move(regions);
        t->playlists[0] = p;
        edit->tracks[row] = t;
    };
    put(0, {make_region(10, "A", kBar, 2 * kBar, kBar, 100)});
    put(1, {make_region(20, "C", kBar, kBar, 0, 101), make_region(21, "D", 2 * kBar, kBar, 0, 102)});
    s.edit = edit;
    return s;
}

const Playlist& playlist(const ModelDocument& d, int row) {
    return *active_playlist(d.snapshot().edit->tracks[row].get());
}

struct Rig {
    ModelDocument doc{rig()};
    EditController c{doc};
    double th = 0;
    std::string why;
    Rig() {
        c.set_viewport(1000, 200);
        th = c.view().track_height;
    }
    double x(Frames f) const { return c.view().x_of(f); }
    Id right = 0;  // the right half of A after split()
    bool split() {
        right = doc.reserve_id();
        return doc.submit(SplitRegion{doc.snapshot().edit->tracks[0]->active_playlist, 10,
                                      2 * kBar, right},
                          why);
    }
    bool range(Frames a, Frames b, int row) {
        const Tool was = c.tool();
        c.set_tool(Tool::Select);
        const double y = row * th + th / 2;
        const bool ok = c.press(x(a), y, why) && c.release(x(b), y, why);
        c.set_tool(was);
        return ok;
    }
};

int test_target() {
    Rig r;
    CHECK(r.split());
    FadeTarget t;
    CHECK(!r.c.fade_target(t, r.why) && r.why.find("select a time range") != std::string::npos);
    CHECK(r.range(2 * kBar - kBeat, 2 * kBar + kBeat, 0));
    CHECK(r.c.fade_target(t, r.why));
    CHECK(t.kind == FadeTarget::Kind::Crossfade && t.edge == 2 * kBar && t.length == 2 * kBeat &&
          t.align == Align::Centre && !t.existing);
    CHECK(r.range(2 * kBar - kBeat, 2 * kBar, 0) && r.c.fade_target(t, r.why) && t.align == Align::Pre);
    CHECK(r.range(2 * kBar, 2 * kBar + kBeat, 0) && r.c.fade_target(t, r.why) && t.align == Align::Post);
    CHECK(r.range(kBar, kBar + kBeat, 0) && r.c.fade_target(t, r.why));
    CHECK(t.kind == FadeTarget::Kind::FadeIn && t.length == kBeat && t.left == 10);
    CHECK(r.range(3 * kBar - kBeat, 3 * kBar, 0) && r.c.fade_target(t, r.why));
    CHECK(t.kind == FadeTarget::Kind::FadeOut && t.length == kBeat);
    // The middle of a clip is neither: refused by name, the dialog never opens.
    CHECK(r.range(kBar + kBeat, kBar + 2 * kBeat, 0));
    CHECK(!r.c.fade_target(t, r.why) && r.why.find("start") != std::string::npos);
    return 0;
}

int test_apply_and_remove() {
    Rig r;
    CHECK(r.split());
    CHECK(r.range(2 * kBar - kBeat, 2 * kBar + kBeat, 0));
    // The dialog's alignment and length win over the selection's.
    CHECK(r.c.apply_fades(FadeSettings{FadeShape::SCurve, kBeat, Align::Post}, r.why));
    CHECK(playlist(r.doc, 0).crossfades.size() == 1);
    {
        const Crossfade& x = playlist(r.doc, 0).crossfades[0];
        CHECK(x.align == Align::Post && x.length == kBeat && x.shape == FadeShape::SCurve);
        CHECK(r.c.selection().start == 2 * kBar && r.c.selection().end == 2 * kBar + kBeat);
    }
    // Asked again on the same cut it is changed, not doubled, and the dialog
    // opens on what is there.
    CHECK(r.c.apply_fades(FadeSettings{FadeShape::Linear, 2 * kBeat, Align::Centre}, r.why));
    CHECK(playlist(r.doc, 0).crossfades.size() == 1);
    CHECK(playlist(r.doc, 0).crossfades[0].align == Align::Centre &&
          playlist(r.doc, 0).crossfades[0].shape == FadeShape::Linear);
    FadeTarget t;
    CHECK(r.c.fade_target(t, r.why) && t.existing && t.shape == FadeShape::Linear);
    CHECK(r.c.remove_fades(r.why));
    CHECK(playlist(r.doc, 0).crossfades.empty());
    CHECK(!r.c.remove_fades(r.why) && r.why.find("no crossfade") != std::string::npos);
    CHECK(r.c.undo(r.why) && playlist(r.doc, 0).crossfades.size() == 1);

    // Fades: length and shape, and a new shape on a fade already there.
    CHECK(r.range(kBar, kBar + kBeat, 0));
    CHECK(r.c.apply_fades(FadeSettings{FadeShape::EqualPower, kBeat / 2, Align::Centre}, r.why));
    const Region* a = find_region(r.doc.snapshot(), 10);
    CHECK(a->fade_in.length == kBeat / 2 && a->fade_in.shape == FadeShape::EqualPower);
    CHECK(r.range(kBar, kBar + kBeat / 2, 0));
    CHECK(r.c.apply_fades(FadeSettings{FadeShape::SCurve, 0, Align::Centre}, r.why));
    a = find_region(r.doc.snapshot(), 10);
    CHECK(a->fade_in.length == kBeat / 2 && a->fade_in.shape == FadeShape::SCurve);
    CHECK(r.c.remove_fades(r.why));
    CHECK(find_region(r.doc.snapshot(), 10)->fade_in.length == 0);
    CHECK(!r.c.remove_fades(r.why) && r.why.find("no fade-in") != std::string::npos);
    return 0;
}

int test_smart_drag() {
    Rig r;
    CHECK(r.split());
    r.c.set_tool(Tool::Smart);
    const double lower = r.th * 0.8, upper = r.th * 0.1;
    // The lower half of the cut, either side of it; the top corner is still a fade.
    CHECK(r.c.hit(r.x(2 * kBar) + 3, lower).zone == HitZone::Crossfade);
    CHECK(r.c.hit(r.x(2 * kBar) - 3, lower).zone == HitZone::Crossfade);
    CHECK(r.c.hit(r.x(2 * kBar) - 3, upper).zone == HitZone::FadeOut);
    // A clip's own outer edge, with no neighbour, is still a trim.
    CHECK(r.c.hit(r.x(kBar) + 3, lower).zone == HitZone::TrimStart);
    // Dragging right of the cut makes a post crossfade of the length dragged.
    CHECK(r.c.press(r.x(2 * kBar), lower, r.why));
    r.c.move(r.x(2 * kBar + kBeat), lower);
    CHECK(r.c.drag().kind == Drag::Kind::Crossfade && r.c.drag().start == 2 * kBar &&
          r.c.drag().end == 2 * kBar + kBeat);
    CHECK(r.c.release(r.x(2 * kBar + kBeat), lower, r.why));
    CHECK(playlist(r.doc, 0).crossfades.size() == 1);
    {
        const Crossfade& x = playlist(r.doc, 0).crossfades[0];
        CHECK(x.align == Align::Post && x.length == kBeat && x.left == 10 && x.right == r.right);
    }
    // Left of it, a pre crossfade, replacing the one there.
    CHECK(r.c.press(r.x(2 * kBar), lower, r.why));
    r.c.move(r.x(2 * kBar - kBeat), lower);
    CHECK(r.c.release(r.x(2 * kBar - kBeat), lower, r.why));
    CHECK(playlist(r.doc, 0).crossfades.size() == 1 &&
          playlist(r.doc, 0).crossfades[0].align == Align::Pre);
    // A click on the crossfaded cut selects exactly it, so Delete removes it.
    CHECK(r.c.press(r.x(2 * kBar), lower, r.why) && r.c.release(r.x(2 * kBar), lower, r.why));
    CHECK(r.c.selection().start == 2 * kBar - kBeat && r.c.selection().end == 2 * kBar);
    CHECK(r.c.clear(r.why));
    CHECK(playlist(r.doc, 0).crossfades.empty());
    // A drag that fits no handle is refused, with the reason, and changes nothing.
    const uint64_t rev = r.doc.snapshot().revision;
    CHECK(r.c.press(r.x(2 * kBar), 1 * r.th + lower, r.why));
    r.c.move(r.x(2 * kBar + kBeat), 1 * r.th + lower);
    CHECK(!r.c.release(r.x(2 * kBar + kBeat), 1 * r.th + lower, r.why));
    CHECK(r.why.find("handle") != std::string::npos);
    CHECK(r.doc.snapshot().revision == rev);
    return 0;
}

int test_commands() {
    Rig r;
    CHECK(r.split());
    SyntheticPeakSource peaks(kRate, 120.0);
    SessionModel session(r.doc, peaks, true);
    CommandRegistry local;
    session.installCommands(local);
    QSignalSpy asked(&session, &SessionModel::fadesRequested);
    QSignalSpy held(&session, &SessionModel::heldNotice);
    CommandContext none;
    std::string why;

    CHECK(local.dispatch("edit.fades", none, why) == DispatchResult::Failed);
    CHECK(asked.isEmpty() && held.size() == 1);

    // The session's own controller is the one that holds the selection.
    EditController& c = session.controller();
    c.set_tool(Tool::Select);
    c.set_viewport(1000, 200);
    const double y = c.view().track_height / 2;
    CHECK(c.press(c.view().x_of(2 * kBar - kBeat), y, why) &&
          c.release(c.view().x_of(2 * kBar + kBeat), y, why));
    CHECK(local.dispatch("edit.fades", none, why) == DispatchResult::Ok);
    CHECK(asked.size() == 1);
    CHECK(asked.at(0).at(0).toString() == "crossfade" && asked.at(0).at(1).toString() == "equal_power");
    CHECK(asked.at(0).at(2).toDouble() == 1000.0 && asked.at(0).at(3).toString() == "centre" &&
          !asked.at(0).at(4).toBool());

    CommandContext arg;
    arg.argument = "bogus 10 pre";
    CHECK(local.dispatch("edit.fades", arg, why) == DispatchResult::Failed);
    arg.argument = "s_curve 500 pre";
    CHECK(local.dispatch("edit.fades", arg, why) == DispatchResult::Ok);
    const Crossfade& x = playlist(r.doc, 0).crossfades[0];
    CHECK(x.align == Align::Pre && x.length == kRate / 2 && x.shape == FadeShape::SCurve);
    CHECK(local.dispatch("edit.fades_remove", none, why) == DispatchResult::Ok);
    CHECK(playlist(r.doc, 0).crossfades.empty());
    held.clear();
    CHECK(local.dispatch("edit.fades_remove", none, why) == DispatchResult::Failed);
    CHECK(held.size() == 1 && held.at(0).at(0).toString().contains("no crossfade"));
    CHECK(session.fadeGain("linear", 0.25) == 0.25);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    int failed = 0;
    failed += test_target();
    failed += test_apply_and_remove();
    failed += test_smart_drag();
    failed += test_commands();
    if (failed == 0) std::printf("ui_fade_tool: ok\n");
    return failed == 0 ? 0 : 1;
}
