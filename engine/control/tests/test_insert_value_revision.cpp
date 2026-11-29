// SPDX-License-Identifier: GPL-3.0-or-later
//
// keeps_plan() (revision_kind.h): an insert's bypass, parameters and state
// name are in no plan, so a revision of them builds none, alone or with a
// mix move; one that also changes structure builds exactly one. With
// --host and --bundle the same on a real plug-in host: the bypass and the
// value are heard through the chain that was already running, and still no
// plan was built for them.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "heard_rig.h"
#include "sonora/api/state_block.h"
#include "sonora/revision_kind.h"

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

namespace {

namespace model = sonora::model;
using heard::Player;
using mix_move::Rig;
using mix_move::fs::path;

using heard::add_gain_insert;

path temp(const char* name) {
    const path d = mix_move::fs::temp_directory_path() / name;
    mix_move::fs::remove_all(d);
    return d;
}

int test_insert_values_build_no_plan() {
    model::Id insert = 0;
    Rig rig(temp("sonora_test_insert_value_plans"), 32, 200,
            [&](model::Snapshot& s) { insert = add_gain_insert(s, 3, 0.0f); });
    CHECK(rig.ok && insert != 0);
    CHECK(rig.roll());
    CHECK(rig.sync());
    const uint64_t before = rig.plans();
    for (int i = 0; i < 50; ++i) {
        CHECK(rig.apply(model::Operation{model::SetInsertBypass{insert, i % 2 == 0}}));
        CHECK(rig.apply(model::Operation{
            model::SetInsertParams{insert, {{"gain", -0.5f * static_cast<float>(i)}}}}));
    }
    CHECK(rig.apply(model::Operation{model::SetInsertState{insert, std::nullopt}}));
    model::Compound both;
    both.ops.emplace_back(mix_move::set_mix(rig.start, 4, -3.0f, 0.5f));
    both.ops.emplace_back(model::SetInsertBypass{insert, false});
    CHECK(rig.apply(model::Operation{both}));
    CHECK(rig.sync());
    std::printf("101 insert values and a compound with a mix move on 32x200 rolling: "
                "%llu plans built\n",
                static_cast<unsigned long long>(rig.plans() - before));
    CHECK(rig.plans() == before);
    CHECK(rig.session.transport().state() == sonora::TransportState::Rolling);

    // Out of the chain is structure: the plan loses its chain node.
    CHECK(rig.apply(model::Operation{model::SetInsertActive{insert, false}}));
    CHECK(rig.sync());
    CHECK(rig.plans() == before + 1);
    // And one structural member makes the whole compound a build.
    model::Compound mixed;
    mixed.ops.emplace_back(model::SetInsertBypass{insert, true});
    mixed.ops.emplace_back(model::SetInsertActive{insert, true});
    CHECK(rig.apply(model::Operation{mixed}));
    CHECK(rig.sync());
    CHECK(rig.plans() == before + 2);
    return 0;
}

// --- on a real host --------------------------------------------------------

struct Args {
    std::string host;
    // The test plug-in with a latency port and a gain in dB, instead of
    // the linear one.
    bool latency = false;
    std::vector<std::string> bundles;
};

uint32_t misses(Rig& rig) { return rig.engine->state().track(0).inserts[0].misses; }

// `blocks` in a row below `level` with no block of the chain's missed in
// them: silence the plug-in made, not a host that was late.
bool quiet_run(Rig& rig, Player& play, float level, int blocks) {
    int run = 0;
    uint32_t missed = misses(rig);
    for (int n = 0; n < 4000 && run < blocks; ++n) {
        if (!play.block()) return false;
        const uint32_t now = misses(rig);
        run = heard::peak(play.left) < level && now == missed ? run + 1 : 0;
        missed = now;
    }
    return run >= blocks;
}

int test_hosted_values_heard_without_a_plan(const Args& a) {
    sonora::EngineControlServer::Options opts;
    opts.plugin_host = a.host;
    opts.plugin_bundles = a.bundles;
    opts.plugin_scan_at_start = false;
    model::Id insert = 0;
    // 40 s of source: the whole test plays well inside it. The plug-in
    // with no latency port: the host's read of one races its run() under
    // TSan, whose report costs the host its blocks.
    Rig rig(temp("sonora_test_insert_value_hosted"), 1, 8000,
            [&](model::Snapshot& s) {
                insert = a.latency ? add_gain_insert(s, 0, -90.0f)
                                   : add_gain_insert(s, 0, 0.0f, heard::kLinearGainPlugin);
            },
            0, opts);
    CHECK(rig.ok && insert != 0);
    Player play(rig, true);
    // The host up and the playing plan binding its chain: the track then
    // reports the chain's latency.
    const auto bound = [&](Player&) {
        const auto t = rig.engine->state().track(0);
        return (t.inserts[0].flags & sonora::api::kInsertRunning) != 0 && t.latency_frames != 0;
    };
    CHECK(play.until(bound, 8000) > 0);
    CHECK(rig.roll());
    const float loud = 0.25f * heard::kSourcePeak;
    const float quiet = 0.01f * heard::kSourcePeak;
    const auto is_loud = [&](Player& p) { return heard::peak(p.left) > loud; };

    // Seeded at a gain of 0.
    CHECK(quiet_run(rig, play, quiet, 16));
    CHECK(rig.sync());
    const uint64_t before = rig.plans();

    CHECK(rig.apply(model::Operation{model::SetInsertBypass{insert, true}}));
    const int bypassed = play.until(is_loud, 2000);
    CHECK(bypassed > 0);
    CHECK(rig.apply(model::Operation{model::SetInsertBypass{insert, false}}));
    CHECK(quiet_run(rig, play, quiet, 16));
    CHECK(rig.apply(model::Operation{model::SetInsertParams{insert, {{"gain", a.latency ? 0.0f : 1.0f}}}}));
    const int raised = play.until(is_loud, 2000);
    CHECK(raised > 0);
    CHECK(rig.sync());
    std::printf("hosted: bypass heard %d blocks after its reply, the value %d; %llu plans built\n",
                bypassed, raised, static_cast<unsigned long long>(rig.plans() - before));
    CHECK(rig.plans() == before);
    CHECK(rig.session.playback_misses() == 0);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    Args a;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (std::strcmp(argv[i], "--host") == 0) a.host = argv[i + 1];
        else if (std::strcmp(argv[i], "--bundle") == 0) a.bundles.push_back(argv[i + 1]);
        else if (std::strcmp(argv[i], "--plugin") == 0) a.latency = std::strcmp(argv[i + 1], "latency") == 0;
    }
    const int failed = a.host.empty() ? test_insert_values_build_no_plan()
                                      : test_hosted_values_heard_without_a_plan(a);
    if (failed != 0) return 1;
    std::printf("insert-value revisions: ok\n");
    return 0;
}
