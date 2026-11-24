// SPDX-License-Identifier: GPL-3.0-or-later
//
// Slice T3d: the track, group, VCA and folder tools against the contract's
// FakeAgentSession, through the registry and the policy as the server runs
// them. Every scenario commits and reads the live document, so what is
// checked is what the operator would have after the job.
#include <cstdio>
#include <memory>
#include <set>
#include <string>

#include "../bridge/agent_session.h"
#include "../bridge/engine_gate.h"
#include "../policy/session_policy.h"
#include "../ssp/registry.h"
#include "../ssp/schema_catalog.h"
#include "../ssp/session_provider.h"
#include "../ssp/write_track_provider.h"
#include "fakes.h"
#include "sonora/api/fake_agent_session.h"
#include "sonora/model/history.h"

using namespace sonora::agent;
using sonora::json::Value;
namespace api = sonora::api;
namespace model = sonora::model;

namespace {

const std::string kToken = "0123456789abcdef0123456789abcdef";

class FakeAgentLink final : public bridge::EngineLink {
public:
    explicit FakeAgentLink(api::testing::FakeAgentSession& fake) : fake_(fake) {}
    bool ensure_connected() override { return true; }
    bool has_capability(std::string_view n) const override { return n == bridge::kAgentCapability; }
    Reply request(const char* command, const std::string& argument, std::string& text) override {
        return fake_.command(api::agent_request(command, argument), text) ? Reply::Ok : Reply::Refused;
    }

private:
    api::testing::FakeAgentSession& fake_;
};

api::testing::FakeAgentSession::Config config(bool full) {
    api::testing::FakeAgentSession::Config c;
    c.token = kToken;
    c.full_allowed = full;
    return c;
}

model::AddTrack track(model::Id id, const char* name, std::uint16_t channels, std::uint16_t input) {
    model::AddTrack t;
    t.track = id;
    t.playlist = id + 1;
    t.name = name;
    t.playlist_name = std::string(name) + "_01";
    t.channels = channels;
    for (std::uint16_t c = 0; c < channels; ++c) t.mix.input.push_back(static_cast<std::uint16_t>(input + c));
    return t;
}

struct Rig {
    model::History live{model::new_session(model::SessionSettings{})};
    api::testing::FakeAgentSession fake;
    FakeAgentLink link{fake};
    testing::StepClock clock;
    policy::SessionPolicy policy{clock};
    bridge::EngineGate gate{link, policy};
    bridge::AgentSession session;
    ssp::SchemaCatalog catalog;
    std::unique_ptr<ssp::SessionProvider> session_tools;
    std::unique_ptr<ssp::CommandProvider> command_tools;
    std::unique_ptr<ssp::WriteTrackProvider> track_tools;
    std::unique_ptr<ssp::Registry> registry;
    testing::NeverCancelledCtx ctx;

    explicit Rig(bool full) : fake(live, config(full)), session(link, kToken, true, policy) {
        std::string why;
        if (!catalog.load(SSP_SCHEMA_DIR, why)) std::fprintf(stderr, "schemas: %s\n", why.c_str());
        session_tools = std::make_unique<ssp::SessionProvider>(catalog, session, api::AgentMode::Auto);
        command_tools = std::make_unique<ssp::CommandProvider>(catalog, session);
        track_tools = std::make_unique<ssp::WriteTrackProvider>(catalog, session);
        registry = std::make_unique<ssp::Registry>(
            std::vector<ssp::ToolProvider*>{session_tools.get(), command_tools.get(), track_tools.get()},
            gate);
    }

    bool seed(const model::Operation& op) {
        std::string why;
        return live.apply(op, why);
    }

    ssp::ToolResult call(const std::string& tool, const std::string& args) {
        ssp::ToolResult r;
        if (registry->call(tool, testing::parse_or_null(args), ctx, r) != ssp::Registry::CallStatus::Ran) {
            r.is_error = true;
            r.word = "unknown-tool";
        }
        return r;
    }
    bool begin() { return !call("agent.begin", R"({"intent":"tracks","job":"general"})").is_error; }
    bool commit() { return !call("agent.commit", R"({"summary":"done"})").is_error; }
    const model::EditState& edit() const { return *live.current().edit; }
};

const model::TrackEdit* by_name(const model::EditState& e, const std::string& name) {
    for (const auto& t : e.tracks)
        if (t->name == name) return t.get();
    return nullptr;
}

int test_registry_has_no_duplicates() {
    Rig rig(true);
    std::string why;
    CHECK(rig.registry->valid(why));
    // Deleting stays a destructive catalogue command: never ours.
    const ssp::ToolSpec* del = rig.catalog.find("track.delete");
    CHECK(del != nullptr && !del->command.empty());
    for (const ssp::ToolSpec& s : rig.track_tools->tools()) CHECK(s.name != "track.delete");
    const ssp::ToolSpec* add = rig.catalog.find("track.add");
    CHECK(add != nullptr && add->command.empty() && !add->annotations.find("destructiveHint")->as_bool());
    return 0;
}

// The author of C2 hit this: an audio track without mix.input is refused.
int test_track_add_gives_every_track_its_inputs() {
    Rig rig(true);
    CHECK(rig.begin());
    CHECK(!rig.call("track.add", R"({"count":2,"channels":"stereo","name":"Gtr","reason":"guitars"})").is_error);
    CHECK(!rig.call("track.add", R"({"channels":"mono","name":"Vox","reason":"vocal"})").is_error);
    CHECK(rig.commit());
    CHECK(rig.edit().tracks.size() == 3);
    const model::TrackEdit* g1 = by_name(rig.edit(), "Gtr 1");
    const model::TrackEdit* g2 = by_name(rig.edit(), "Gtr 2");
    const model::TrackEdit* vox = by_name(rig.edit(), "Vox");
    CHECK(g1 && g2 && vox && g1->channels == 2 && vox->channels == 1);
    const auto input = [&](const model::TrackEdit* t) { return rig.live.current().mix.find(t->id)->input; };
    CHECK((input(g1) == std::vector<std::uint16_t>{0, 1}));
    CHECK((input(g2) == std::vector<std::uint16_t>{2, 3}));
    CHECK((input(vox) == std::vector<std::uint16_t>{4}));
    // One job, one undo step.
    CHECK(rig.live.undo() && rig.edit().tracks.empty());
    return 0;
}

int test_track_add_takes_a_picked_input_and_refuses_a_taken_one() {
    Rig rig(true);
    CHECK(rig.seed(track(1, "Kick", 1, 0)));
    CHECK(rig.begin());
    const ssp::ToolResult taken = rig.call("track.add", R"({"input":1,"reason":"on the kick's input"})");
    CHECK(taken.is_error && taken.word == ssp::kWordInvalidArguments);
    CHECK(!rig.call("track.add", R"({"input":8,"channels":"stereo","name":"Keys","reason":"keys"})").is_error);
    CHECK(rig.commit());
    CHECK((rig.live.current().mix.find(by_name(rig.edit(), "Keys")->id)->input ==
           std::vector<std::uint16_t>{7, 8}));
    return 0;
}

// No eight-track limit (owner): two hundred tracks in two calls, every name
// and input distinct.
int test_two_hundred_tracks() {
    Rig rig(true);
    CHECK(rig.begin());
    CHECK(!rig.call("track.add", R"({"count":100,"reason":"first hundred"})").is_error);
    CHECK(!rig.call("track.add", R"({"count":100,"reason":"second hundred"})").is_error);
    CHECK(rig.commit());
    CHECK(rig.edit().tracks.size() == 200);
    std::set<std::string> names;
    std::set<std::uint16_t> inputs;
    for (const auto& t : rig.edit().tracks) {
        names.insert(t->name);
        inputs.insert(rig.live.current().mix.find(t->id)->input[0]);
    }
    CHECK(names.size() == 200 && inputs.size() == 200);
    // The schema caps one call, so a call for more is refused before the engine.
    CHECK(rig.begin());
    CHECK(rig.call("track.add", R"({"count":101,"reason":"too many at once"})").is_error);
    return 0;
}

int test_careful_cannot_add_tracks() {
    Rig rig(false);
    CHECK(rig.begin());
    const ssp::ToolResult r = rig.call("track.add", R"({"reason":"one more"})");
    CHECK(r.is_error && r.word == api::kAgentPolicy);
    CHECK(rig.edit().tracks.empty());
    return 0;
}

// The staged file carries no id counter: a session that once had a higher id
// (a deleted track) makes the first try collide, and the tool starts again
// where the engine says new ids start.
int test_ids_after_a_deleted_track() {
    Rig rig(true);
    CHECK(rig.seed(track(1, "A", 1, 0)));
    CHECK(rig.seed(track(3, "B", 1, 1)));
    CHECK(rig.seed(model::RemoveTrack{3}));
    CHECK(rig.begin());
    CHECK(!rig.call("track.add", R"({"name":"C","reason":"after a delete"})").is_error);
    CHECK(rig.commit());
    CHECK(by_name(rig.edit(), "C") != nullptr && rig.edit().tracks.size() == 2);
    return 0;
}

int test_reorder_rename_colour() {
    Rig rig(true);
    CHECK(rig.seed(track(1, "A", 1, 0)));
    CHECK(rig.seed(track(3, "B", 1, 1)));
    CHECK(rig.seed(track(5, "C", 1, 2)));
    CHECK(rig.begin());
    CHECK(!rig.call("track.reorder", R"({"track":"trk:5","position":1,"reason":"C on top"})").is_error);
    CHECK(rig.call("track.reorder", R"({"track":"trk:5","position":9,"reason":"too far"})").is_error);
    CHECK(rig.call("track.reorder", R"({"track":"trk:99","position":1,"reason":"no such"})").is_error);
    CHECK(!rig.call("strip.rename", R"({"strip":"trk:3","name":"Bass","reason":"name it"})").is_error);
    CHECK(!rig.call("strip.colour", R"({"strip":"trk:3","colour":5,"reason":"blue"})").is_error);
    CHECK(rig.commit());
    CHECK(rig.edit().tracks[0]->name == "C" && rig.edit().tracks[1]->name == "A");
    const model::TrackEdit* bass = by_name(rig.edit(), "Bass");
    CHECK(bass && bass->colour == 5);
    return 0;
}

int test_groups() {
    Rig rig(true);
    CHECK(rig.seed(track(1, "Kick", 1, 0)));
    CHECK(rig.seed(track(3, "Snare", 1, 1)));
    CHECK(rig.seed(track(5, "Bass", 1, 2)));
    CHECK(rig.begin());
    CHECK(!rig.call("group.set", R"({"name":"Drums","members":["trk:1","trk:3"],"attributes":["volume","mute"],"reason":"drums"})").is_error);
    CHECK(rig.call("group.set", R"({"name":"Bad","members":["trk:1","trk:1"],"reason":"twice"})").is_error);
    CHECK(rig.call("group.set", R"({"name":"Bad","members":["bus:1","trk:1"],"reason":"a bus"})").is_error);
    CHECK(rig.commit());
    CHECK(rig.edit().groups.size() == 1);
    const model::Group first = rig.edit().groups[0];
    CHECK(first.name == "Drums" && first.attrs == (model::kGroupVolume | model::kGroupMute));

    CHECK(rig.begin());
    const std::string id = "grp:" + std::to_string(first.id);
    CHECK(!rig.call("group.set", R"({"group":")" + id + R"(","name":"Kit","members":["trk:1","trk:3","trk:5"],"active":false,"reason":"add bass"})").is_error);
    CHECK(rig.call("group.set", R"({"group":"grp:999","name":"x","members":["trk:1","trk:3"],"reason":"none"})").is_error);
    CHECK(rig.commit());
    const model::Group& g = rig.edit().groups[0];
    CHECK(g.name == "Kit" && g.members.size() == 3 && !g.active);
    CHECK(g.attrs == (model::kGroupVolume | model::kGroupMute));   // kept: not named
    return 0;
}

int test_vca() {
    Rig rig(true);
    CHECK(rig.seed(track(1, "Kick", 1, 0)));
    CHECK(rig.seed(track(3, "Snare", 1, 1)));
    CHECK(rig.begin());
    CHECK(rig.call("vca.set", R"({"gain_db":-3,"reason":"no name"})").is_error);
    CHECK(!rig.call("vca.set", R"({"name":"Drums VCA","members":["trk:1","trk:3"],"gain_db":-4,"reason":"one fader"})").is_error);
    CHECK(rig.commit());
    CHECK(rig.edit().vcas.size() == 1 && rig.edit().vcas[0].members.size() == 2);
    const model::Id id = rig.edit().vcas[0].id;
    CHECK(rig.live.current().mix.find_vca(id)->gain_db == -4.0f);

    CHECK(rig.begin());
    const std::string ref = "vca:" + std::to_string(id);
    CHECK(!rig.call("vca.set", R"({"vca":")" + ref + R"(","gain_db":-6,"reason":"lower"})").is_error);
    CHECK(rig.commit());
    CHECK(rig.live.current().mix.find_vca(id)->gain_db == -6.0f);
    CHECK(rig.edit().vcas[0].name == "Drums VCA" && rig.edit().vcas[0].members.size() == 2);
    // An out-of-range level never reaches the engine (policy, never clamped).
    CHECK(rig.begin());
    CHECK(rig.call("vca.set", R"({"vca":")" + ref + R"(","gain_db":40,"reason":"loud"})").is_error);
    return 0;
}

int test_folders() {
    Rig rig(true);
    for (model::Id i = 0; i < 4; ++i) CHECK(rig.seed(track(1 + 2 * i, ("T" + std::to_string(i)).c_str(), 1, static_cast<std::uint16_t>(i))));
    CHECK(rig.begin());
    CHECK(!rig.call("folder.set", R"({"name":"Gtrs","members":["trk:1","trk:3"],"reason":"folder"})").is_error);
    CHECK(!rig.call("folder.set", R"({"name":"Keys","members":["trk:5"],"reason":"second"})").is_error);
    // A track already in a folder is a folder.move, said by name.
    const ssp::ToolResult taken = rig.call("folder.set", R"({"name":"X","members":["trk:3"],"reason":"again"})");
    CHECK(taken.is_error && taken.message.find("folder.move") != std::string::npos);
    CHECK(rig.commit());
    CHECK(rig.edit().folders.size() == 2);
    const model::Id gtrs = rig.edit().folders[0].id, keys = rig.edit().folders[1].id;

    CHECK(rig.begin());
    CHECK(!rig.call("folder.move", R"({"tracks":["trk:3"],"folder":"fld:)" + std::to_string(keys) + R"(","reason":"into keys"})").is_error);
    CHECK(rig.call("folder.move", R"({"tracks":["trk:3"],"folder":"fld:)" + std::to_string(keys) + R"(","reason":"already"})").is_error);
    CHECK(!rig.call("folder.move", R"({"tracks":["trk:1"],"folder":"none","reason":"out"})").is_error);
    CHECK(rig.call("folder.move", R"({"tracks":["trk:1"],"folder":"fld:777","reason":"no such"})").is_error);
    CHECK(rig.commit());
    CHECK(rig.edit().folders[0].id == gtrs && rig.edit().folders[0].members.empty());
    CHECK(rig.edit().folders[1].members.size() == 2);
    return 0;
}

}  // namespace

int main() {
    if (int r = test_registry_has_no_duplicates()) return r;
    if (int r = test_track_add_gives_every_track_its_inputs()) return r;
    if (int r = test_track_add_takes_a_picked_input_and_refuses_a_taken_one()) return r;
    if (int r = test_two_hundred_tracks()) return r;
    if (int r = test_careful_cannot_add_tracks()) return r;
    if (int r = test_ids_after_a_deleted_track()) return r;
    if (int r = test_reorder_rename_colour()) return r;
    if (int r = test_groups()) return r;
    if (int r = test_vca()) return r;
    if (int r = test_folders()) return r;
    std::puts("agent_write_track: ok");
    return 0;
}
