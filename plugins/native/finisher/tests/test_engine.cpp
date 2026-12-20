// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine selector and state version 3 (ADR-0356 section 11; plan
// finisher.role_rack, sections 00 and A.8):
//   - `engine` is appended, Classic | Modern, not automatable; a new
//     instance is Modern, a state without it (v1, v2) is Classic;
//   - a v3 state saved as Classic loads and renders as the v2 state it
//     came from;
//   - a switch is one parameter: its undo is restoring that one value, so
//     the states either side differ in `engine` alone;
//   - a state from a newer version is refused, as this one is by a
//     version-2 build (the SDK's rule): never a silent half-load;
//   - each engine reads its own data;
//   - PLACEHOLDER EQUIVALENCE: Modern renders bit-identical to Classic
//     today, because the Modern stages do not exist yet and the seed equals
//     the Classic copy. When the Modern work changes the seed or adds a
//     stage, this check fails on purpose: replace it with the Modern tests,
//     never loosen it into a tolerance.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "check.h"
#include "classic_render.h"
#include "sonora/finisher/modern/seed.h"
#include "sonora/finisher/profile.h"
#include "sonora/native/finisher.h"
#include "sonora/native/state.h"

using namespace classic_test;
using namespace sonora::native::finisher_params;
namespace fin = sonora::finisher;
using sonora::native::Processor;

namespace {

constexpr float kClassic = static_cast<float>(Engine::Classic);
constexpr float kModern = static_cast<float>(Engine::Modern);

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

const char* name(fin::Variant v) { return v == fin::Variant::Track ? "track" : "master"; }
std::uint32_t engine_of(fin::Variant v) { return v == fin::Variant::Track ? kTrackEngine : kMasterEngine; }

int test_descriptor(fin::Variant v) {
    auto p = fin::make_processor(v);
    const auto& d = p->descriptor();
    const std::uint32_t e = engine_of(v);
    CHECK(d.state_version == 3 && e + 1 == d.param_count);
    CHECK(v == fin::Variant::Track ? kTrackEngine == kTrackLowCutHz + 1 : kMasterEngine == kLowCutHz + 1);
    const auto& info = d.params[e];
    CHECK(std::string(info.id) == "engine" && info.choice_count == 2);
    CHECK(std::string(info.choices[0]) == "Classic" && std::string(info.choices[1]) == "Modern");
    CHECK(!info.automatable && !info.reconfigures && info.absent_value == kClassic);
    CHECK(p->param(e) == kModern);
    return 0;
}

int test_old_states_are_classic(fin::Variant v) {
    std::string err;
    auto p = fin::make_processor(v);
    const std::string head = std::string(R"({"processor": ")") + p->descriptor().id + R"(", "state_version": )";
    for (const char* ver : {"1", "2"}) {
        auto q = fin::make_processor(v);
        CHECK(sonora::native::load_state(*q, head + ver + R"(, "params": {"depth": 70}})", err));
        CHECK(q->param(engine_of(v)) == kClassic);
    }
    // Newer than this build: refused, as a version-2 build refuses a v3 state.
    CHECK(!sonora::native::load_state(*p, head + R"(4, "params": {}})", err));
    return 0;
}

std::string fixture(fin::Variant v, const char* suffix) {
    return std::string(FINISHER_GOLDEN_DIR) + "/classic_state_" + name(v) + suffix + ".json";
}

int test_v3_classic_is_the_v2_state(fin::Variant v) {
    std::string err;
    auto from_v2 = fin::make_processor(v), from_v3 = fin::make_processor(v);
    CHECK(sonora::native::load_state(*from_v2, read_file(fixture(v, "")), err));
    CHECK(sonora::native::load_state(*from_v3, read_file(fixture(v, "_v3")), err));
    CHECK(from_v3->param(engine_of(v)) == kClassic);
    for (std::uint32_t i = 0; i < from_v2->descriptor().param_count; ++i) CHECK(from_v2->param(i) == from_v3->param(i));
    const Planar x = make_signal(Signal::Transients, 2, static_cast<std::size_t>(0.5 * kRate));
    const Planar a = render(*from_v2, x), b = render(*from_v3, x);
    CHECK(!a.empty() && a == b);
    return 0;
}

int test_switch_is_one_value(fin::Variant v) {
    auto p = fin::make_processor(v);
    const std::string modern = sonora::native::save_state(*p);
    CHECK(p->set_param(engine_of(v), kClassic));
    const std::string classic = sonora::native::save_state(*p);
    CHECK(modern != classic);
    // Restoring the one value (what an undo of the switch does) gives the
    // first state back, byte for byte.
    CHECK(p->set_param(engine_of(v), kModern));
    CHECK(sonora::native::save_state(*p) == modern);
    return 0;
}

int test_each_engine_reads_its_own_data(fin::Variant v) {
    const std::string seed = read_file(std::string(FINISHER_DATA_DIR) + "/profiles_" + name(v) + ".json");
    CHECK(!seed.empty() && std::string(fin::modern::seed_profiles_json(v)) == seed);
    CHECK(fin::modern::seed_profiles_json(v).data() != fin::embedded_profiles_json(v).data());
    CHECK(!fin::modern::seed_profiles(v).empty());
    return 0;
}

int test_placeholder_modern_equals_classic(fin::Variant v) {
    const std::uint32_t profiles = static_cast<std::uint32_t>(fin::factory_profiles(v).size());
    CHECK(profiles == fin::modern::seed_profiles(v).size());
    const Planar x = make_signal(Signal::Noise, 2, static_cast<std::size_t>(0.5 * kRate));
    for (std::uint32_t i = 0; i < profiles; ++i) {
        auto c = fin::make_processor(v), m = fin::make_processor(v);
        for (Processor* p : {c.get(), m.get()}) p->set_param(kProfile, static_cast<float>(i));
        c->set_param(engine_of(v), kClassic);
        const Planar a = render(*c, x), b = render(*m, x);
        if (a.empty() || a != b) std::fprintf(stderr, "Modern differs from Classic: %s profile %u\n", name(v), i);
        CHECK(!a.empty() && a == b);
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    for (fin::Variant v : {fin::Variant::Track, fin::Variant::Master}) {
        failed += test_descriptor(v);
        failed += test_old_states_are_classic(v);
        failed += test_v3_classic_is_the_v2_state(v);
        failed += test_switch_is_one_value(v);
        failed += test_each_engine_reads_its_own_data(v);
        failed += test_placeholder_modern_equals_classic(v);
    }
    if (failed == 0) std::printf("test_native_finisher_engine: pass\n");
    return failed == 0 ? 0 : 1;
}
