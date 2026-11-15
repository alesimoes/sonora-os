// SPDX-License-Identifier: GPL-3.0-or-later
//
// Plug-in editors on the wire (ADR-0088, amendment of 2026-11-15; protocol
// 73): the commands and the PluginEditor event round-trip through the codec,
// what this version cannot show is refused by the decoder, and FakeEngine
// keeps the engine's rules (one editor per insert, a failure's reason, a
// host stop, an insert removed and a session opened closing what they held,
// the standing states replayed to a client that attaches later).
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/api/fake_engine.h"
#include "sonora/api/plugin_editor.h"
#include "sonora/api/wire.h"
#include "sonora/command.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/operations.h"

using namespace sonora::api;
using sonora::DispatchResult;
using sonora::api::testing::FakeEngine;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

bool mentions(const std::string& text, const char* what) { return text.find(what) != std::string::npos; }

void commands_round_trip() {
    // Editors arrived in 73; test_wire.cpp pins the current number.
    CHECK(kProtocolVersion >= 73);
    for (const char* id : {kCommandOpenPluginEditor, kCommandClosePluginEditor}) {
        const sonora::CommandSpec* spec = sonora::find_command(id);
        CHECK(spec != nullptr && spec->takes_argument && sonora::is_engine_command(id));
    }
    OpenPluginEditor open;
    open.at = {3, 7};
    std::string bytes, error;
    wire::encode(to_request(open), bytes);
    CommandRequest back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.command == kCommandOpenPluginEditor);
    PluginEditorAddress at;
    std::string why;
    CHECK(parse_plugin_editor_address(back.target, back.argument, at, why));
    CHECK(at.track == 3 && at.slot == 7);
    ClosePluginEditor close;
    close.at = {0, 9};
    const CommandRequest c = to_request(close);
    CHECK(c.command == kCommandClosePluginEditor);
    CHECK(parse_plugin_editor_address(c.target, c.argument, at, why) && at.track == 0 && at.slot == 9);
}

void addresses_refused() {
    PluginEditorAddress at;
    std::string why;
    CHECK(!parse_plugin_editor_address(-1, "0", at, why) && mentions(why, "track"));
    for (const char* bad : {"", "10", "a", "-1", "01", " 1"}) {
        why.clear();
        CHECK(!parse_plugin_editor_address(2, bad, at, why) && !why.empty());
    }
    // The catalog's older argument named a parent window: refused, not ignored.
    why.clear();
    CHECK(!parse_plugin_editor_address(2, "1 0x3a00007", at, why) && mentions(why, "own window"));
}

void event_round_trip() {
    CHECK(static_cast<uint32_t>(EventKind::PluginEditor) == 11);
    PluginEditorState s;
    s.at = {4, 2};
    s.insert = 77;
    s.state = PluginEditorStatus::Failed;
    s.reason = "no display to open a plugin editor on (DISPLAY is not set)";
    std::string bytes, error, why;
    wire::encode(to_event(s), bytes);
    EngineEvent e;
    CHECK(wire::decode(bytes, e, error));
    PluginEditorState back;
    CHECK(from_event(e, back, why));
    CHECK(back.at.track == 4 && back.at.slot == 2 && back.insert == 77 &&
          back.state == PluginEditorStatus::Failed && back.reason == s.reason);
    // A Closed the engine caused says why; one the operator made does not.
    s.state = PluginEditorStatus::Closed;
    s.reason = "its plug-in host stopped";
    wire::encode(to_event(s), bytes);
    CHECK(wire::decode(bytes, e, error) && from_event(e, back, why) && back.reason == s.reason);
}

void events_refused() {
    PluginEditorState good;
    good.at = {1, 1};
    good.insert = 5;
    good.state = PluginEditorStatus::Open;
    const auto refused = [](EngineEvent e, const char* what) {
        std::string bytes, error;
        wire::encode(e, bytes);
        EngineEvent back;
        return !wire::decode(bytes, back, error) && mentions(error, what);
    };
    EngineEvent e = to_event(good);
    e.flags = kLastPluginEditorStatus + 1;
    CHECK(refused(e, "state"));
    e = to_event(good);
    e.track = -1;
    CHECK(refused(e, "track"));
    e = to_event(good);
    e.frame = kInsertSlots;
    CHECK(refused(e, "slot"));
    e = to_event(good);
    e.insert = 0;
    CHECK(refused(e, "insert"));
    e = to_event(good);
    e.text = "raised";
    CHECK(refused(e, "reason"));
    PluginEditorState out;
    std::string why;
    EngineEvent other;
    other.kind = EventKind::Notice;
    CHECK(!from_event(other, out, why));
}

// The fake, through its own wire, as an interface meets it.
struct Rig {
    FakeEngine e{config()};
    Inbox in;
    std::string error;

    static FakeEngine::Config config() {
        FakeEngine::Config c;
        c.tracks = 2;
        return c;
    }

    Rig() { CHECK(e.connect(error)); }

    CommandReply run(const char* id, int32_t target, const char* arg) {
        CommandRequest r;
        r.command = id;
        r.target = target;
        r.argument = arg;
        const uint64_t seq = e.send(r);
        in.clear();
        e.poll(in);
        for (const CommandReply& c : in.replies)
            if (c.seq == seq) return c;
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply"};
    }

    uint64_t add_insert(std::size_t track, uint8_t slot) {
        const PluginInfo& gain = catalog_gain();
        sonora::model::AddInsert add;
        add.track = e.document().edit->tracks[track]->id;
        add.insert = e.document().next_id;
        add.slot = slot;
        add.plugin = {static_cast<sonora::model::PluginFormat>(gain.format), gain.id, gain.name, gain.version};
        ModelRequest m;
        m.action = ModelAction::Apply;
        CHECK(sonora::model::encode_operation(add, m.op, error));
        e.submit(m);
        in.clear();
        e.poll(in);
        return add.insert;
    }

    static const PluginInfo& catalog_gain() {
        static const std::vector<PluginInfo> plugins = testing::fake_catalog();
        return plugins[0];
    }

    std::vector<PluginEditorState> states() const {
        std::vector<PluginEditorState> out;
        for (const EngineEvent& ev : in.events) {
            PluginEditorState s;
            std::string why;
            if (ev.kind == EventKind::PluginEditor && from_event(ev, s, why)) out.push_back(s);
        }
        return out;
    }
};

void fake_opens_once_and_raises() {
    Rig r;
    CHECK(r.run(kCommandOpenPluginEditor, 0, "0").result == DispatchResult::Failed);   // empty slot
    const uint64_t gain = r.add_insert(0, 0);
    CHECK(r.run(kCommandOpenPluginEditor, 0, "0").result == DispatchResult::Ok);
    std::vector<PluginEditorState> s = r.states();
    CHECK(s.size() == 1 && s[0].insert == gain && s[0].state == PluginEditorStatus::Open);
    CHECK(r.run(kCommandOpenPluginEditor, 0, "0").result == DispatchResult::Ok);
    CHECK(r.states().empty() && r.e.editor_raises() == 1);
    // A client attaching now is sent the editor that stands.
    CHECK(r.e.connect(r.error));
    r.in.clear();
    r.e.poll(r.in);
    s = r.states();
    CHECK(s.size() == 1 && s[0].state == PluginEditorStatus::Open);
    CHECK(r.run(kCommandClosePluginEditor, 0, "0").result == DispatchResult::Ok);
    s = r.states();
    CHECK(s.size() == 1 && s[0].state == PluginEditorStatus::Closed && s[0].reason.empty());
    // Closing what is closed is ignored.
    CHECK(r.run(kCommandClosePluginEditor, 0, "0").result == DispatchResult::Ok && r.states().empty());
}

void fake_failure_and_host_stop() {
    Rig r;
    const uint64_t gain = r.add_insert(1, 3);
    r.e.script_editor_open_failure(gain, "LV2 plug-in UIs are not opened by this host");
    CHECK(r.run(kCommandOpenPluginEditor, 1, "3").result == DispatchResult::Ok);
    std::vector<PluginEditorState> s = r.states();
    CHECK(s.size() == 1 && s[0].state == PluginEditorStatus::Failed && mentions(s[0].reason, "LV2"));
    // Failed is not sticky: the next open tries again.
    CHECK(r.run(kCommandOpenPluginEditor, 1, "3").result == DispatchResult::Ok);
    s = r.states();
    CHECK(s.size() == 1 && s[0].state == PluginEditorStatus::Open);
    r.e.script_editor_host_stopped(1, "its plug-in host stopped");
    r.in.clear();
    r.e.poll(r.in);
    s = r.states();
    CHECK(s.size() == 1 && s[0].state == PluginEditorStatus::Closed && mentions(s[0].reason, "host"));
}

void fake_removal_closes() {
    Rig r;
    const uint64_t gain = r.add_insert(0, 1);
    r.e.hold_editor_open(gain);
    CHECK(r.run(kCommandOpenPluginEditor, 0, "1").result == DispatchResult::Ok);
    CHECK(r.e.editor_status(gain) == PluginEditorStatus::Opening);
    sonora::model::RemoveInsert rm;
    rm.insert = gain;
    ModelRequest m;
    m.action = ModelAction::Apply;
    CHECK(sonora::model::encode_operation(rm, m.op, r.error));
    r.e.submit(m);
    r.in.clear();
    r.e.poll(r.in);
    const std::vector<PluginEditorState> s = r.states();
    CHECK(s.size() == 1 && s[0].state == PluginEditorStatus::Closed && mentions(s[0].reason, "left the chain"));
    CHECK(r.e.editor_status(gain) == PluginEditorStatus::Closed);
}

}  // namespace

int main() {
    commands_round_trip();
    addresses_refused();
    event_round_trip();
    events_refused();
    fake_opens_once_and_raises();
    fake_failure_and_host_stop();
    fake_removal_closes();
    if (failures == 0) std::printf("api_plugin_editor: all passed\n");
    return failures == 0 ? 0 : 1;
}
