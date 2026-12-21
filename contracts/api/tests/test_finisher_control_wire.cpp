// SPDX-License-Identifier: GPL-3.0-or-later
//
// finisher.status and finisher.learn (ADR-0356 section 15, protocol 128):
// the arguments and the status text round-trip and refuse what they do not
// write; the fake answers a Classic instance with no paths and refuses its
// Learn; one Learn over several inserts is one atomic write whose
// before/after list round-trips, and revert=1 restores it; both commands
// are in the catalogue.
#include <algorithm>
#include <cstdio>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/api/fake_finisher_control.h"
#include "sonora/api/finisher_control.h"
#include "sonora/api/messages.h"
#include "sonora/command.h"

using namespace sonora::api;
using sonora::api::testing::FakeFinisherControl;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

void version() { CHECK(kProtocolVersion == 128); }

FinisherStatus modern_status() {
    FinisherStatus s;
    s.engine = FinisherEngine::Modern;
    s.role = "bass";
    s.total_latency_samples = 64;
    s.paths.push_back({"bass_sub", -12.5f, -20.25f, false, false, 64});
    s.paths.push_back({"bass_drive", -0.1f, -7.0f, true, true, 0});
    return s;
}

void status_round_trip() {
    const FinisherStatus s = modern_status();
    FinisherStatus back;
    std::string why;
    CHECK(parse_finisher_status(format_finisher_status(s), back, why));
    CHECK(back.engine == FinisherEngine::Modern && back.role == "bass" && back.total_latency_samples == 64);
    CHECK(back.paths.size() == 2);
    CHECK(back.paths[0].peak_db == -12.5f && back.paths[0].rms_db == -20.25f);
    CHECK(back.paths[1].eco && back.paths[1].gated_off && back.paths[1].latency_samples == 0);

    FinisherStatus classic;
    CHECK(format_finisher_status(classic) == "engine=classic role=- learn=idle latency=0 paths=0");
    CHECK(parse_finisher_status(format_finisher_status(classic), back, why));
    CHECK(back.engine == FinisherEngine::Classic && back.paths.empty() && back.role.empty());

    // Refused: a Classic with paths, a count that lies, an unknown word.
    CHECK(!parse_finisher_status("engine=classic role=- learn=idle latency=0 paths=1\npath id=a peak_db=0 "
                                 "rms_db=0 eco=0 gated=0 latency=0", back, why));
    CHECK(!parse_finisher_status("engine=modern role=bass learn=idle latency=0 paths=2", back, why));
    CHECK(!parse_finisher_status("engine=modern role=bass learn=idle latency=0 paths=0 colour=red", back, why));
    CHECK(!parse_finisher_status("engine=modern role=bass learn=dreaming latency=0 paths=0", back, why));
    CHECK(!parse_finisher_status("engine=modern role=bass learn=idle latency=0 paths=7", back, why));
}

void arguments() {
    std::string insert, why;
    CHECK(parse_finisher_status_argument(format_finisher_status_argument("ins:7"), insert, why) &&
          insert == "ins:7");
    CHECK(!parse_finisher_status_argument("insert=all", insert, why));
    CHECK(!parse_finisher_status_argument("", insert, why));

    FinisherLearnArgs a{"ins:7", true, 1.5, 9.25, false}, back;
    CHECK(parse_finisher_learn_argument(format_finisher_learn_argument(a), back, why));
    CHECK(back.insert == "ins:7" && back.has_range && back.start_s == 1.5 && back.end_s == 9.25);
    CHECK(parse_finisher_learn_argument("insert=all", back, why) && !back.has_range);
    CHECK(!parse_finisher_learn_argument("insert=all start_s=1", back, why));
    CHECK(!parse_finisher_learn_argument("insert=all start_s=3 end_s=2", back, why));
    CHECK(!parse_finisher_learn_argument("insert=ins:7 insert=ins:8", back, why));
    CHECK(!parse_finisher_learn_argument("start_s=0 end_s=1", back, why));
    CHECK(parse_finisher_learn_argument("insert=ins:7 revert=1", back, why) && back.revert);
    CHECK(!parse_finisher_learn_argument("insert=ins:7 revert=1 start_s=0 end_s=1", back, why));
    CHECK(!parse_finisher_learn_argument("insert=ins:7 revert=0", back, why));
}

FakeFinisherControl two_inserts() {
    FakeFinisherControl f;
    f.add("ins:1", {modern_status(), {{"learn_gain_db", 0.0f}}});
    FinisherStatus classic;
    classic.total_latency_samples = 32;
    f.add("ins:2", {classic, {}});
    f.add("ins:3", {modern_status(), {}});
    return f;
}

void classic_is_empty_and_refused() {
    FakeFinisherControl f = two_inserts();
    FinisherStatus s;
    FinisherLearnResult r;
    std::string why;
    CHECK(f.status("ins:2", s, why));
    CHECK(s.engine == FinisherEngine::Classic && s.paths.empty() && s.total_latency_samples == 32);
    CHECK(!f.learn({"ins:2", false, 0, 0, false}, r, why) && !why.empty());
    CHECK(f.writes() == 0);
    CHECK(!f.status("ins:9", s, why));
}

// SetInsertParams is outside the undo history: Learn is one atomic write
// whose before/after list comes back, and revert=1 is one more.
void learn_is_one_write_and_reverts() {
    FakeFinisherControl f = two_inserts();
    FinisherLearnResult r, back;
    std::string why;
    CHECK(f.learn({kFinisherAllInserts, false, 0, 0, false}, r, why));
    CHECK(f.writes() == 1);
    CHECK(r.skipped_classic == 1);
    CHECK(r.changes.size() == 4);
    CHECK(parse_finisher_learn_result(format_finisher_learn_result(r), back, why));
    CHECK(back.changes.size() == 4 && back.skipped_classic == 1);
    CHECK(back.changes[0].insert == r.changes[0].insert && back.changes[0].param == r.changes[0].param &&
          back.changes[0].before == r.changes[0].before && back.changes[0].after == r.changes[0].after);
    CHECK(f.find("ins:1")->params.at("learn_gain_db") == -3.0f);
    CHECK(f.find("ins:1")->status.learn == FinisherLearnState::Applied);
    CHECK(f.find("ins:2")->params.empty());

    FinisherLearnResult undo;
    CHECK(f.learn({kFinisherAllInserts, false, 0, 0, true}, undo, why));
    CHECK(f.writes() == 2);
    CHECK(undo.changes.size() == 4);
    CHECK(f.find("ins:1")->params.at("learn_gain_db") == 0.0f);
    CHECK(f.find("ins:1")->status.learn == FinisherLearnState::Idle);
    CHECK(!f.learn({kFinisherAllInserts, false, 0, 0, true}, undo, why));   // nothing left to revert
    CHECK(!parse_finisher_learn_result("changes=2 skipped_classic=0\nchange insert=a param=b before=0 after=1",
                                       back, why));
}

void catalogued() {
    for (const char* id : {kCommandFinisherStatus, kCommandFinisherLearn}) {
        const auto& cat = sonora::command_catalog();
        const auto it = std::find_if(cat.begin(), cat.end(),
                                     [&](const sonora::CommandSpec& c) { return std::string(c.id) == id; });
        CHECK(it != cat.end() && it->takes_argument);
        // FakeEngine answers NotImplemented, as an engine before the handler
        // does; FakeFinisherControl is the contract's fake.
        const auto& fake = testing::FakeEngine::engine_commands();
        CHECK(std::find(fake.begin(), fake.end(), id) == fake.end());
    }
}

}  // namespace

int main() {
    version();
    status_round_trip();
    arguments();
    classic_is_empty_and_refused();
    learn_is_one_write_and_reverts();
    catalogued();
    if (failures != 0) return 1;
    std::printf("api_finisher_control: ok\n");
    return 0;
}
