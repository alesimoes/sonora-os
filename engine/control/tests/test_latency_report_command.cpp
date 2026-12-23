// SPDX-License-Identifier: GPL-3.0-or-later
//
// latency.report on the control server (protocol 129, api/latency_report.h):
// announced in Hello's implemented commands, its Ok message the report's
// JSON, one strip per track then the Master, every number the state block
// publishes; refused with an argument. latency_identities() names strips by
// the document's ids, the way mixer.read does.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sonora/api/latency_report.h"
#include "sonora/api/messages.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/json/json.h"
#include "sonora/latency_identities.h"
#include "sonora/session.h"

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

namespace fs = std::filesystem;
using namespace sonora;

// Polls until the reply to `seq` is in; bounded by polls, not by time.
const api::CommandReply* await(InProcessEngine& engine, api::Inbox& in, uint64_t seq) {
    for (int i = 0; i < 20000; ++i) {
        engine.poll(in);
        for (const api::CommandReply& r : in.replies) {
            if (r.seq == seq) return &r;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return nullptr;
}

api::CommandRequest report_request(const std::string& argument) {
    api::CommandRequest r;
    r.command = "latency.report";
    r.argument = argument;
    return r;
}

std::int64_t num(const json::Value* v) {
    std::int64_t n = -1;
    return v != nullptr && v->to_int64(n) ? n : -1;
}

void answers_with_the_published_numbers() {
    const fs::path dir = fs::temp_directory_path() / "sonora_test_latency_report_command";
    std::error_code ec;
    fs::remove_all(dir, ec);
    SessionConfig cfg;
    cfg.dir = (dir / "session").string();
    cfg.track_count = 2;
    Session session(cfg);
    session.create_dirs();
    InProcessEngine engine(session, nullptr, {});
    std::string error;
    CHECK(engine.connect(error));
    const std::vector<std::string>& impl = engine.hello().implemented_commands;
    CHECK(std::find(impl.begin(), impl.end(), "latency.report") != impl.end());

    api::Inbox in;
    const api::CommandReply* r = await(engine, in, engine.send(report_request("")));
    CHECK(r != nullptr && r->result == DispatchResult::Ok);
    if (r != nullptr) {
        json::Value doc;
        json::Error why;
        CHECK(json::parse(r->message, doc, why) && doc.is_object());
        api::StateFrame frame;
        engine.state().frame(frame);
        CHECK(num(doc.find("sample_rate")) == static_cast<std::int64_t>(cfg.sample_rate));
        CHECK(num(doc.find("compensation_frames")) == frame.transport.compensation_frames);
        CHECK(num(doc.find("compensation_shortfall_frames")) ==
              frame.transport.compensation_shortfall_frames);
        CHECK(num(doc.find("master_latency_frames")) == frame.master.latency_frames);
        const json::Value* strips = doc.find("strips");
        CHECK(strips != nullptr && strips->items().size() >= 3);
        if (strips != nullptr && !strips->items().empty()) {
            const json::Value& last = strips->items().back();
            CHECK(last.find("kind")->text() == "master" && last.find("id")->text() == "master");
            CHECK(strips->items().front().find("id")->text().compare(0, 4, "trk:") == 0);
        }
    }

    r = await(engine, in, engine.send(report_request("verbose")));
    CHECK(r != nullptr && r->result == DispatchResult::Failed &&
          r->message.find("no argument") != std::string::npos);
    engine.shutdown();
    fs::remove_all(dir, ec);
}

void names_strips_by_document_id() {
    auto track = std::make_shared<model::TrackEdit>();
    track->id = 7;
    track->name = "Kick";
    model::Insert a;
    a.slot = 2;
    a.plugin.name = "Limiter";
    track->inserts.push_back(a);
    auto edit = std::make_shared<model::EditState>();
    edit->tracks.push_back(track);
    model::Bus bus;
    bus.id = 12;
    bus.name = "Drums";
    edit->buses.push_back(bus);
    model::Snapshot doc = model::new_session(model::SessionSettings{});
    doc.edit = edit;

    const std::vector<api::LatencyStripIdentity> who = latency_identities(doc);
    CHECK(who.size() == 3);
    if (who.size() != 3) return;
    CHECK(who[0].kind == api::LatencyStripKind::Track && who[0].id == "trk:7" &&
          who[0].name == "Kick" && who[0].plugins.size() > 2 && who[0].plugins[2] == "Limiter" &&
          who[0].plugins[0].empty());
    CHECK(who[1].kind == api::LatencyStripKind::Bus && who[1].id == "bus:12" && who[1].name == "Drums");
    CHECK(who[2].kind == api::LatencyStripKind::Master && who[2].id == "master");
}

// A block nothing was published into reads as one stale frame of zeros; the
// report must refuse it, not answer a plan with no latency.
void refuses_a_block_nothing_was_published_into() {
    std::string json, why;
    const std::vector<api::LatencyStripIdentity> none;
    CHECK(!build_latency_report(nullptr, 0, 48000, none, json, why) && !why.empty());
    api::StateBlockMemory memory(2, 0);
    api::StateWriter writer;
    CHECK(writer.init(memory.data(), memory.bytes(), 2, 2, 10'000'000, 0));
    json.clear();
    why.clear();
    CHECK(!build_latency_report(memory.data(), memory.bytes(), 48000, none, json, why));
    CHECK(why == "the engine state is not published yet" && json.empty());
}

}  // namespace

int main() {
    refuses_a_block_nothing_was_published_into();
    answers_with_the_published_numbers();
    names_strips_by_document_id();
    if (failures == 0) std::printf("latency_report_command: all passed\n");
    return failures == 0 ? 0 : 1;
}
