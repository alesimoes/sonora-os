// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0272 on the wire (protocol 95): PluginTelemetry's spectrum and
// gain-reduction history round-trip, their shapes are enforced on both
// sides, and the watch commands' argument is an insert id or is refused.
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "sonora/api/plugin_graphs.h"
#include "sonora/api/wire.h"
#include "sonora/command.h"

using namespace sonora::api;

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

PluginTelemetry sample() {
    PluginTelemetry t;
    t.insert = 77;
    t.sequence = 9;
    t.meter_mask = 1;
    t.meters = {4.5f};
    t.curves = {std::vector<float>(128, -1.0f)};
    t.spectrum_pre.assign(kSpectrumBins, -60.0f);
    t.spectrum_post.assign(kSpectrumBins, -54.0f);
    t.spectrum_post[95] = -120.0f;
    for (uint32_t i = 0; i < kGrHistoryPoints; ++i) t.gr_history.push_back(float(i) * 0.1f);
    return t;
}

void round_trip() {
    CHECK(kProtocolVersion == 95);
    std::string bytes, error;
    const PluginTelemetry t = sample();
    CHECK(wire::encode(t, bytes, error));
    PluginTelemetry back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.insert == 77 && back.meters == t.meters && back.curves == t.curves);
    CHECK(back.spectrum_pre == t.spectrum_pre && back.spectrum_post == t.spectrum_post);
    CHECK(back.gr_history == t.gr_history);
    Inbox inbox;
    CHECK(wire::decode_into(bytes, inbox, error));
    CHECK(inbox.telemetry.size() == 1 && inbox.telemetry[0].gr_history.size() == kGrHistoryPoints);
    // Every section empty: what an insert nobody watches and with no GR
    // meter sends.
    PluginTelemetry bare;
    bare.insert = 1;
    CHECK(wire::encode(bare, bytes, error) && wire::decode(bytes, back, error));
    CHECK(back.spectrum_pre.empty() && back.spectrum_post.empty() && back.gr_history.empty());
}

void refusals() {
    const auto refuses = [](PluginTelemetry m, const char* says) {
        std::string enc, err;
        if (!wire::encode(m, enc, err)) return mentions(err, says);
        PluginTelemetry out;
        out.sequence = 5;
        return !wire::decode(enc, out, err) && mentions(err, says) && out.sequence == 5;
    };
    PluginTelemetry m = sample();
    m.spectrum_pre.resize(10);
    CHECK(refuses(m, "spectrum"));
    m = sample();
    m.gr_history.push_back(0.0f);
    CHECK(refuses(m, "history"));
    m = sample();
    m.spectrum_post[3] = std::numeric_limits<float>::quiet_NaN();
    CHECK(refuses(m, "not finite"));
    // A version 92 message (no sections) is cut short for this decoder, and
    // this one's bytes are left over for a 92 decoder: Hello refuses the
    // pair anyway, and neither reads the other's half.
    std::string bytes, error;
    PluginTelemetry bare;
    CHECK(wire::encode(bare, bytes, error));
    PluginTelemetry back;
    CHECK(!wire::decode(bytes.substr(0, bytes.size() - 12), back, error));
    CHECK(!wire::decode(bytes + "x", back, error) && mentions(error, "left over"));
}

void watch_commands() {
    const sonora::CommandSpec* w = sonora::find_command(kCommandWatchPluginGraph);
    const sonora::CommandSpec* u = sonora::find_command(kCommandUnwatchPluginGraph);
    CHECK(w != nullptr && w->takes_argument && sonora::is_engine_command(w->id));
    CHECK(u != nullptr && u->takes_argument);
    uint64_t id = 0;
    std::string why;
    CHECK(parse_graph_insert("4711", id, why) && id == 4711);
    CHECK(parse_graph_insert("18446744073709551615", id, why) && id == UINT64_MAX);
    CHECK(!parse_graph_insert("18446744073709551616", id, why) && mentions(why, "64 bits"));
    CHECK(!parse_graph_insert("", id, why));
    CHECK(!parse_graph_insert("0", id, why));
    CHECK(!parse_graph_insert("12a", id, why) && mentions(why, "insert id"));
    CHECK(!parse_graph_insert("-3", id, why));
}

}  // namespace

int main() {
    round_trip();
    refusals();
    watch_commands();
    if (failures == 0) std::printf("plugin graphs wire: all passed\n");
    return failures == 0 ? 0 : 1;
}
