// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Trim and Grabber sub-modes (ADR-0376): the seven commands, the same
// tool key pressed again stepping the mode (and a click never doing it),
// persistence with a missing key loading as the first value, Trim Standard
// unchanged, Stretch sending the expected audio.elastic and refusing outside
// its limits and Loop laying and taking away repeats. The Grabber's drags are
// in test_tool_grab_modes.cpp.
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include "key_router.h"
#include "qt_keys.h"
#include "sonora/keymap.h"
#include "tool_submodes_rig.h"

namespace {

KeyChord chord(const std::string& spec) {
    KeyChord c;
    std::string why;
    KeyMap::parse_chord(spec, c, why);
    return c;
}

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

int test_loop_adds_by_dragging_out_and_removes_only_from_the_end() {
    Rig r;
    r.c.set_tool(Tool::Trim);
    r.c.set_trim_mode(TrimMode::Loop);
    const double end = r.x(3 * kBar);
    const double len = r.x(3 * kBar) - r.x(kBar);
    // Dragged out about two lengths: two repeats.
    CHECK(r.drag(end - 6, end - 6 + 2.0 * len));
    CHECK(r.depth() == 1 && r.playlist(0).regions.size() == 3);
    // A nudge either way on a looped clip, and a long drag back from anywhere
    // but the loop's end, change nothing.
    CHECK(r.drag(r.x(2 * kBar), r.x(2 * kBar) + 4));
    CHECK(r.drag(r.x(2 * kBar), r.x(2 * kBar) - 4));
    CHECK(r.drag(r.x(2 * kBar), r.x(2 * kBar) - 70));
    CHECK(r.drag(r.x(5 * kBar) - 6, r.x(kBar)));
    CHECK(r.drag(r.x(7 * kBar) - 6, r.x(7 * kBar) - 10));
    CHECK(r.depth() == 1 && r.playlist(0).regions.size() == 3);
    // Held by its end, one length back takes one repeat.
    CHECK(r.drag(r.x(7 * kBar) - 6, r.x(7 * kBar) - 6 - len));
    CHECK(r.depth() == 2 && r.playlist(0).regions.size() == 2);
    // And the last one: unlooped.
    CHECK(r.drag(r.x(5 * kBar) - 6, r.x(5 * kBar) - 6 - len));
    CHECK(r.depth() == 3 && r.playlist(0).regions.size() == 1);
    CHECK(r.playlist(0).regions[0].clip_group == 0);
    // Out again from a looped clip adds to what is there.
    CHECK(r.c.undo(r.why) && r.playlist(0).regions.size() == 2);
    CHECK(r.drag(r.x(2 * kBar), r.x(2 * kBar) + len));
    CHECK(r.playlist(0).regions.size() == 3);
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
    if (test_loop_adds_by_dragging_out_and_removes_only_from_the_end() != 0) return 1;
    std::printf("test_tool_submodes: ok\n");
    return 0;
}
