// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Modern macros as Track Finisher parameters (plan finisher.role_rack
// S1, A.8; ADR-0356 section 11):
//   - appended after `engine`, ids body/bite/smash/space, 0-200 %, default
//     100 % for a new instance, 0 % for a state that predates them;
//   - they survive a save and a load, and saving again gives the same text;
//   - the Classic state fixtures of the owner's build load with every macro
//     at 0 and the engine on Classic;
//   - the Master has none (it has no paths).
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "check.h"
#include "classic_render.h"
#include "sonora/native/finisher.h"
#include "sonora/native/state.h"

using namespace sonora::native::finisher_params;
namespace fin = sonora::finisher;

namespace {

constexpr std::uint32_t kMacros[] = {kTrackBody, kTrackBite, kTrackSmash, kTrackSpace};
const char* const kIds[] = {"body", "bite", "smash", "space"};

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

int test_descriptor() {
    auto p = fin::make_processor(fin::Variant::Track);
    const auto& d = p->descriptor();
    CHECK(d.param_count == kTrackCount && kTrackBody == kTrackEngine + 1 && kTrackSpace + 1 == kTrackRole &&
          kTrackRole + 2 == kTrackLearnSub && kTrackLearnAir + 1 == kTrackLearnTaste && kTrackLearnTaste + 1 == kTrackHicutHz);
    for (int i = 0; i < 4; ++i) {
        const auto& info = d.params[kMacros[i]];
        CHECK(std::string(info.id) == kIds[i]);
        CHECK(info.min == 0.0f && info.max == 200.0f && info.def == 100.0f && info.absent_value == 0.0f);
        CHECK(info.automatable && !info.reconfigures);
        CHECK(p->param(kMacros[i]) == 100.0f);
    }
    auto master = fin::make_processor(fin::Variant::Master);
    for (std::uint32_t i = 0; i < master->descriptor().param_count; ++i)
        for (const char* id : kIds) CHECK(std::string(master->descriptor().params[i].id) != id);
    return 0;
}

int test_state_round_trip() {
    auto a = fin::make_processor(fin::Variant::Track);
    const float values[] = {37.0f, 150.0f, 0.0f, 200.0f};
    for (int i = 0; i < 4; ++i) CHECK(a->set_param(kMacros[i], values[i]));
    a->set_param(kTrackEngine, static_cast<float>(Engine::Modern));
    const std::string saved = sonora::native::save_state(*a);
    auto b = fin::make_processor(fin::Variant::Track);
    std::string err;
    CHECK(sonora::native::load_state(*b, saved, err));
    for (int i = 0; i < 4; ++i) CHECK(b->param(kMacros[i]) == values[i]);
    CHECK(b->param(kTrackEngine) == static_cast<float>(Engine::Modern));
    CHECK(sonora::native::save_state(*b) == saved);
    return 0;
}

int test_old_state_reads_zero() {
    const std::string v2 = read_file(std::string(FINISHER_GOLDEN_DIR) + "/classic_state_track.json");
    CHECK(!v2.empty());
    auto p = fin::make_processor(fin::Variant::Track);
    std::string err;
    CHECK(sonora::native::load_state(*p, v2, err));
    CHECK(p->param(kTrackEngine) == static_cast<float>(Engine::Classic));
    for (std::uint32_t m : kMacros) CHECK(p->param(m) == 0.0f);
    return 0;
}

// The seed has no paths yet (S2 brings them): Modern at any macro value is
// still Classic's render, so the macros cannot move a mix before then.
int test_macros_inert_without_paths() {
    using namespace classic_test;
    const Planar x = make_signal(Signal::Transients, 2, static_cast<std::size_t>(0.4 * kRate));
    auto c = fin::make_processor(fin::Variant::Track);
    const Planar ref = render(*c, x);
    CHECK(!ref.empty());
    for (float v : {0.0f, 100.0f, 200.0f}) {
        auto m = fin::make_processor(fin::Variant::Track);
        m->set_param(kTrackEngine, static_cast<float>(Engine::Modern));
        for (std::uint32_t i : kMacros) m->set_param(i, v);
        CHECK(render(*m, x) == ref);
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_descriptor();
    failed += test_state_round_trip();
    failed += test_old_state_reads_zero();
    failed += test_macros_inert_without_paths();
    if (failed == 0) std::printf("test_native_finisher_path_macros: pass\n");
    return failed == 0 ? 0 : 1;
}
