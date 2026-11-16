// SPDX-License-Identifier: GPL-3.0-or-later
//
// engine.rate.switch on the wire (ADR-0270, protocol 92): the argument is a
// session rate or is refused with words, and FakeEngine keeps the engine's
// rules: no switch over a take, the same rate a no-op, and after a switch
// the state the restarted engine has (Hello and an empty document at it).
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/api/engine_rate.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/wire.h"
#include "sonora/command.h"
#include "sonora/model/model.h"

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

void command_and_argument() {
    CHECK(kProtocolVersion >= 92);
    const sonora::CommandSpec* spec = sonora::find_command(kCommandSwitchRate);
    CHECK(spec != nullptr && spec->takes_argument && sonora::is_engine_command(spec->id));
    // Installed only beside the capability, as engine/control does.
    for (const std::string& id : FakeEngine::engine_commands()) CHECK(id != kCommandSwitchRate);

    uint32_t rate = 0;
    std::string why;
    for (const uint32_t r : kSwitchableRates) {
        CHECK(parse_switch_rate(switch_rate_argument(r), rate, why) && rate == r);
    }
    const char* const bad[] = {"", "48k", "-48000", "48000.0", "22050", "192000", "4800000000"};
    for (const char* arg : bad) {
        why.clear();
        CHECK(!parse_switch_rate(arg, rate, why) && rate == 0 && !why.empty());
    }
    CHECK(!parse_switch_rate("22050", rate, why) && mentions(why, "22050 Hz"));
}

struct Rig {
    FakeEngine e{config()};
    Inbox in;
    std::string error;

    static FakeEngine::Config config() {
        FakeEngine::Config c;
        c.tracks = 2;
        c.capabilities = {kCapabilityEngineRate};
        return c;
    }

    Rig() { CHECK(e.connect(error)); }

    CommandReply run(const char* id, const std::string& argument = std::string(), int32_t target = -1) {
        CommandRequest r;
        r.command = id;
        r.argument = argument;
        r.target = target;
        const uint64_t seq = e.send(r);
        in.clear();
        e.poll(in);
        for (const CommandReply& c : in.replies)
            if (c.seq == seq) return c;
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply"};
    }
};

void fake_switches() {
    Rig r;
    const std::vector<std::string>& impl = r.e.hello().implemented_commands;
    CHECK(std::find(impl.begin(), impl.end(), kCommandSwitchRate) != impl.end());
    CHECK(r.run(kCommandSwitchRate, "48000").result == DispatchResult::Ok);
    CHECK(r.e.rate_switches() == 0);

    CHECK(r.run(kCommandSwitchRate, "44100").result == DispatchResult::Ok);
    CHECK(r.e.rate_switches() == 1);
    CHECK(r.e.hello().sample_rate == 44100);
    CHECK(r.e.document().settings.sample_rate == 44100);
    CHECK(r.e.document().settings.name == "Untitled");

    const CommandReply bad = r.run(kCommandSwitchRate, "12345");
    CHECK(bad.result == DispatchResult::Failed && mentions(bad.message, "12345 Hz"));
    CHECK(r.e.hello().sample_rate == 44100);
}

void fake_never_switches_over_a_take() {
    Rig r;
    CHECK(r.run("track.toggle_arm", "", 0).result == DispatchResult::Ok);
    CHECK(r.run("transport.record").result == DispatchResult::Ok);
    const CommandReply c = r.run(kCommandSwitchRate, "96000");
    CHECK(c.result == DispatchResult::Failed && mentions(c.message, "take is recording"));
    CHECK(r.e.hello().sample_rate == 48000 && r.e.rate_switches() == 0);
}

void absent_without_the_capability() {
    FakeEngine e;
    std::string error;
    CHECK(e.connect(error));
    CommandRequest r;
    r.command = kCommandSwitchRate;
    r.argument = "44100";
    const uint64_t seq = e.send(r);
    Inbox in;
    e.poll(in);
    bool refused = false;
    for (const CommandReply& c : in.replies)
        refused = refused || (c.seq == seq && c.result == DispatchResult::NotImplemented);
    CHECK(refused);
}

}  // namespace

int main() {
    command_and_argument();
    fake_switches();
    fake_never_switches_over_a_take();
    absent_without_the_capability();
    if (failures == 0) std::printf("api_engine_rate: all passed\n");
    return failures == 0 ? 0 : 1;
}
