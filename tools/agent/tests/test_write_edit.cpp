// SPDX-License-Identifier: GPL-3.0-or-later
//
// The edit write tools (region.*, crossfade.*) against the contract's
// FakeAgentSession: the real model stages and commits, so what a tool
// builds is checked by apply(), not by a second reading of the same code.
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

#include "../bridge/agent_session.h"
#include "../bridge/engine_gate.h"
#include "../mcp/server.h"
#include "../policy/session_policy.h"
#include "../ssp/registry.h"
#include "../ssp/schema.h"
#include "../ssp/schema_catalog.h"
#include "../ssp/session_provider.h"
#include "../ssp/write_edit.h"
#include "../ssp/write_edit_staged.h"
#include "fakes.h"
#include "sonora/api/ssp_file_name.h"
#include "sonora/api/fake_agent_session.h"
#include "sonora/model/history.h"
#include "sonora/model/op_codec.h"

using namespace sonora::agent;
using sonora::json::Value;
namespace api = sonora::api;
namespace model = sonora::model;
using api::testing::FakeAgentSession;

namespace {

const std::string kToken = "0123456789abcdef0123456789abcdef";

class FakeAgentLink final : public bridge::EngineLink {
public:
    explicit FakeAgentLink(FakeAgentSession& fake) : fake_(fake) {}
    bool ensure_connected() override { return true; }
    bool has_capability(std::string_view n) const override { return n == bridge::kAgentCapability; }
    Reply request(const char* command, const std::string& argument, std::string& text) override {
        ++requests;
        return fake_.command(api::agent_request(command, argument), text) ? Reply::Ok
                                                                          : Reply::Refused;
    }
    int requests = 0;

private:
    FakeAgentSession& fake_;
};

// What the staged copy would say, but wrong on purpose: ids from 1.
class LowIds final : public ssp::IdSource {
public:
    bool next_id(model::Id& out, ssp::ToolResult&) override {
        out = 1;
        return true;
    }
};

// One audio track "Kick" with a source and two regions that butt: ids come
// from the model's own counter, so the test names none by hand.
struct Doc {
    model::History live{model::new_session(model::SessionSettings{})};
    model::Id track = 0, playlist = 0, source = 0, left = 0, right = 0;

    Doc() {
        model::Id next = live.current().next_id;
        model::AddTrack add;
        add.track = track = next++;
        add.playlist = playlist = next++;
        add.name = "Kick";
        add.playlist_name = "Kick.01";
        add.mix.input = {0};
        model::AddSource src;
        src.source.id = source = next++;
        src.source.path = "audio/kick.wav";
        src.source.length = 960000;
        std::string error;
        if (!live.apply(model::Operation(add), error) || !live.apply(model::Operation(src), error))
            std::fprintf(stderr, "setup: %s\n", error.c_str());
        left = place(next++, 0, 96000, 0);
        right = place(next++, 96000, 96000, 200000);
    }

    model::Id place(model::Id id, model::Frames at, model::Frames length, model::Frames offset) {
        model::PlaceRegion p;
        p.playlist = playlist;
        p.region.id = id;
        p.region.name = "r";
        p.region.position = at;
        p.region.length = length;
        p.region.source_offset = offset;
        p.region.channels = {model::SourceRef{source, 0}};
        p.split_right_id = live.current().next_id + 100;
        std::string error;
        if (!live.apply(model::Operation(p), error)) std::fprintf(stderr, "setup: %s\n", error.c_str());
        return id;
    }

    const model::Playlist& pl() const { return *live.current().edit->tracks[0]->playlists[0]; }
    const model::Region* find(model::Id id) const {
        for (const model::Region& r : pl().regions)
            if (r.id == id) return &r;
        return nullptr;
    }
    std::string pid() const { return "pl:" + std::to_string(playlist); }
    std::string rid(model::Id id) const { return "rgn:" + std::to_string(id); }
};

struct Rig {
    Doc doc;
    FakeAgentSession fake;
    FakeAgentLink link{fake};
    testing::StepClock clock;
    policy::SessionPolicy policy{clock};
    bridge::EngineGate gate{link, policy};
    bridge::AgentSession session;
    ssp::SchemaCatalog catalog;
    ssp::StagedIdSource staged{session};
    LowIds low;
    ssp::SessionProvider session_tools;
    ssp::EditWriteProvider edit;
    ssp::Registry registry;
    mcp::Server server;
    int next_id = 1;

    static FakeAgentSession::Config config(bool full) {
        FakeAgentSession::Config c;
        c.token = kToken;
        c.full_allowed = full;
        return c;
    }
    static const ssp::SchemaCatalog& loaded(ssp::SchemaCatalog& c) {
        std::string why;
        if (!c.load(SSP_SCHEMA_DIR, why)) std::fprintf(stderr, "schemas: %s\n", why.c_str());
        return c;
    }

    explicit Rig(bool full, bool low_ids = false)
        : fake(doc.live, config(full)),
          session(link, kToken, true, policy),
          session_tools(loaded(catalog), session, api::AgentMode::Auto),
          edit(catalog, session, low_ids ? static_cast<ssp::IdSource&>(low)
                                         : static_cast<ssp::IdSource&>(staged)),
          registry({&session_tools, &edit}, gate),
          server(registry, mcp::Framing::Jsonl) {}

    Value call(const std::string& id, const std::string& args) {
        std::string reply;
        server.handle(R"({"id":)" + std::to_string(next_id++) + R"(,"tool":")" + id +
                          R"(","arguments":)" + args + "}",
                      reply);
        return testing::parse_or_null(reply);
    }
    bool begin() {
        return ok(call("agent.begin", R"({"intent":"edit","job":"general"})"));
    }
    bool commit() { return ok(call("agent.commit", R"({"summary":"edit"})")); }
    // A job that placed, moved or trimmed a region waits for the operator
    // in Auto too (ADR-0348): the commit is answered, the live document
    // changes only on agent.approve.
    bool commit_held_then_approved() {
        const std::size_t depth = doc.live.undo_depth();
        if (!commit() || fake.state() != api::AgentState::AwaitingReview ||
            doc.live.undo_depth() != depth) {
            return false;
        }
        std::string text;
        return fake.operator_command(
                   api::agent_request(api::kCommandAgentApprove, api::encode_agent_session(fake.session())),
                   text) &&
               fake.state() == api::AgentState::Done;
    }

    static bool ok(const Value& v) { return v.is_object() && v.find("ok") && v.find("ok")->as_bool(); }
    static std::string word(const Value& v) {
        const Value* w = v.is_object() ? v.find("word") : nullptr;
        return w ? w->text() : std::string();
    }
};

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

int test_every_tool_has_valid_and_invalid_examples() {
    Rig rig(true);
    const std::vector<ssp::ToolSpec> tools = rig.edit.tools();
    CHECK(tools.size() == ssp::edit_tool_names().size() && tools.size() == 9);
    for (const ssp::ToolSpec& t : tools) {
        CHECK(t.kind == "write" && !t.ops.empty());
        const std::string dir = std::string(SSP_SCHEMA_DIR) + "/examples/" + sonora::api::ssp_file_stem(t.name);
        const Value good = testing::parse_or_null(read_file(dir + ".valid.json"));
        const Value bad = testing::parse_or_null(read_file(dir + ".invalid.json"));
        std::string why;
        CHECK(!good.is_null() && ssp::validate(t.input_schema, good, why));
        CHECK(!bad.is_null() && !ssp::validate(t.input_schema, bad, why));
        std::vector<model::Operation> ops;
        const ssp::EditBuilder build = ssp::find_edit_builder(t.name);
        CHECK(build != nullptr && build(good, 100, ops, why) && !ops.empty());
        CHECK(std::string(model::operation_name(ops[0])) == t.ops[0]);
    }
    return 0;
}

int test_edits_commit_as_one_job() {
    Rig rig(true);
    Doc& d = rig.doc;
    CHECK(rig.begin());
    const std::string at = d.pid();

    // Split the left region at 48000: the right part gets the fresh id.
    CHECK(Rig::ok(rig.call("region.split", R"({"playlist":")" + at + R"(","region":")" +
                                               d.rid(d.left) + R"(","at":48000,"reason":"split"})")));
    CHECK(Rig::ok(rig.call("region.fade", R"({"playlist":")" + at + R"(","region":")" + d.rid(d.right) +
                                              R"(","end":"in","length":480,"shape":"s_curve","reason":"f"})")));
    CHECK(Rig::ok(rig.call("region.gain", R"({"playlist":")" + at + R"(","region":")" + d.rid(d.right) +
                                              R"(","gain_db":-3,"gain_line":[{"at":0,"db":0},{"at":1000,"db":-6}],"reason":"g"})")));
    CHECK(Rig::ok(rig.call("region.trim", R"({"playlist":")" + at + R"(","region":")" + d.rid(d.right) +
                                              R"(","edge":"end","to":180000,"reason":"t"})")));
    CHECK(rig.commit_held_then_approved());

    const model::Region* left = d.find(d.left);
    const model::Region* right = d.find(d.right);
    CHECK(left && left->length == 48000);
    CHECK(right && right->fade_in.length == 480 && right->fade_in.shape == model::FadeShape::SCurve);
    CHECK(right && right->gain_db == -3.0f && right->gain_line.size() == 2);
    CHECK(right && right->position + right->length == 180000);
    CHECK(d.pl().regions.size() == 3);   // the split's right part exists
    return 0;
}

int test_move_shift_place_crossfade() {
    Rig rig(true);
    Doc& d = rig.doc;
    CHECK(rig.begin());
    const std::string at = d.pid();
    CHECK(Rig::ok(rig.call("crossfade.set", R"({"playlist":")" + at + R"(","left":")" + d.rid(d.left) +
                                                R"(","right":")" + d.rid(d.right) +
                                                R"(","length":960,"align":"pre","shape":"linear","reason":"x"})")));
    CHECK(Rig::ok(rig.call("region.shift", R"({"playlist":")" + at + R"(","from":96000,"delta":24000,"reason":"s"})")));
    CHECK(Rig::ok(rig.call("region.place",
                           R"({"playlist":")" + at + R"(","position":500000,"length":48000,"channels":[{"source":"src:)" +
                               std::to_string(d.source) + R"(","channel":0}],"name":"fill","reason":"p"})")));
    CHECK(Rig::ok(rig.call("region.move", R"({"playlist":")" + at + R"(","region":")" + d.rid(d.left) +
                                              R"(","position":10,"reason":"m"})")));
    CHECK(rig.commit_held_then_approved());
    CHECK(d.find(d.right) && d.find(d.right)->position == 120000);
    CHECK(d.find(d.left) && d.find(d.left)->position == 10);
    CHECK(d.pl().regions.size() == 3);
    // Moving the left region broke the butt, as every edit drops a stale crossfade.
    CHECK(d.pl().crossfades.empty());
    return 0;
}

int test_crossfade_set_and_remove() {
    Rig rig(true);
    Doc& d = rig.doc;
    CHECK(rig.begin());
    const std::string both = R"("playlist":")" + d.pid() + R"(","left":")" + d.rid(d.left) +
                             R"(","right":")" + d.rid(d.right) + R"(")";
    CHECK(Rig::ok(rig.call("crossfade.set", "{" + both + R"(,"length":960,"reason":"x"})")));
    CHECK(Rig::ok(rig.call("crossfade.remove", "{" + both + R"(,"reason":"hard cut"})")));
    CHECK(Rig::ok(rig.call("crossfade.set", "{" + both + R"(,"length":480,"reason":"again"})")));
    CHECK(rig.commit());
    CHECK(d.pl().crossfades.size() == 1 && d.pl().crossfades[0].length == 480);
    return 0;
}

int test_careful_never_reaches_the_engine() {
    Rig rig(false);
    Doc& d = rig.doc;
    CHECK(rig.begin());
    const int asked = rig.link.requests;
    const Value r = rig.call("region.move", R"({"playlist":")" + d.pid() + R"(","region":")" +
                                               d.rid(d.left) + R"(","position":10,"reason":"m"})");
    CHECK(!Rig::ok(r) && Rig::word(r) == api::kAgentPolicy);
    CHECK(rig.link.requests == asked);
    return 0;
}

int test_wrong_ids_are_the_models_to_correct() {
    Rig rig(true);
    Doc& d = rig.doc;
    CHECK(rig.begin());
    // A track id where a playlist is wanted: refused before anything is staged.
    const Value wrong = rig.call("region.move", R"({"playlist":"trk:3","region":")" + d.rid(d.left) +
                                                    R"(","position":10,"reason":"m"})");
    CHECK(!Rig::ok(wrong) && Rig::word(wrong) == ssp::kWordInvalidArguments);
    const Value zero = rig.call("region.shift", R"({"playlist":")" + d.pid() +
                                                    R"(","from":0,"delta":0,"reason":"s"})");
    CHECK(!Rig::ok(zero) && Rig::word(zero) == ssp::kWordInvalidArguments);
    CHECK(rig.fake.staged_count() == 0);   // only the counter read went out
    // The engine's own refusal comes through: no such region.
    const Value gone = rig.call("region.move", R"({"playlist":")" + d.pid() +
                                                   R"(","region":"rgn:999","position":10,"reason":"m"})");
    CHECK(!Rig::ok(gone));
    CHECK(rig.fake.staged_count() == 0);
    return 0;
}

int test_ids_rebase_when_the_counter_is_ahead() {
    Rig rig(true, true);   // the id source says 1; the model says where ids start
    Doc& d = rig.doc;
    CHECK(rig.begin());
    CHECK(Rig::ok(rig.call("region.split", R"({"playlist":")" + d.pid() + R"(","region":")" +
                                               d.rid(d.left) + R"(","at":48000,"reason":"split"})")));
    CHECK(rig.commit());
    CHECK(d.pl().regions.size() == 3);
    return 0;
}

int test_rebase_hint_reads_the_models_words() {
    CHECK(ssp::rebase_hint("id 3 is already taken (new ids start at 41)") == 41);
    CHECK(ssp::rebase_hint("region 3 is not on playlist 2") == 0);
    CHECK(ssp::rebase_hint("") == 0);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_every_tool_has_valid_and_invalid_examples();
    failed += test_edits_commit_as_one_job();
    failed += test_move_shift_place_crossfade();
    failed += test_crossfade_set_and_remove();
    failed += test_careful_never_reaches_the_engine();
    failed += test_wrong_ids_are_the_models_to_correct();
    failed += test_ids_rebase_when_the_counter_is_ahead();
    failed += test_rebase_hint_reads_the_models_words();
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("agent_write_edit: ok");
    return 0;
}
