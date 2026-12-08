// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeEngine against the control API's conformance suite, the same suite
// engine/control runs on InProcessEngine, plus what only a fake can be
// asked to do: be deterministic, script an event, die on cue.
#include "sonora/api/fake_engine.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "sonora/api/conformance.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/replication.h"
#include "sonora/model/session_file.h"

using namespace sonora::api;
using sonora::DispatchResult;
using sonora::api::testing::FakeEngine;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

class FakeRig final : public conformance::Rig {
public:
    const char* name() const override { return "FakeEngine"; }
    std::unique_ptr<EngineControl> make(uint32_t protocol, uint32_t layout) override {
        FakeEngine::Config cfg;
        cfg.tracks = 4;
        cfg.protocol_version = protocol;
        cfg.state_layout_version = layout;
        cfg.clock = [this]() { return now_; };
        cfg.latency_cable = {2, 4, 287};
        return std::make_unique<FakeEngine>(cfg);
    }
    bool latency_cable(uint32_t& output, uint32_t& input, uint32_t& frames) const override {
        output = 2;
        input = 4;
        frames = 287;
        return true;
    }
    uint64_t now_ns() override { return now_; }
    void wait_ns(uint64_t ns) override { now_ += ns; }
    void kill(EngineControl& e) override { static_cast<FakeEngine&>(e).die(); }
    bool has_signal() const override { return true; }
    bool set_takes_fail(EngineControl& e, bool fail) override {
        static_cast<FakeEngine&>(e).script_take_failure(fail);
        return true;
    }
    bool hold_takes_closing(EngineControl& e, bool hold) override {
        static_cast<FakeEngine&>(e).hold_takes_closing(hold);
        return true;
    }
    bool hold_record_start(EngineControl& e, bool hold) override {
        static_cast<FakeEngine&>(e).hold_record_start(hold);
        return true;
    }
    bool set_inputs_present(EngineControl& e, bool present) override {
        static_cast<FakeEngine&>(e).script_inputs(present, "the USB interface was unplugged");
        return true;
    }
    bool edit_in_plugin_editor(EngineControl& e, uint64_t insert, const std::string& key,
                               float value, bool close) override {
        auto& fake = static_cast<FakeEngine&>(e);
        fake.script_editor_change(insert, key, value);
        if (close) {
            fake.script_editor_closed(insert);
        } else {
            fake.script_editor_gesture_end(insert);
        }
        return true;
    }
    bool set_plugin_state(EngineControl& e, uint64_t insert, const std::string& sha256,
                          uint64_t bytes) override {
        static_cast<FakeEngine&>(e).script_plugin_state(insert, sha256, bytes);
        return true;
    }
    bool leave_orphan_take(EngineControl& e, const std::string& name, const std::string& session,
                           const std::string& session_id, int take, uint64_t track_id,
                           uint64_t position, uint64_t frames) override {
        FakeEngine::RecoveredTake r;
        r.path = "Audio Files/" + name;
        r.session = session;
        r.session_id = session_id;
        r.take = take;
        r.track_id = track_id;
        r.position = position;
        r.frames = frames;
        static_cast<FakeEngine&>(e).script_recovered_take(r);
        return true;
    }
    int take_files_in(EngineControl& e, const std::string& folder, int take) override {
        // One file per take: the fake records track 1 only, in its mind.
        return static_cast<FakeEngine&>(e).take_folder(take) == folder ? 1 : 0;
    }

private:
    uint64_t now_ = 5'000'000'000;
};

void deterministic() {
    uint64_t now = 1'000'000'000;
    FakeEngine::Config cfg;
    cfg.clock = [&now]() { return now; };
    FakeEngine e(cfg);
    std::string error;
    CHECK(e.connect(error));
    CHECK(e.hello().track_count == 18);
    // Channel 10 (index 9) goes over full scale in the first 50 ms of every
    // 7 s. A reader that sampled only its tick's end would miss it; the
    // peak is the maximum over the interval.
    Inbox in;
    now += 30'000'000;
    e.publish();
    now += 40'000'000;
    e.poll(in);
    CHECK(FakeEngine::level_at(9, 0.07) < 1.0f);
    CHECK(e.state().take_peak(9) >= 1.0f);
    now += 16'000'000;
    e.poll(in);
    CHECK(e.state().take_peak(9) < 1.0f);
    CHECK(e.state().track(9).clip_count >= 1);

    // A scripted peak and event.
    e.script_peak(2, 0.75f);
    EngineEvent ev;
    ev.kind = EventKind::Notice;
    ev.text = "recording from Built-in Audio (onboard)";
    e.post_event(ev);
    e.poll(in);
    CHECK(e.state().take_peak(2) == 0.75f);
    // Layout 7: the post-fader peak is the level times the published gain,
    // on both sides: the fake has no pan.
    CHECK(e.state().take_post_peak(2, 0) == 0.75f * e.state().track(2).gain);
    CHECK(e.state().take_post_peak(2, 1) == 0.75f * e.state().track(2).gain);
    // After the Latency event that stands from the start (protocol 22) and
    // the LtcSync one (protocol 97).
    CHECK(in.events.size() == 3 && in.events[0].kind == EventKind::Latency &&
          in.events[1].kind == EventKind::LtcSync && in.events[2].text == ev.text);

    // Death at a time: no publish, no reply after it.
    e.die_at(now + 1);
    now += 2;
    const uint64_t hb = e.state().transport().heartbeat;
    CommandRequest r;
    r.command = "track.arm_all";
    e.send(r);
    in.clear();
    e.poll(in);
    CHECK(in.replies.empty());
    CHECK(e.state().transport().heartbeat == hb);
}

bool mentions(const std::string& text, const char* needle) {
    if (text.find(needle) != std::string::npos) return true;
    std::fprintf(stderr, "  expected \"%s\" in: %s\n", needle, text.c_str());
    return false;
}

// The fake's plugins, as a UI under development sees them: what it refuses
// and in which words, the latency and fault states it shows, a rescan, and
// a session opened with a plugin that is not installed.
void scripted_plugins() {
    FakeEngine::Config cfg;
    cfg.tracks = 2;
    FakeEngine e(cfg);
    std::string error;
    CHECK(e.connect(error));
    Inbox in;
    sonora::model::Replica replica;
    std::size_t fed = 0;
    const auto poll = [&]() {
        e.poll(in);
        for (; fed < in.model.size(); ++fed) {
            sonora::model::ReplicationUpdate u;
            const ModelUpdate& m = in.model[fed];
            // The two enums list the same kinds in the same order.
            u.kind = static_cast<sonora::model::ReplicationUpdate::Kind>(m.kind);
            u.part_count = m.part_count;
            u.part_bytes = m.part_bytes;
            u.revision = m.revision;
            u.undo_floor = m.undo_floor;
            u.next_id = m.next_id;
            u.bytes = m.bytes;
            u.label = m.label;
            std::string why;
            CHECK(replica.receive(u, why));
        }
    };
    const auto reply_to = [&](uint64_t seq) -> CommandReply {
        poll();
        for (const CommandReply& r : in.replies) {
            if (r.seq == seq) return r;
        }
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply"};
    };
    const auto apply = [&](const sonora::model::Operation& op) {
        ModelRequest m;
        m.action = ModelAction::Apply;
        CHECK(sonora::model::encode_operation(op, m.op, error));
        return reply_to(e.submit(m));
    };

    poll();
    CHECK(replica.synced());
    CHECK(in.catalogs.size() == 1 && in.catalogs[0].generation == 1);
    const std::vector<PluginInfo> catalog = in.catalogs[0].plugins;
    CHECK(catalog.size() == 7);
    const auto ref = [&](std::size_t i) {
        return sonora::model::PluginRef{static_cast<sonora::model::PluginFormat>(catalog[i].format),
                                        catalog[i].id, catalog[i].name, catalog[i].version};
    };

    sonora::model::AddInsert add;
    add.track = replica.current().edit->tracks[0]->id;
    add.insert = replica.current().next_id;
    add.slot = 0;
    add.plugin = ref(1);   // stereo, onto a mono track
    CommandReply r = apply(add);
    CHECK(r.result == DispatchResult::Failed && mentions(r.message, "the track has 1 channel"));
    add.plugin = ref(3);
    r = apply(add);
    CHECK(r.result == DispatchResult::Failed && mentions(r.message, "cannot be used"));
    add.plugin.id = "urn:sonora:fake:nowhere";
    r = apply(add);
    CHECK(r.result == DispatchResult::Failed && mentions(r.message, "is installed"));
    add.plugin = ref(0);
    r = apply(add);
    CHECK(r.result == DispatchResult::Ok);
    const uint64_t gain = add.insert;

    // Running: one IPC block plus what the plugin reports, on the track and
    // as the session's compensation.
    e.script_plugin_latency(catalog[0].id, 32);
    poll();
    TrackSnapshot t = e.state().track(0);
    CHECK((t.inserts[0].flags & (kInsertPresent | kInsertActive | kInsertRunning)) ==
          (kInsertPresent | kInsertActive | kInsertRunning));
    CHECK(t.inserts[0].latency_frames == 32 && t.latency_frames == 32 + cfg.buffer_frames);
    CHECK(e.state().transport().compensation_frames == 32 + cfg.buffer_frames);
    CHECK(!e.state().track(1).inserts[0].present());

    // By key, never by index (catalog order may change with a rescan).
    PluginParameterChange c;
    c.insert = gain;
    c.key = "gain";
    c.value = 6.0f;
    CHECK(reply_to(e.send(c)).result == DispatchResult::Ok);
    CHECK(e.plugin_value(gain, "gain") == 6.0f);
    c.value = 30.0f;
    r = reply_to(e.send(c));
    CHECK(r.result == DispatchResult::Failed && mentions(r.message, "Gain must be from -24 to 24"));
    CHECK(e.plugin_value(gain, "gain") == 6.0f);
    c.key = "0";
    c.value = 0.0f;
    r = reply_to(e.send(c));
    CHECK(r.result == DispatchResult::Failed && mentions(r.message, "no parameter \"0\""));

    // A value moved in the plugin's own editor reaches the document, and so
    // every replica, when the gesture ends; nothing before (H1, #46).
    const std::size_t updates = in.model.size();
    e.script_editor_change(gain, "gain", -3.0f);
    poll();
    CHECK(in.model.size() == updates);
    e.script_editor_gesture_end(gain);
    poll();
    CHECK(in.model.size() == updates + 1 && in.model.back().kind == ModelUpdateKind::Op);
    const auto value_of = [&](const char* key) {
        const sonora::model::InsertMix* m = replica.current().mix.find_insert(gain);
        if (m == nullptr) return std::numeric_limits<float>::quiet_NaN();
        for (const auto& p : m->params) {
            if (p.key == key) return p.value;
        }
        return std::numeric_limits<float>::quiet_NaN();
    };
    CHECK(value_of("gain") == -3.0f && e.plugin_value(gain, "gain") == -3.0f);
    // What moved without a gesture end is recorded when the editor closes,
    // beside what was recorded before.
    e.script_editor_change(gain, "invert", 1.0f);
    e.script_editor_closed(gain);
    poll();
    CHECK(in.model.size() == updates + 2);
    CHECK(value_of("invert") == 1.0f && value_of("gain") == -3.0f);
    e.script_editor_closed(gain);   // nothing moved since: nothing sent
    poll();
    CHECK(in.model.size() == updates + 2);

    // A flush records the plugin's state before its reply (M1, #46).
    const std::string digest(64, 'c');
    e.script_plugin_state(gain, digest, 4096);
    ModelRequest flush;
    flush.action = ModelAction::FlushPluginState;
    CHECK(reply_to(e.submit(flush)).result == DispatchResult::Ok);
    CHECK(in.model.size() == updates + 3);
    const sonora::model::InsertMix* saved = replica.current().mix.find_insert(gain);
    CHECK(saved != nullptr && saved->state.has_value() && saved->state->sha256 == digest &&
          saved->state->bytes == 4096);
    CHECK(reply_to(e.submit(flush)).result == DispatchResult::Ok);   // nothing new
    CHECK(in.model.size() == updates + 3);
    flush.op = "999999";
    r = reply_to(e.submit(flush));
    CHECK(r.result == DispatchResult::Failed && mentions(r.message, "insert 999999"));
    flush.op = "1x";
    r = reply_to(e.submit(flush));
    CHECK(r.result == DispatchResult::Failed && mentions(r.message, "not an insert id"));

    // A fault takes the chain down and says so, by insert id, naming plugin,
    // track and slot; recovery clears it.
    e.script_insert_fault(gain, "crashed (SIGSEGV)");
    poll();
    CHECK(!in.events.empty() && in.events.back().kind == EventKind::PluginFault);
    CHECK(in.events.back().insert == gain && in.events.back().track == -1);
    CHECK(mentions(in.events.back().text, "Fake Gain (Audio 1, slot A): crashed"));
    t = e.state().track(0);
    CHECK(t.inserts[0].faulted() && (t.inserts[0].flags & kInsertRunning) == 0);
    CHECK(t.inserts[0].misses == 1 && t.latency_frames == 0);
    // Its state cannot be had while it is down.
    e.script_plugin_state(gain, std::string(64, 'd'), 10);
    flush.op = std::to_string(gain);
    r = reply_to(e.submit(flush));
    CHECK(r.result == DispatchResult::Failed && mentions(r.message, "its host is down"));
    e.script_insert_fault(gain, "");
    poll();
    CHECK((e.state().track(0).inserts[0].flags & kInsertRunning) != 0);
    CHECK(in.events.back().kind == EventKind::PluginFault && in.events.back().insert == gain &&
          in.events.back().text.empty());

    // A rescan without the plugin: a new catalog, and the insert missing.
    std::vector<PluginInfo> fewer(catalog.begin() + 1, catalog.end());
    e.script_catalog(fewer);
    poll();
    CHECK(in.catalogs.size() == 2 && in.catalogs[1].generation == 2 &&
          in.catalogs[1].plugins.size() == catalog.size() - 1);
    CHECK((e.state().track(0).inserts[0].flags & kInsertMissing) != 0);
    CHECK(in.events.back().insert == gain && mentions(in.events.back().text, "is not installed"));

    // A session opened with it: the old fault cleared, the insert kept, and
    // named again as the new session's.
    sonora::model::Snapshot doc = replica.current();
    std::string bytes;
    CHECK(sonora::model::serialize(doc, sonora::model::WriteInfo{"test", 1}, bytes, error));
    const std::size_t events = in.events.size();
    ModelRequest load;
    load.action = ModelAction::Load;
    load.op = wire::encode_load("", bytes);
    CHECK(reply_to(e.submit(load)).result == DispatchResult::Ok);
    CHECK(in.events.size() == events + 2);
    CHECK(in.events[events].insert == gain && in.events[events].text.empty());
    CHECK(in.events.back().kind == EventKind::PluginFault && in.events.back().insert == gain);
    CHECK(mentions(in.events.back().text, "is not installed here"));
    CHECK(replica.current().edit->tracks[0]->inserts.size() == 1);
}

// ADR-0014 M-1 over the wire: a MIDI track, its regions in ticks, the
// timebase tag refused on a mismatch, and the fake as silent about MIDI as
// the real engine, and as open about it.
void midi_tracks() {
    namespace model = sonora::model;
    uint64_t now = 1'000'000'000;
    FakeEngine::Config cfg;
    cfg.tracks = 3;
    cfg.clock = [&now]() { return now; };
    FakeEngine e(cfg);
    std::string error;
    CHECK(e.connect(error));
    Inbox in;
    model::Replica replica;
    std::size_t fed = 0;
    const auto poll = [&]() {
        e.poll(in);
        for (; fed < in.model.size(); ++fed) {
            model::ReplicationUpdate u;
            const ModelUpdate& m = in.model[fed];
            // The two enums list the same kinds in the same order.
            u.kind = static_cast<model::ReplicationUpdate::Kind>(m.kind);
            u.part_count = m.part_count;
            u.part_bytes = m.part_bytes;
            u.revision = m.revision;
            u.undo_floor = m.undo_floor;
            u.next_id = m.next_id;
            u.bytes = m.bytes;
            u.label = m.label;
            std::string why;
            CHECK(replica.receive(u, why));
        }
    };
    const auto apply = [&](const model::Operation& op) {
        ModelRequest m;
        m.action = ModelAction::Apply;
        CHECK(model::encode_operation(op, m.op, error));
        const uint64_t seq = e.submit(m);
        poll();
        for (const CommandReply& r : in.replies) {
            if (r.seq == seq) return r;
        }
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply"};
    };
    poll();
    CHECK(replica.synced());

    model::Id next = replica.current().next_id;
    model::AddTrack add;
    add.track = next++;
    add.playlist = next++;
    add.name = "Bass";
    add.playlist_name = "Bass.01";
    add.kind = model::TrackKind::Midi;
    add.channels = 0;
    // A fourth track would be past the three engine tracks (ADR-0023 §5):
    // it takes the third audio track's place. Moved onto engine track 0, it
    // carries no audio there, and the operator is told why.
    model::Compound swap_in;
    swap_in.ops = {model::RemoveTrack{replica.current().edit->tracks.back()->id}, add};
    CHECK(apply(swap_in).result == DispatchResult::Ok);
    model::ReorderTracks order;
    order.order.push_back(add.track);
    for (std::size_t i = 0; i + 1 < replica.current().edit->tracks.size(); ++i) {
        order.order.push_back(replica.current().edit->tracks[i]->id);
    }
    CHECK(apply(order).result == DispatchResult::Ok);
    poll();
    bool said = false;
    for (const EngineEvent& ev : in.events) {
        said = said || ev.text.find("1 MIDI or instrument track plays nothing yet") !=
                           std::string::npos;
    }
    CHECK(said);
    // What was published before the reorder, when an audio track was there.
    e.state().take_peak(0);
    e.state().take_peak(1);
    now += 30'000'000;
    e.publish();
    poll();
    CHECK(e.state().take_peak(0) == 0.0f);
    CHECK(e.state().take_peak(1) > 0.0f);
    // Not armed with the rest, and not armed on its own (PR #100 review).
    CommandRequest arm;
    arm.command = "track.arm_all";
    e.send(arm);
    arm.command = "track.toggle_arm";
    arm.target = 0;
    const uint64_t refused_seq = e.send(arm);
    now += 30'000'000;
    e.publish();
    poll();
    CHECK((e.state().track(0).flags & kTrackArmed) == 0);
    CHECK((e.state().track(1).flags & kTrackArmed) != 0);
    bool told = false;
    for (const CommandReply& r : in.replies) {
        told = told || (r.seq == refused_seq && r.result == DispatchResult::Failed &&
                        r.message.find("\"Bass\" is a MIDI track") != std::string::npos);
    }
    CHECK(told);

    model::MidiLists data;
    sonora::midi::Note n;
    n.length = model::kTicksPerQuarter;
    data.notes.push_back(n);
    model::MidiRegion r;
    r.id = next++;
    r.name = "Bass_01";
    r.length = 4 * model::kTicksPerQuarter;
    r.data = std::make_shared<const model::MidiSequence>(data);
    CHECK(apply(model::PlaceMidiRegion{add.playlist, r, 0}).result == DispatchResult::Ok);
    const CommandReply frames = apply(model::MoveRegion{add.playlist, r.id, 96000, 0});
    CHECK(frames.result == DispatchResult::Failed &&
          mentions(frames.message, "in ticks, and this operation's position is in frames"));
    const model::Ticks bar = 4 * model::kTicksPerQuarter;
    CHECK(apply(model::MoveRegion{add.playlist, r.id, bar, 0, model::Timebase::Ticks}).result ==
          DispatchResult::Ok);
    model::EditMidi edit;
    edit.playlist = add.playlist;
    edit.region = r.id;
    edit.add_events.push_back(model::MidiEvent{0, 0xB0, 64, 127});
    CHECK(apply(edit).result == DispatchResult::Ok);
    const model::TrackEdit& t = *replica.current().edit->tracks[0];
    CHECK(t.kind == model::TrackKind::Midi && t.midi_playlists.size() == 1);
    const model::MidiRegion& placed = t.midi_playlists[0]->regions.at(0);
    CHECK(placed.position == bar && placed.data->events().size() == 1);
    CHECK(replica.current() == e.document());
}

// Config::max_buses stands in for the engine's (#163 review): the AddBus
// that would pass it is refused in the engine's words, the ones before it
// accepted.
void bus_limit() {
    namespace model = sonora::model;
    uint64_t now = 1'000'000'000;
    FakeEngine::Config cfg;
    cfg.tracks = 2;
    cfg.max_buses = 2;
    cfg.clock = [&now]() { return now; };
    FakeEngine e(cfg);
    std::string error;
    CHECK(e.connect(error));
    Inbox in;
    e.poll(in);
    model::Id next = e.document().next_id;
    const auto add_bus = [&]() {
        ModelRequest m;
        m.action = ModelAction::Apply;
        CHECK(model::encode_operation(model::AddBus{next++, "Bus", model::BusMix{}}, m.op, error));
        const uint64_t seq = e.submit(m);
        e.poll(in);
        for (const CommandReply& r : in.replies) {
            if (r.seq == seq) return r;
        }
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply"};
    };
    CHECK(add_bus().result == DispatchResult::Ok);
    CHECK(add_bus().result == DispatchResult::Ok);
    const CommandReply third = add_bus();
    CHECK(third.result == DispatchResult::Failed &&
          mentions(third.message, "the engine was started with room for 2 aux buses, and this "
                                  "session has them all (limit: max_buses)"));
    CHECK(e.document().edit->buses.size() == 2);
}

// #164 review: no take starts while a Save As copies, in the engine's words;
// once it has finished, the same Record starts one.
void no_take_during_a_save_as_copy() {
    uint64_t now = 1'000'000'000;
    FakeEngine::Config cfg;
    cfg.tracks = 2;
    cfg.clock = [&now]() { return now; };
    FakeEngine e(cfg);
    std::string error;
    CHECK(e.connect(error));
    Inbox in;
    const auto run = [&](const char* id, uint32_t target) {
        CommandRequest r;
        r.command = id;
        r.target = target;
        const uint64_t seq = e.send(r);
        e.poll(in);
        for (const CommandReply& c : in.replies) {
            if (c.seq == seq) return c;
        }
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply"};
    };
    CHECK(run("track.toggle_arm", 0).result == DispatchResult::Ok);
    e.script_save_as_copying(true);
    for (const char* id : {"transport.record", "transport.toggle_record", "transport.punch"}) {
        const CommandReply r = run(id, 0);
        CHECK(r.result == DispatchResult::Failed &&
              mentions(r.message, "a Save As is still copying the session to its new folder; record once it "
                                  "has finished"));
    }
    e.script_save_as_copying(false);
    CHECK(run("transport.record", 0).result == DispatchResult::Ok);
    CHECK(run("transport.stop", 0).result == DispatchResult::Ok);
}

// The control contract's Bounce: Running, then Done; the last event held for
// a client that attaches later; a cancel while it runs; a refused argument.
void bounce_events() {
    FakeEngine::Config cfg;
    cfg.tracks = 2;
    FakeEngine e(cfg);
    std::string error;
    CHECK(e.connect(error));
    CHECK(e.hello().capabilities.size() == 9 && e.hello().capabilities[1] == kCapabilityBounce &&
          e.hello().capabilities[2] == kCapabilityRender &&
          e.hello().capabilities[3] == kCapabilityStems &&
          e.hello().capabilities[4] == kCapabilityPluginEditor &&
          e.hello().capabilities[5] == kCapabilityPluginGraphs &&
          e.hello().capabilities[6] == kCapabilityBounceSource &&
          e.hello().capabilities[7] == kCapabilityBouncePreFader &&
          e.hello().capabilities[8] == kCapabilityAbout);
    Inbox in;
    const auto run = [&](const char* id, const char* arg) {
        CommandRequest r;
        r.command = id;
        r.argument = arg;
        const uint64_t seq = e.send(r);
        in.clear();
        e.poll(in);
        for (const CommandReply& c : in.replies) {
            if (c.seq == seq) return c;
        }
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply"};
    };
    const auto states = [&]() {
        std::vector<uint32_t> out;
        for (const EngineEvent& ev : in.events) {
            if (ev.kind == EventKind::Bounce) out.push_back(ev.flags);
        }
        return out;
    };
    const uint32_t running = static_cast<uint32_t>(BounceState::Running);
    const uint32_t done = static_cast<uint32_t>(BounceState::Done);
    const uint32_t cancelled = static_cast<uint32_t>(BounceState::Cancelled);
    CHECK(run("mix.bounce_cancel", "").result == DispatchResult::Failed);
    CHECK(run("mix.bounce", "mode=sideways").result == DispatchResult::Failed);
    CHECK(run("mix.bounce", "mode=offline").result == DispatchResult::Ok);
    CHECK((states() == std::vector<uint32_t>{running}));
    // One at a time; the poll that refuses it is the one that finishes the
    // first.
    CHECK(run("mix.bounce", "").result == DispatchResult::Failed);
    CHECK((states() == std::vector<uint32_t>{done}));

    // A client attaching now is told how it ended.
    CHECK(e.connect(error));
    in.clear();
    e.poll(in);
    CHECK((states() == std::vector<uint32_t>{done}));

    CHECK(run("mix.bounce", "").result == DispatchResult::Ok);
    CHECK(run("mix.bounce_cancel", "").result == DispatchResult::Ok);
    CHECK((states() == std::vector<uint32_t>{cancelled}));
    in.clear();
    e.poll(in);
    CHECK(states().empty());

    // A stem export (ADR-0085) rides the same event and the same one-at-a-time
    // rule; real time is refused, and Done names the folder and the count.
    CHECK(run("mix.stems", "mode=realtime").result == DispatchResult::Failed);
    CHECK(run("mix.stems", "by=track tracks=4,7 name=Mix").result == DispatchResult::Ok);
    CHECK((states() == std::vector<uint32_t>{running}));
    CHECK(run("mix.bounce", "").result == DispatchResult::Failed);
    bool named = false;
    for (const EngineEvent& ev : in.events) {
        named = named || (ev.kind == EventKind::Bounce && ev.flags == done &&
                          ev.text == "Bounced Files/Mix Stems" && ev.insert == 2);
    }
    CHECK(named);
    CHECK(run("mix.stems", "").result == DispatchResult::Ok);
    CHECK(run("mix.bounce_cancel", "").result == DispatchResult::Ok);
    CHECK((states() == std::vector<uint32_t>{cancelled}));

    // ADR-0302: by default the fake stands for today's engine, which refuses
    // the warm-up by name; one that announces mix.bounce.range records it.
    const CommandReply old = run("mix.bounce", "preroll=96000");
    CHECK(old.result == DispatchResult::Failed && old.message.find("preroll") != std::string::npos);
    FakeEngine::Config range_cfg = cfg;
    range_cfg.capabilities.push_back(kCapabilityBounceRange);
    FakeEngine ranged(range_cfg);
    CHECK(ranged.connect(error));
    CHECK(ranged.hello().capabilities.back() == kCapabilityBounceRange);
    CommandRequest r;
    r.command = "mix.bounce";
    r.argument = "start=480000 end=960000 preroll=96000";
    const uint64_t seq = ranged.send(r);
    in.clear();
    ranged.poll(in);
    bool accepted = false;
    for (const CommandReply& c : in.replies) {
        accepted = accepted || (c.seq == seq && c.result == DispatchResult::Ok);
    }
    CHECK(accepted);
    CHECK(ranged.last_bounce().preroll == 96000 && ranged.last_bounce().start == 480000);
}

// ADR-0057: a scripted plugin frame reaches the client through the codec,
// at the engine's bounded rate, for an insert that exists and no other.
void plugin_telemetry() {
    uint64_t clock_ns = 1000000000ull;
    FakeEngine::Config cfg;
    cfg.tracks = 1;
    cfg.clock = [&]() { return clock_ns; };
    FakeEngine e(cfg);
    std::string error;
    CHECK(e.connect(error));
    Inbox in;
    e.poll(in);
    CHECK(in.catalogs.size() == 1);
    // The fake's compressor declares what it publishes (the EQ, cabinet and
    // reverb publish too, so it is found by name, not by "has meters").
    const PluginInfo* comp = nullptr;
    for (const PluginInfo& p : in.catalogs[0].plugins) {
        if (p.name == "Fake Compressor") comp = &p;
    }
    CHECK(comp != nullptr && comp->meters.size() == 3 && comp->curves.size() == 1);
    if (comp == nullptr) return;
    CHECK(comp->params[1].curve_source == comp->curves[0].id);

    sonora::model::Replica replica;
    for (const ModelUpdate& m : in.model) {
        sonora::model::ReplicationUpdate u;
        u.kind = static_cast<sonora::model::ReplicationUpdate::Kind>(m.kind);
        u.part_count = m.part_count;
        u.part_bytes = m.part_bytes;
        u.revision = m.revision;
        u.undo_floor = m.undo_floor;
        u.next_id = m.next_id;
        u.bytes = m.bytes;
        u.label = m.label;
        std::string why;
        CHECK(replica.receive(u, why));
    }
    sonora::model::AddInsert add;
    add.track = replica.current().edit->tracks[0]->id;
    add.insert = replica.current().next_id;
    add.slot = 0;
    add.plugin = {static_cast<sonora::model::PluginFormat>(comp->format), comp->id, comp->name,
                  comp->version};
    ModelRequest req;
    req.action = ModelAction::Apply;
    CHECK(sonora::model::encode_operation(add, req.op, error));
    e.submit(req);
    e.poll(in);

    PluginTelemetry t;
    t.sequence = 1;
    t.meter_mask = 0b111;
    t.meters = {3.0f, -20.0f, -23.0f};
    t.curves = {std::vector<float>(128, -12.0f)};
    CHECK(!e.script_plugin_telemetry(add.insert + 99, t));   // no such insert
    CHECK(e.script_plugin_telemetry(add.insert, t));
    in.clear();
    e.poll(in);
    CHECK(in.telemetry.size() == 1 && in.telemetry[0].insert == add.insert &&
          in.telemetry[0].meters == t.meters && in.telemetry[0].curves == t.curves);
    t.sequence = 2;
    CHECK(!e.script_plugin_telemetry(add.insert, t));        // inside the interval
    clock_ns += TelemetryThrottle::kMinIntervalNs;
    CHECK(e.script_plugin_telemetry(add.insert, t));
    CHECK(!e.script_plugin_telemetry(add.insert, t));        // the same frame again
    in.clear();
    e.poll(in);
    CHECK(in.telemetry.size() == 1 && in.telemetry[0].sequence == 2);
}

// The control contract's Consolidate: Running, then Done; the last event
// held for a client that attaches later; a cancel while it runs.
void consolidate_events() {
    FakeEngine::Config cfg;
    cfg.tracks = 2;
    FakeEngine e(cfg);
    std::string error;
    CHECK(e.connect(error));
    Inbox in;
    const auto run = [&](const char* id, const char* arg) {
        CommandRequest r;
        r.command = id;
        r.argument = arg;
        const uint64_t seq = e.send(r);
        in.clear();
        e.poll(in);
        for (const CommandReply& c : in.replies) {
            if (c.seq == seq) return c;
        }
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply"};
    };
    const auto states = [&]() {
        std::vector<uint32_t> out;
        for (const EngineEvent& ev : in.events) {
            if (ev.kind == EventKind::Consolidate) out.push_back(ev.flags);
        }
        return out;
    };
    const char* range = "track=1 start=0 end=1000";
    CHECK(run("session.consolidate_cancel", "").result == DispatchResult::Failed);
    CHECK(run("session.consolidate", range).result == DispatchResult::Ok);
    CHECK((states() == std::vector<uint32_t>{kConsolidateRunning}));
    in.clear();
    e.poll(in);
    CHECK((states() == std::vector<uint32_t>{kConsolidateDone}));
    for (const EngineEvent& ev : in.events) CHECK(ev.frame == 1000);

    // A client attaching now is told how it ended.
    CHECK(e.connect(error));
    in.clear();
    e.poll(in);
    CHECK((states() == std::vector<uint32_t>{kConsolidateDone}));
    CHECK(run("session.consolidate_cancel", "").result == DispatchResult::Failed);

    // Cancelled mid-render: no Done follows, and a late client is told.
    CHECK(run("session.consolidate", range).result == DispatchResult::Ok);
    CHECK(run("session.consolidate_cancel", "").result == DispatchResult::Ok);
    CHECK((states() == std::vector<uint32_t>{kConsolidateCancelled}));
    in.clear();
    e.poll(in);
    CHECK(states().empty());
    CHECK(run("session.consolidate_cancel", "").result == DispatchResult::Failed);
    CHECK(e.connect(error));
    in.clear();
    e.poll(in);
    CHECK((states() == std::vector<uint32_t>{kConsolidateCancelled}));
    CHECK(e.consolidate_log().size() == 2 && e.consolidate_log()[0].extra.empty());

    // ADR-0288: without the capability tracks= is refused whole, in the
    // engine's words, and nothing starts.
    const CommandReply old = run("session.consolidate", "tracks=1,2 start=0 end=1000");
    CHECK(old.result == DispatchResult::Failed && old.message == kConsolidateOneTrackRefusal);
    CHECK(states().empty() && e.consolidate_log().size() == 2);
}

// Protocol 100 (ADR-0288): announced, a tracks= request is one job, logged
// once with every track, and goes Running then Done like one track.
void consolidate_batch() {
    FakeEngine::Config cfg;
    cfg.tracks = 3;
    cfg.capabilities.push_back(kCapabilityConsolidateBatch);
    FakeEngine e(cfg);
    std::string error;
    CHECK(e.connect(error));
    const auto& caps = e.hello().capabilities;
    CHECK(std::find(caps.begin(), caps.end(), std::string(kCapabilityConsolidateBatch)) != caps.end());
    Inbox in;
    CommandRequest r;
    r.command = "session.consolidate";
    r.argument = "tracks=1,2:5,3 start=0 end=1000 name=Take";
    const uint64_t seq = e.send(r);
    e.poll(in);
    bool ok = false;
    for (const CommandReply& c : in.replies) ok = ok || (c.seq == seq && c.result == DispatchResult::Ok);
    CHECK(ok);
    CHECK(e.consolidate_log().size() == 1);
    const ConsolidateArgument& a = e.consolidate_log()[0];
    CHECK(a.track == 1 && a.extra.size() == 2 && a.extra[0].track == 2 && a.extra[0].playlist == 5 &&
          a.extra[1].track == 3 && a.name == "Take");
    std::vector<uint32_t> states;
    for (int i = 0; i < 2; ++i) {
        for (const EngineEvent& ev : in.events) {
            if (ev.kind == EventKind::Consolidate) states.push_back(ev.flags);
        }
        in.clear();
        e.poll(in);
    }
    CHECK((states == std::vector<uint32_t>{kConsolidateRunning, kConsolidateDone}));
}


// The control contract's render in place: the three commands start one, only
// one at a time, Process Selection wants a range, the last event is held for
// a client that attaches later, and a cancel ends it.
void render_events() {
    FakeEngine::Config cfg;
    cfg.tracks = 2;
    {
        // The default fake is the engine as it is: no track.render.insert,
        // and insert= refused like any unknown word (ADR-0087).
        FakeEngine old(cfg);
        std::string error;
        CHECK(old.connect(error));
        const auto& caps = old.hello().capabilities;
        CHECK(std::find(caps.begin(), caps.end(), kCapabilityRenderInsert) == caps.end());
        CommandRequest r;
        r.command = "track.process_selection";
        r.argument = "track=1 start=10 end=900 insert=5";
        const uint64_t seq = old.send(r);
        Inbox in;
        old.poll(in);
        bool refused = false;
        for (const CommandReply& c : in.replies) {
            refused = refused || (c.seq == seq && c.result == DispatchResult::Failed);
        }
        CHECK(refused);
    }
    // The engine of ADR-0087 announces it in Hello.
    cfg.capabilities.push_back(kCapabilityRenderInsert);
    FakeEngine e(cfg);
    std::string error;
    CHECK(e.connect(error));
    CHECK(e.hello().capabilities.back() == kCapabilityRenderInsert);
    Inbox in;
    const auto run = [&](const char* id, const char* arg) {
        CommandRequest r;
        r.command = id;
        r.argument = arg;
        const uint64_t seq = e.send(r);
        in.clear();
        e.poll(in);
        for (const CommandReply& c : in.replies) {
            if (c.seq == seq) return c;
        }
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply"};
    };
    const auto states = [&]() {
        std::vector<uint32_t> out;
        for (const EngineEvent& ev : in.events) {
            if (ev.kind == EventKind::Render) out.push_back(ev.flags);
        }
        return out;
    };
    const uint32_t running = static_cast<uint32_t>(RenderState::Running);
    const uint32_t done = static_cast<uint32_t>(RenderState::Done);
    const uint32_t cancelled = static_cast<uint32_t>(RenderState::Cancelled);
    CHECK(run("track.render_cancel", "").result == DispatchResult::Failed);
    CHECK(run("track.freeze", "").result == DispatchResult::Failed);
    CHECK(run("track.process_selection", "track=1").result == DispatchResult::Failed);
    CHECK(run("track.unfreeze", "track=1").result == DispatchResult::Ok);
    CHECK(run("track.freeze", "track=1").result == DispatchResult::Ok);
    CHECK((states() == std::vector<uint32_t>{running}));
    CHECK(run("track.commit", "track=1").result == DispatchResult::Failed);
    CHECK((states() == std::vector<uint32_t>{done}));

    CHECK(e.connect(error));
    in.clear();
    e.poll(in);
    CHECK((states() == std::vector<uint32_t>{done}));

    CHECK(run("track.process_selection", "track=1 start=10 end=900").result == DispatchResult::Ok);
    CHECK(run("track.render_cancel", "").result == DispatchResult::Ok);
    CHECK((states() == std::vector<uint32_t>{cancelled}));

    // ADR-0087: one insert for Process Selection, refused for the others.
    CommandReply refused = run("track.freeze", "track=1 insert=5");
    CHECK(refused.result == DispatchResult::Failed && !refused.message.empty());
    CHECK(run("track.commit", "track=1 insert=5").result == DispatchResult::Failed);
    CHECK(run("track.process_selection", "track=1 start=10 end=900 insert=5").result ==
          DispatchResult::Ok);
    CHECK(run("track.render_cancel", "").result == DispatchResult::Ok);
}

}  // namespace

int main() {
    FakeRig rig;
    const int failed = conformance::run(rig);
    if (failed != 0) {
        std::fprintf(stderr, "%d conformance check(s) failed on FakeEngine\n", failed);
        ++failures;
    }
    deterministic();
    scripted_plugins();
    plugin_telemetry();
    midi_tracks();
    bus_limit();
    no_take_during_a_save_as_copy();
    consolidate_events();
    consolidate_batch();
    bounce_events();
    render_events();
    if (failures) return EXIT_FAILURE;
    std::printf("api fake engine: ok\n");
    return EXIT_SUCCESS;
}
