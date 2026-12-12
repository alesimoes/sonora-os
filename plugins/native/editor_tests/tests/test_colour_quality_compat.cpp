// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0011 Amendment 5 moved the colour processors' default from off to
// standard (4x). A state saved before it must sound as it did, to the bit:
// - with Quality absent it was running off, the default of that day
//   (ParamInfo::absent_value);
// - with Quality explicit it keeps that choice.
// "As it did" is a processor with the old setting made by hand: the change
// moved a default and no DSP. The session file's half (Sonora's own sessions
// keep only the values the operator touched) is common/model's
// test_colour_quality.
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "sonora/measure/measure.h"
#include "sonora/native/mixbus.h"
#include "sonora/native/saturator.h"
#include "sonora/native/state.h"
#include "sonora/native/tape.h"
#include "sonora/native/tube.h"

namespace {

using namespace sonora;
using native::Processor;

int failed = 0;

void expect(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL %s\n", what.c_str());
        ++failed;
    }
}

struct Colour {
    const char* name;
    const char* id;
    std::unique_ptr<Processor> (*make)();
    // Settings that reach the nonlinearity, as a state writes them.
    std::vector<std::pair<const char*, float>> mix;
};

std::unique_ptr<Processor> tube() { return native::make_tube(); }
std::unique_ptr<Processor> saturator() { return native::make_saturator(); }
std::unique_ptr<Processor> tape() { return native::make_tape(); }
std::unique_ptr<Processor> mixbus() { return native::make_mixbus(); }

std::vector<Colour> colours() {
    return {
        {"tube", "org.sonora.tube", tube, {{"drive", 14.0f}, {"output", -2.0f}}},
        {"saturator", "org.sonora.saturator", saturator, {{"drive", 18.0f}}},
        {"tape", "org.sonora.tape", tape, {{"drive", 9.0f}, {"bump", 60.0f}}},
        {"mixbus", "org.sonora.mixbus", mixbus, {{"threshold", -20.0f}, {"colour", 100.0f}}},
    };
}

// quality < 0: the state does not mention it.
std::string state_text(const Colour& c, int quality) {
    std::string s = std::string(R"({"processor":")") + c.id + R"(","state_version":1,"params":{)";
    for (const auto& kv : c.mix) s += std::string("\"") + kv.first + "\":" + std::to_string(kv.second) + ",";
    if (quality >= 0) s += "\"quality\":" + std::to_string(quality) + ",";
    s.back() = '}';
    return s + "}";
}

struct Render {
    measure::Chans audio;
    std::uint32_t latency = 0;
};

Render run(Processor& p, const std::string& what) {
    const double fs = 48000.0;
    expect(p.prepare(fs, 128, 2), what + ": prepare");
    Render r;
    r.latency = p.latency();
    r.audio = measure::render(p, measure::noise(fs, -6.0, 0.5, 7, 2));
    return r;
}

bool same_bits(const Render& a, const Render& b) {
    if (a.latency != b.latency || a.audio.size() != b.audio.size()) return false;
    for (std::size_t c = 0; c < a.audio.size(); ++c) {
        if (a.audio[c].size() != b.audio[c].size()) return false;
        if (std::memcmp(a.audio[c].data(), b.audio[c].data(), a.audio[c].size() * sizeof(a.audio[c][0])) != 0) {
            return false;
        }
    }
    return true;
}

measure::Config settings(const Colour& c) {
    measure::Config cfg;
    for (const auto& kv : c.mix) cfg.push_back({kv.first, kv.second});
    return cfg;
}

Render by_hand(const Colour& c, int quality) {
    auto p = c.make();
    measure::Config cfg = settings(c);
    cfg.push_back({"quality", static_cast<float>(quality)});
    measure::apply(*p, cfg);
    return run(*p, c.name);
}

Render from_state(const Colour& c, int quality) {
    auto p = c.make();
    std::string error;
    expect(native::load_state(*p, state_text(c, quality), error), std::string(c.name) + ": load " + error);
    return run(*p, c.name);
}

void check(const Colour& c) {
    const std::string name = c.name;
    const Render old_default = by_hand(c, 3);
    expect(old_default.latency == 0, name + ": the old default (off) has latency");
    expect(same_bits(from_state(c, -1), old_default),
           name + ": a state without Quality does not render as the old default (off)");
    for (int q = 0; q < 4; ++q) {
        expect(same_bits(from_state(c, q), by_hand(c, q)),
               name + ": a state with Quality " + std::to_string(q) + " does not keep it");
    }
    // The comparison can tell the two apart, and a new instance did move.
    const Render four = by_hand(c, 1);
    expect(!same_bits(four, old_default), name + ": 4x and off render alike, the test proves nothing");
    auto fresh = c.make();
    measure::apply(*fresh, settings(c));
    expect(same_bits(run(*fresh, name), four), name + ": a new instance is not at 4x");
    std::printf("%s: absent Quality = off (latency %u), new instance = 4x (latency %u)\n", c.name,
                old_default.latency, four.latency);
}

}  // namespace

int main() {
    for (const Colour& c : colours()) check(c);
    if (failed != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failed);
        return 1;
    }
    std::printf("native colour quality compat: all passed\n");
    return 0;
}
