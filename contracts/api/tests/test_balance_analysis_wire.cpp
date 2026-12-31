// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Reference view on the wire (ADR-0419, protocol 135): the two commands
// and their argument, BalanceSpectra's round trip through the client's
// inbox, what the codec refuses on each side, and the fake that scripts it.
#include <algorithm>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "sonora/api/balance_analysis.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/wire.h"
#include "sonora/command.h"

using namespace sonora::api;
using sonora::DispatchResult;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

bool mentions(const std::string& text, const char* what) {
    return text.find(what) != std::string::npos;
}

BalanceSpectra sample(std::size_t sources) {
    BalanceSpectra m;
    m.generation = 3;
    m.frames = 0x100000002ull;
    m.state = BalanceState::PausedSolo;
    m.dropped_blocks = 7;
    for (std::size_t i = 0; i < kBalancePoints; ++i) m.master[i] = 1e-9 * double(i + 1);
    for (std::size_t s = 0; s < sources; ++s) {
        BalanceSource b;
        b.kind = s % 2 == 0 ? BalanceSourceKind::Bus : BalanceSourceKind::Track;
        b.strip_id = 0x1'0000'0000ull + s;
        b.power.fill(0.25 / double(s + 1));
        m.sources.push_back(b);
    }
    return m;
}

void commands() {
    CHECK(kProtocolVersion == 135);
    const sonora::CommandSpec* set = sonora::find_command(kCommandBalanceAnalysisSet);
    const sonora::CommandSpec* reset = sonora::find_command(kCommandBalanceAnalysisReset);
    CHECK(set != nullptr && set->takes_argument && sonora::is_engine_command(set->id));
    CHECK(reset != nullptr && !reset->takes_argument && sonora::is_engine_command(reset->id));

    std::string why;
    for (const bool on : {true, false}) {
        SetBalanceAnalysis ask;
        ask.enabled = on;
        const CommandRequest r = balance_analysis_request(ask);
        CHECK(r.command == "balance.analysis.set" && r.argument == (on ? "on" : "off"));
        SetBalanceAnalysis got;
        got.enabled = !on;
        CHECK(decode_balance_analysis(r.argument, got, why) && got.enabled == on);
    }
    for (const char* junk : {"", "ON", "1", "on ", "offf"}) {
        SetBalanceAnalysis got;
        got.enabled = true;
        why.clear();
        CHECK(!decode_balance_analysis(junk, got, why) && !why.empty() && got.enabled);
    }
    CHECK(balance_reset_request(ResetBalanceAnalysis{}).command == "balance.analysis.reset");
}

void round_trip() {
    for (const std::size_t n : {std::size_t{0}, std::size_t{2}, kMaxBalanceSources}) {
        const BalanceSpectra m = sample(n);
        std::string bytes, error;
        CHECK(wire::encode(m, bytes, error));
        Inbox inbox;
        CHECK(wire::decode_into(bytes, inbox, error));
        CHECK(inbox.balance.size() == 1);
        if (inbox.balance.size() != 1) return;
        const BalanceSpectra& b = inbox.balance[0];
        CHECK(b.generation == m.generation && b.frames == m.frames && b.state == m.state &&
              b.dropped_blocks == m.dropped_blocks && b.master == m.master);
        CHECK(b.sources.size() == n);
        for (std::size_t s = 0; s < b.sources.size(); ++s) {
            CHECK(b.sources[s].kind == m.sources[s].kind &&
                  b.sources[s].strip_id == m.sources[s].strip_id &&
                  b.sources[s].power == m.sources[s].power);
        }
        inbox.clear();
        CHECK(inbox.balance.empty());
    }
}

void encoder_refuses() {
    std::string bytes, error;
    CHECK(!wire::encode(sample(kMaxBalanceSources + 1), bytes, error) && mentions(error, "cap"));
    BalanceSpectra m = sample(1);
    m.master[4] = -1e-12;
    CHECK(!wire::encode(m, bytes, error) && mentions(error, "negative"));
    m = sample(1);
    m.sources[0].power[108] = std::numeric_limits<double>::infinity();
    CHECK(!wire::encode(m, bytes, error) && mentions(error, "finite"));
}

// Valid bytes patched, so the decoder's own checks are what refuses.
void decoder_refuses() {
    std::string good, error;
    CHECK(wire::encode(sample(1), good, error));
    const auto refuses = [](const std::string& bytes, const char* says) {
        BalanceSpectra out;
        out.generation = 99;
        std::string why;
        return !wire::decode(bytes, out, why) && mentions(why, says) && out.generation == 99;
    };
    constexpr std::size_t kState = 1 + 4 + 8;
    constexpr std::size_t kMaster = kState + 4 + 4;
    constexpr std::size_t kCount = kMaster + 8 * kBalancePoints;
    const auto patched = [&good](std::size_t at, char value) {
        std::string s = good;
        s[at] = value;
        return s;
    };
    CHECK(refuses(patched(kState, char(kLastBalanceState + 1)), "state"));
    CHECK(refuses(patched(kCount, char(kMaxBalanceSources + 1)), "cap"));
    CHECK(refuses(patched(kCount + 4, char(kLastBalanceSourceKind + 1)), "kind"));
    // The top byte of a little-endian double: its sign.
    CHECK(refuses(patched(kMaster + 7, char(0xBF)), "negative"));
    std::string nan = good;
    nan[kMaster + 7] = char(0x7F);
    nan[kMaster + 6] = char(0xF8);
    CHECK(refuses(nan, "finite"));
    CHECK(refuses(patched(0, char(wire::Type::PluginTelemetry)), "BalanceSpectra"));
    CHECK(refuses(good + "x", "left over"));
    CHECK(refuses(std::string(), "empty"));
    for (const std::size_t n : {std::size_t{1}, kState, kMaster + 5, kCount, good.size() - 1}) {
        CHECK(refuses(good.substr(0, n), "short"));
    }
}

void fake_engine() {
    testing::FakeEngine::Config cfg;
    cfg.tracks = 2;
    testing::FakeEngine e(cfg);
    std::string error;
    CHECK(e.connect(error));
    const auto& ids = testing::FakeEngine::engine_commands();
    CHECK(std::find(ids.begin(), ids.end(), kCommandBalanceAnalysisSet) != ids.end());
    CHECK(std::find(ids.begin(), ids.end(), kCommandBalanceAnalysisReset) != ids.end());

    Inbox in;
    const auto send = [&](const CommandRequest& r) {
        const uint64_t seq = e.send(r);
        in.clear();
        e.poll(in);
        for (const CommandReply& c : in.replies) {
            if (c.seq == seq) return c.result;
        }
        return DispatchResult::UnknownCommand;
    };
    SetBalanceAnalysis set;
    set.enabled = true;
    CHECK(!e.script_balance(sample(0)));   // off
    CHECK(send(balance_analysis_request(set)) == DispatchResult::Ok);
    CHECK(e.balance_on() && e.script_balance(sample(2)));
    in.clear();
    e.poll(in);
    CHECK(in.balance.size() == 1 && in.balance[0].sources.size() == 2);
    const uint32_t before = in.balance.empty() ? 0 : in.balance[0].generation;

    CHECK(send(balance_reset_request(ResetBalanceAnalysis{})) == DispatchResult::Ok);
    CHECK(e.script_balance(sample(0)));
    in.clear();
    e.poll(in);
    CHECK(in.balance.size() == 1 && in.balance[0].generation != before);

    CommandRequest junk = balance_analysis_request(set);
    junk.argument = "maybe";
    CHECK(send(junk) == DispatchResult::Failed && e.balance_on());
    set.enabled = false;
    CHECK(send(balance_analysis_request(set)) == DispatchResult::Ok);
    CHECK(!e.script_balance(sample(0)));
}

}  // namespace

int main() {
    commands();
    round_trip();
    encoder_refuses();
    decoder_refuses();
    fake_engine();
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("balance analysis wire: ok");
    return 0;
}
