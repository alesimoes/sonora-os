// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine selector and state version 3 (ADR-0356 section 11; plan
// finisher.role_rack, sections 00 and A.8):
//   - `engine` is appended, Classic | Modern, not automatable, default
//     Classic: a state without it (v1, v2) and a session value list without
//     its key (the host leaves a missing key at the port default) both run
//     Classic; Modern only when set explicitly;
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
#include <utility>
#include <vector>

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
    // The Track's macros (S1), role and paths_on (S2), learn_* (S3) and
    // learn_taste (S2b) follow the engine; the Master's role and glue (S8)
    // and loud, trim, tilt (ADR-0356 sections 16, 17) too.
    CHECK(d.state_version == 3 && (v == fin::Variant::Track ? kTrackWidthHigh : kMasterNote4Q) + 1 == d.param_count &&
          (v == fin::Variant::Track || kMasterRole == e + 1));
    CHECK(v == fin::Variant::Track ? kTrackEngine == kTrackLowCutHz + 1 : kMasterEngine == kLowCutHz + 1);
    const auto& info = d.params[e];
    CHECK(std::string(info.id) == "engine" && info.choice_count == 2);
    CHECK(std::string(info.choices[0]) == "Classic" && std::string(info.choices[1]) == "Modern");
    CHECK(!info.automatable && !info.reconfigures && info.absent_value == kClassic);
    CHECK(info.def == kClassic && p->param(e) == kClassic);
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
    const std::string classic = sonora::native::save_state(*p);
    CHECK(p->set_param(engine_of(v), kModern));
    const std::string modern = sonora::native::save_state(*p);
    CHECK(modern != classic);
    // Restoring the one value (what an undo of the switch does) gives the
    // first state back, byte for byte.
    CHECK(p->set_param(engine_of(v), kClassic));
    CHECK(sonora::native::save_state(*p) == classic);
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
    // The generic profiles come first and equal Classic's; the role profiles
    // (Track, plan finisher.role_rack S2) follow and are Modern's alone.
    CHECK(profiles == fin::modern::seed_generic_count(v) && profiles <= fin::modern::seed_profiles(v).size());
    const Planar x = make_signal(Signal::Noise, 2, static_cast<std::size_t>(0.5 * kRate));
    for (std::uint32_t i = 0; i < profiles; ++i) {
        auto c = fin::make_processor(v), m = fin::make_processor(v);
        for (Processor* p : {c.get(), m.get()}) p->set_param(kProfile, static_cast<float>(i));
        m->set_param(engine_of(v), kModern);
        const Planar a = render(*c, x), b = render(*m, x);
        if (a.empty() || a != b) std::fprintf(stderr, "Modern differs from Classic: %s profile %u\n", name(v), i);
        CHECK(!a.empty() && a == b);
    }
    return 0;
}

// What the session does on open (engine/control plugin_hosting_values.cpp
// post_values): one value per key the session stores, each by its id; a
// key it does not store stays at the port default. The owner's sessions
// store no `engine` key.
void apply_session_values(Processor& p, const std::vector<std::pair<std::string, float>>& values) {
    const auto& d = p.descriptor();
    for (const auto& [key, x] : values)
        for (std::uint32_t i = 0; i < d.param_count; ++i)
            if (key == d.params[i].id) p.set_param(i, x);
}

int test_session_values_without_engine_are_classic(fin::Variant v) {
    std::string err;
    auto ref = fin::make_processor(v);
    CHECK(sonora::native::load_state(*ref, read_file(fixture(v, "")), err));
    std::vector<std::pair<std::string, float>> values;
    for (std::uint32_t i = 0; i < ref->descriptor().param_count; ++i)
        if (i != engine_of(v)) values.emplace_back(ref->descriptor().params[i].id, ref->param(i));
    auto opened = fin::make_processor(v);
    apply_session_values(*opened, values);
    CHECK(opened->param(engine_of(v)) == kClassic);
    // The v2 fixture renders as the build before the freeze did
    // (test_classic_state), so this is the PR0 output.
    const Planar x = make_signal(Signal::Transients, 2, static_cast<std::size_t>(0.5 * kRate));
    const Planar a = render(*ref, x), b = render(*opened, x);
    CHECK(!a.empty() && a == b);

    values.emplace_back("engine", kModern);
    auto chosen = fin::make_processor(v);
    apply_session_values(*chosen, values);
    CHECK(chosen->param(engine_of(v)) == kModern);
    return 0;
}

// A switch while playing glides with the profile morph, never a jump. With
// today's identical tables the output must not move at all; once the seed
// differs, this becomes the no-click check against a step.
int test_switch_while_playing(fin::Variant v) {
    auto still = fin::make_processor(v), switched = fin::make_processor(v);
    const Planar x = make_signal(Signal::Noise, 2, static_cast<std::size_t>(0.5 * kRate));
    const Planar a = render(*still, x);
    const std::size_t n = x[0].size();
    Planar y(2, std::vector<float>(n, 0.0f));
    CHECK(switched->prepare(kRate, kBlock, 2));
    const sonora::native::Transport tr;
    for (std::size_t at = 0; at < n; at += kBlock) {
        if (at == n / 2 / kBlock * kBlock) switched->set_param(engine_of(v), kModern);
        const auto frames = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, n - at));
        const float* ip[2] = {x[0].data() + at, x[1].data() + at};
        float* op[2] = {y[0].data() + at, y[1].data() + at};
        switched->process(sonora::native::AudioBuffers{ip, op, nullptr, 2, 0, frames}, nullptr, 0, tr);
    }
    CHECK(!a.empty() && a == y);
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
        failed += test_session_values_without_engine_are_classic(v);
        failed += test_switch_while_playing(v);
    }
    if (failed == 0) std::printf("test_native_finisher_engine: pass\n");
    return failed == 0 ? 0 : 1;
}
