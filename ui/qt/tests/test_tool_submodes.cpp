// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Trim and Grabber sub-modes (ADR-0376): the seven commands, the same
// tool key pressed again stepping the mode (and a click never doing it),
// persistence with a missing key loading as the first value, Trim Standard
// unchanged, Stretch sending the expected audio.elastic and refusing outside
// its limits, Loop laying and taking away repeats, Separation cutting a
// range out of a clip and Object moving several clips as one undo step.
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFile>
#include <QTemporaryDir>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "key_router.h"
#include "peak_source.h"
#include "qt_keys.h"
#include "session_model.h"
#include "sonora/api/elastic.h"
#include "sonora/keymap.h"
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
// 1200 frames a pixel: the region [kBar, 3 * kBar) is x 80..240.
constexpr double kFpp = 1200.0;

Region make_region(Id id, Frames at, Frames length) {
    Region r;
    r.id = id;
    r.name = "R";
    r.position = at;
    r.length = length;
    r.channels.push_back({100, 0});
    return r;
}

// Tracks 0..2 each hold one clip [kBar, 3 * kBar) (ids 10, 20, 30).
Snapshot rig_session() {
    Snapshot s = make_empty_session(4, kRate);
    auto pool = std::make_shared<SourcePool>();
    Source mono;
    mono.id = 100;
    mono.path = "Audio Files/Mono.wav";
    mono.length = 40 * kBar;
    pool->sources = {mono};
    s.sources = pool;
    s.next_id = 2000;
    auto edit = std::make_shared<EditState>(*s.edit);
    for (int row = 0; row < 3; ++row) {
        auto t = std::make_shared<TrackEdit>(*edit->tracks[static_cast<std::size_t>(row)]);
        auto p = std::make_shared<Playlist>(*t->playlists[0]);
        p->regions = {make_region(10 * (row + 1), kBar, 2 * kBar)};
        t->playlists[0] = p;
        edit->tracks[static_cast<std::size_t>(row)] = t;
    }
    s.edit = edit;
    return s;
}

KeyChord chord(const std::string& spec) {
    KeyChord c;
    std::string why;
    KeyMap::parse_chord(spec, c, why);
    return c;
}

struct Rig {
    ModelDocument doc{rig_session()};
    SyntheticPeakSource peaks{kRate, 120.0};
    SessionModel session{doc, peaks, true};
    EditController& c = session.controller();
    std::string why;
    std::vector<std::pair<std::string, std::string>> sent;
    std::vector<std::string> caps{api::kCapabilityElastic};
    QStringList held;

    Rig() {
        c.set_viewport(1000, 700);
        c.set_mode(EditMode::Slip);
        c.set_stretch_link(
            [this](const std::string& cmd, const std::string& arg) { sent.push_back({cmd, arg}); },
            [this]() { return &caps; });
        QObject::connect(&session, &SessionModel::heldNotice, &session,
                         [this](const QString& t) { held << t; });
    }
    std::size_t depth() const { return doc.history().undo_depth(); }
    const Playlist& playlist(int row) const {
        return *active_playlist(doc.snapshot().edit->tracks[static_cast<std::size_t>(row)].get());
    }
    double y(int row) const { return c.view().y_of_track(row) + c.view().track_height * 0.75; }
    double x(Frames f) const { return c.view().x_of(f); }
    bool drag(double from_x, double to_x, int row = 0) {
        if (!c.press(from_x, y(row), why)) return false;
        c.move(to_x, y(row));
        return c.release(to_x, y(row), why);
    }
};

struct Router {
    KeyMap map;
    KeyRouter router;
    explicit Router(SessionModel& session)
        : map(load()),
          router(map, {}, [](const std::string&, const CommandContext&) { return 0; }) {
        session.installCommands(router.local());
        router.prepare(qt_device_chords(true));
    }
    static KeyMap load() {
        KeyMap m;
        std::string err;
        if (!KeyMap::load_file(std::string(SONORA_KEYMAP_DIR) + "/protools.json", m, err)) {
            std::fprintf(stderr, "protools.json: %s\n", err.c_str());
        }
        return m;
    }
    bool ok(const char* command) {
        const RouteResult r = router.invoke(command, CommandContext{});
        return r.kind == RouteResult::Kind::Local && r.result == DispatchResult::Ok;
    }
    bool key(const char* spec) {
        const RouteResult r = router.route(chord(spec));
        return r.kind == RouteResult::Kind::Local && r.result == DispatchResult::Ok;
    }
};

int test_the_seven_commands_set_the_modes() {
    Rig r;
    Router k(r.session);
    CHECK(r.session.trimMode() == "Standard" && r.session.grabMode() == "Time");
    CHECK(k.ok("tool.trim.tce"));
    CHECK(r.c.tool() == Tool::Trim && r.c.trim_mode() == TrimMode::Tce);
    CHECK(r.session.trimMode() == "Stretch");
    CHECK(k.ok("tool.trim.loop") && r.c.trim_mode() == TrimMode::Loop);
    CHECK(k.ok("tool.trim.standard") && r.c.trim_mode() == TrimMode::Standard);
    CHECK(k.ok("tool.grab.separation"));
    CHECK(r.c.tool() == Tool::Grab && r.c.grab_mode() == GrabMode::Separation);
    CHECK(r.session.grabMode() == "Separate");
    CHECK(k.ok("tool.grab.object") && r.c.grab_mode() == GrabMode::Object);
    CHECK(k.ok("tool.grab.time") && r.c.grab_mode() == GrabMode::Time);
    // Choosing a sub-mode never touches the other tool's.
    CHECK(k.ok("tool.trim.loop") && k.ok("tool.grab.object"));
    CHECK(r.c.trim_mode() == TrimMode::Loop && r.c.grab_mode() == GrabMode::Object);
    return 0;
}

int test_mode_next_cycles_and_refuses_other_tools() {
    Rig r;
    Router k(r.session);
    CHECK(k.ok("tool.trim") && k.ok("tool.mode.next"));
    CHECK(r.c.trim_mode() == TrimMode::Tce);
    CHECK(k.ok("tool.mode.next") && r.c.trim_mode() == TrimMode::Loop);
    CHECK(k.ok("tool.mode.next") && r.c.trim_mode() == TrimMode::Standard);
    CHECK(k.ok("tool.grab") && k.ok("tool.mode.next") && r.c.grab_mode() == GrabMode::Separation);
    // A tool with no sub-modes refuses, and the refusal is held.
    CHECK(k.ok("tool.smart"));
    CHECK(!k.ok("tool.mode.next"));
    CHECK(r.held.size() == 1 && r.held[0].contains("no sub-modes"));
    CHECK(r.c.trim_mode() == TrimMode::Standard && r.c.grab_mode() == GrabMode::Separation);
    return 0;
}

int test_tool_key_again_steps_the_mode_and_a_click_does_not() {
    Rig r;
    Router k(r.session);
    CHECK(k.key("f6"));
    CHECK(r.c.tool() == Tool::Trim && r.c.trim_mode() == TrimMode::Standard);
    CHECK(k.key("f6") && r.c.trim_mode() == TrimMode::Tce);
    CHECK(k.key("f6") && r.c.trim_mode() == TrimMode::Loop);
    CHECK(k.key("f6") && r.c.trim_mode() == TrimMode::Standard);
    // Another tool in between: the first press only picks the tool back.
    CHECK(k.key("f7") && r.c.tool() == Tool::Select);
    CHECK(k.key("f6") && r.c.tool() == Tool::Trim && r.c.trim_mode() == TrimMode::Standard);
    // The toolbar button's click is the command with no key: it never steps.
    CHECK(k.ok("tool.trim") && r.c.trim_mode() == TrimMode::Standard);
    CHECK(k.key("ctrl+2") && r.c.trim_mode() == TrimMode::Tce);   // the other chord too
    CHECK(k.key("f8") && r.c.tool() == Tool::Grab && r.c.grab_mode() == GrabMode::Time);
    CHECK(k.key("f8") && r.c.grab_mode() == GrabMode::Separation);
    CHECK(k.key("f8") && r.c.grab_mode() == GrabMode::Object);
    CHECK(k.key("f8") && r.c.grab_mode() == GrabMode::Time);
    // Escape's cycle of the main tools is unchanged: Smart, Trim, Selector, Grabber, Pencil.
    CHECK(k.ok("tool.smart"));
    for (Tool t : {Tool::Trim, Tool::Select, Tool::Grab, Tool::Pencil, Tool::Smart}) {
        CHECK(k.key("escape") && r.c.tool() == t);
    }
    return 0;
}

int test_modes_persist_and_a_missing_key_is_the_first_value() {
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const QString file = dir.filePath(QStringLiteral("preferences.json"));
    {
        Rig r;
        r.session.setPreferencesFile(file);
        Router k(r.session);
        CHECK(k.ok("tool.trim.loop") && k.ok("tool.grab.separation"));
        CHECK(k.key("f8") && r.c.grab_mode() == GrabMode::Object);   // a key's step is kept too
    }
    {
        QFile f(file);
        CHECK(f.open(QIODevice::ReadOnly));
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        CHECK(o.value(QStringLiteral("trim_mode")).toString() == QStringLiteral("Loop"));
        CHECK(o.value(QStringLiteral("grab_mode")).toString() == QStringLiteral("Object"));
    }
    {
        Rig again;
        again.session.setPreferencesFile(file);
        CHECK(again.c.trim_mode() == TrimMode::Loop && again.c.grab_mode() == GrabMode::Object);
        CHECK(again.session.trimMode() == "Loop");
    }
    // A file from before the sub-modes: both open on their first value.
    {
        QFile f(file);
        CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("{\"version\": 5, \"grid\": \"1/8\"}");
    }
    {
        Rig old;
        old.session.setPreferencesFile(file);
        CHECK(old.session.prefRefusal().isEmpty());
        CHECK(old.c.trim_mode() == TrimMode::Standard && old.c.grab_mode() == GrabMode::Time);
    }
    // A name it does not know is refused loudly, not read as another mode.
    {
        QFile f(file);
        CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("{\"version\": 6, \"trim_mode\": \"Warp\"}");
    }
    {
        Rig bad;
        bad.session.setPreferencesFile(file);
        CHECK(bad.session.prefRefusal().contains(QStringLiteral("unknown trim_mode")));
        CHECK(bad.c.trim_mode() == TrimMode::Standard);
    }
    return 0;
}

int test_trim_standard_is_unchanged() {
    Rig r;
    r.c.set_tool(Tool::Trim);
    CHECK(r.c.trim_mode() == TrimMode::Standard);
    const double end = r.x(3 * kBar);
    CHECK(r.drag(end - 6, end - 6 + 20));
    CHECK(r.depth() == 1 && r.c.drag().kind == Drag::Kind::None);
    const Region& g = r.playlist(0).regions.at(0);
    CHECK(g.position == kBar && g.length > 2 * kBar + 20000 && g.length < 2 * kBar + 28000);
    CHECK(r.sent.empty());
    return 0;
}

// The ratio an audio.elastic argument carries.
double sent_ratio(const std::string& argument) {
    api::ElasticRequest req;
    std::string why;
    if (!api::parse_elastic_request(argument, req, why)) return -1.0;
    return req.ratio;
}

int test_stretch_sends_the_ratio_and_refuses_outside_the_limits() {
    Rig r;
    r.c.set_tool(Tool::Trim);
    r.c.set_trim_mode(TrimMode::Tce);
    const double end = r.x(3 * kBar);
    const double len = r.x(3 * kBar) - r.x(kBar);
    // Twice as long: the end dragged one length to the right.
    CHECK(r.drag(end - 6, end - 6 + len));
    CHECK(r.sent.size() == 1 && r.sent[0].first == "audio.elastic");
    const double two = sent_ratio(r.sent[0].second);
    CHECK(two > 1.99 && two < 2.01);
    CHECK(r.c.selection().region == 10);          // the elastic command acts on the selection
    CHECK(r.depth() == 0);                        // the engine renders it; nothing is cut here
    // Half as long.
    r.sent.clear();
    CHECK(r.drag(end - 6, end - 6 - len / 2));
    const double half = sent_ratio(r.sent.at(0).second);
    CHECK(half > 0.49 && half < 0.51);
    // Past the elastic limit (4x): refused with the reason, nothing sent.
    r.sent.clear();
    CHECK(!r.drag(end - 6, end - 6 + 4 * len));
    CHECK(r.sent.empty() && r.why.find("outside") != std::string::npos);
    // The left half has no meaning for a stretch: refused when pressed.
    r.why.clear();
    CHECK(!r.c.press(r.x(kBar) + 6, r.y(0), r.why));
    CHECK(r.why.find("right half") != std::string::npos && r.c.drag().kind == Drag::Kind::None);
    return 0;
}

int test_stretch_without_the_engine_link_refuses() {
    Rig r;
    r.c.set_tool(Tool::Trim);
    r.c.set_trim_mode(TrimMode::Tce);
    const double end = r.x(3 * kBar);
    r.caps.clear();   // an engine built without the stretcher
    CHECK(!r.drag(end - 6, end + 60));
    CHECK(r.sent.empty() && r.why.find("not available") != std::string::npos);
    r.c.set_stretch_link(nullptr, nullptr);
    r.why.clear();
    CHECK(!r.drag(end - 6, end + 60));
    CHECK(r.why.find("engine link") != std::string::npos);
    return 0;
}

int test_loop_lays_and_takes_away_repeats_in_one_undo_each() {
    Rig r;
    r.c.set_tool(Tool::Trim);
    r.c.set_trim_mode(TrimMode::Loop);
    const double end = r.x(3 * kBar);
    const double len = r.x(3 * kBar) - r.x(kBar);
    // The end dragged past itself by about two lengths: two repeats.
    CHECK(r.drag(end - 6, end - 6 + 2.0 * len));
    CHECK(r.depth() == 1 && r.playlist(0).regions.size() == 3);
    // Pressed on the repeat and dragged back inside the first clip: unlooped.
    const double inside = r.x(2 * kBar);
    CHECK(r.drag(r.x(5 * kBar) - 6, inside));
    CHECK(r.depth() == 2 && r.playlist(0).regions.size() == 1);
    CHECK(r.playlist(0).regions[0].clip_group == 0);
    // A drag that stays inside an unlooped clip changes nothing.
    CHECK(r.drag(end - 6, end - 20));
    CHECK(r.depth() == 2);
    CHECK(r.c.undo(r.why) && r.playlist(0).regions.size() == 3);
    return 0;
}

int test_separation_cuts_the_dragged_range_out_in_one_undo() {
    Rig r;
    r.c.set_tool(Tool::Grab);
    r.c.set_grab_mode(GrabMode::Separation);
    const double a = r.x(kBar) + 40, b = r.x(kBar) + 100;
    CHECK(r.drag(a, b));
    CHECK(r.depth() == 1);
    std::vector<Region> rs = r.playlist(0).regions;
    std::sort(rs.begin(), rs.end(),
              [](const Region& a, const Region& b) { return a.position < b.position; });
    CHECK(rs.size() == 3);
    CHECK(rs[0].position == kBar && rs[2].end() == 3 * kBar);
    CHECK(rs[0].end() == rs[1].position && rs[1].end() == rs[2].position);
    CHECK(std::abs(rs[1].length - 60 * static_cast<Frames>(kFpp)) < 2 * static_cast<Frames>(kFpp));
    // The cut-out piece is what is selected, ready for the Time grabber.
    CHECK(r.c.selection().region == rs[1].id);
    CHECK(r.c.undo(r.why) && r.playlist(0).regions.size() == 1);
    // A range over the whole clip has nothing to separate: refused, nothing cut.
    CHECK(!r.drag(r.x(kBar), r.x(3 * kBar) + 50));
    CHECK(r.why.find("whole clip") != std::string::npos);
    CHECK(r.playlist(0).regions.size() == 1 && r.depth() == 0);
    return 0;
}

int test_object_moves_the_picked_clips_together_in_one_undo() {
    Rig r;
    r.c.set_tool(Tool::Grab);
    r.c.set_grab_mode(GrabMode::Object);
    const double px = r.x(2 * kBar);
    // A plain click picks one; Shift adds another on a different track.
    CHECK(r.drag(px, px, 0));
    CHECK(r.c.selection().objects == std::vector<Id>{10});
    r.c.set_drag_keys(false, true);
    CHECK(r.drag(px, px + 40, 1));
    r.c.set_drag_keys(false, false);
    CHECK(r.depth() == 1);
    CHECK(r.playlist(0).regions[0].position == kBar + 40 * static_cast<Frames>(kFpp));
    CHECK(r.playlist(1).regions[0].position == kBar + 40 * static_cast<Frames>(kFpp));
    CHECK(r.playlist(2).regions[0].position == kBar);   // not picked: stays
    CHECK(r.c.undo(r.why));
    CHECK(r.playlist(0).regions[0].position == kBar && r.playlist(1).regions[0].position == kBar);
    // A Shift-click on a picked clip takes it out of the set.
    r.c.set_drag_keys(false, true);
    CHECK(r.drag(px, px, 0));
    r.c.set_drag_keys(false, false);
    CHECK(r.c.selection().objects == std::vector<Id>{20});
    // A click on a clip outside the set picks that one alone.
    CHECK(r.drag(px, px, 2));
    CHECK(r.c.selection().objects == std::vector<Id>{30});
    // Another tool forgets the set.
    r.c.set_tool(Tool::Smart);
    CHECK(r.c.press(px, r.y(0), r.why));
    CHECK(r.c.selection().objects.empty());
    return 0;
}

int test_object_refuses_in_shuffle_and_stops_at_the_session_start() {
    Rig r;
    r.c.set_tool(Tool::Grab);
    r.c.set_grab_mode(GrabMode::Object);
    r.c.set_mode(EditMode::Shuffle);
    CHECK(!r.c.press(r.x(2 * kBar), r.y(0), r.why));
    CHECK(r.why.find("Slip and Grid") != std::string::npos && r.depth() == 0);
    r.c.set_mode(EditMode::Slip);
    // Dragged far left, the set stops at the session start; nothing is refused.
    CHECK(r.drag(r.x(2 * kBar), r.x(2 * kBar) - 500, 0));
    CHECK(r.playlist(0).regions[0].position == 0);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (test_the_seven_commands_set_the_modes() != 0) return 1;
    if (test_mode_next_cycles_and_refuses_other_tools() != 0) return 1;
    if (test_tool_key_again_steps_the_mode_and_a_click_does_not() != 0) return 1;
    if (test_modes_persist_and_a_missing_key_is_the_first_value() != 0) return 1;
    if (test_trim_standard_is_unchanged() != 0) return 1;
    if (test_stretch_sends_the_ratio_and_refuses_outside_the_limits() != 0) return 1;
    if (test_stretch_without_the_engine_link_refuses() != 0) return 1;
    if (test_loop_lays_and_takes_away_repeats_in_one_undo_each() != 0) return 1;
    if (test_separation_cuts_the_dragged_range_out_in_one_undo() != 0) return 1;
    if (test_object_moves_the_picked_clips_together_in_one_undo() != 0) return 1;
    if (test_object_refuses_in_shuffle_and_stops_at_the_session_start() != 0) return 1;
    std::printf("test_tool_submodes: ok\n");
    return 0;
}
