// SPDX-License-Identifier: GPL-3.0-or-later
//
// The profile-pro contract (ADR-0356): the parameter ids, ranges and
// defaults the later slices build on, the state version, and an old state
// that must keep sounding as it did.
//   1. level_match (both variants) and ceiling_dbtp (Master) exist, appended,
//      with the ids, ranges and defaults of the ADR; no index moved;
//   2. both descriptors are state version 2;
//   3. a version-1 state (written before them) loads with level_match OFF
//      and the other values it names; a fresh instance has it ON;
//   4. a version-2 state round-trips;
//   5. a track profile file may still carry `side` (ignored), and the
//      embedded track data no longer does; the master's `side` stays required.
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "sonora/finisher/processor.h"
#include "sonora/finisher/profile.h"
#include "sonora/native/finisher.h"
#include "sonora/native/state.h"

using namespace sonora::native;
using namespace sonora::native::finisher_params;
namespace fin = sonora::finisher;

namespace {

int index_of(const Processor& p, const std::string& id) {
    const Descriptor& d = p.descriptor();
    for (std::uint32_t i = 0; i < d.param_count; ++i)
        if (id == d.params[i].id) return static_cast<int>(i);
    return -1;
}

int test_ids_and_defaults() {
    auto m = fin::make_processor(fin::Variant::Master);
    auto t = fin::make_processor(fin::Variant::Track);
    // Appended: nothing before them moved.
    CHECK(index_of(*m, "quality") == static_cast<int>(kQuality));
    CHECK(index_of(*m, "level_match") == static_cast<int>(kLevelMatch) && kLevelMatch == kQuality + 1);
    CHECK(index_of(*m, "ceiling_dbtp") == static_cast<int>(kCeilingDbtp) && kCeilingDbtp == kQuality + 2);
    CHECK(index_of(*t, "profile") == static_cast<int>(kProfile));
    CHECK(index_of(*t, "level_match") == static_cast<int>(kTrackLevelMatch) && kTrackLevelMatch == kCommonCount);
    CHECK(index_of(*t, "ceiling_dbtp") < 0);
    CHECK(m->descriptor().param_count == kMasterCount && t->descriptor().param_count == kTrackCount);
    for (const Processor* p : {m.get(), t.get()}) {
        const auto at = static_cast<std::uint32_t>(index_of(*p, "level_match"));
        const ParamInfo& lm = p->descriptor().params[at];
        CHECK(lm.unit == Unit::Toggle && lm.min == 0.0f && lm.max == 1.0f && lm.def == 1.0f);
        CHECK(p->param(at) == 1.0f);
    }
    // Two toggles must not read alike on the panel (ADR-0356 decision 7).
    for (const Processor* p : {m.get(), t.get()}) {
        const Descriptor& d = p->descriptor();
        CHECK(std::string(d.params[index_of(*p, "match")].name) == "A/B match");
        CHECK(std::string(d.params[index_of(*p, "level_match")].name) == "Level match");
    }
    const ParamInfo& c = m->descriptor().params[kCeilingDbtp];
    CHECK(c.unit == Unit::Decibel && c.min == -3.0f && c.max == 0.0f && c.def == -1.0f);
    CHECK(m->param(kCeilingDbtp) == -1.0f);
    // The existing controls keep their defaults: a new instance sounds as it did.
    CHECK(m->param(kMatch) == 0.0f && m->param(kGuard) == 1.0f && m->param(kCeiling) == -0.3f);
    // State version 3 since ADR-0356 section 11 (the `engine` selector).
    CHECK(m->descriptor().state_version == 3 && t->descriptor().state_version == 3);
    return 0;
}

const char* kOldTrack = R"({"processor": "org.sonora.finisher_track", "state_version": 1, "params": {"depth": 80}})";

// ADR-0356 section 10: the Low Cut, appended after everything, on at 30 Hz
// for a new instance AND for a state that predates it (owner 2026-12-08).
int test_low_cut() {
    std::string err;
    auto m = fin::make_processor(fin::Variant::Master);
    auto t = fin::make_processor(fin::Variant::Track);
    CHECK(kLowCut == kCeilingDbtp + 1 && kLowCutHz == kLowCut + 1 && kMasterEngine == kLowCutHz + 1 &&
          kMasterRole == kMasterEngine + 1 && kMasterGlue == kMasterRole + 1 && kMasterLoud == kMasterGlue + 1 &&
          kMasterTrim == kMasterLoud + 1 && kMasterTilt == kMasterTrim + 1 && kMasterCount == kMasterTilt + 1);
    CHECK(kTrackLowCut == kTrackLevelMatch + 1 && kTrackLowCutHz == kTrackLowCut + 1);
    CHECK(index_of(*m, "low_cut") == static_cast<int>(kLowCut));
    CHECK(index_of(*m, "low_cut_hz") == static_cast<int>(kLowCutHz));
    CHECK(index_of(*t, "low_cut") == static_cast<int>(kTrackLowCut));
    CHECK(index_of(*t, "low_cut_hz") == static_cast<int>(kTrackLowCutHz));
    for (const Processor* p : {m.get(), t.get()}) {
        const ParamInfo& sw = p->descriptor().params[index_of(*p, "low_cut")];
        const ParamInfo& hz = p->descriptor().params[index_of(*p, "low_cut_hz")];
        CHECK(sw.unit == Unit::Toggle && sw.def == 1.0f);
        CHECK(hz.unit == Unit::Hertz && hz.min == 20.0f && hz.max == 120.0f && hz.def == 30.0f);
    }
    auto om = fin::make_processor(fin::Variant::Master);
    CHECK(load_state(*om, R"({"processor": "org.sonora.finisher", "state_version": 2, "params": {"depth": 70}})", err));
    CHECK(om->param(kLowCut) == 1.0f && om->param(kLowCutHz) == 30.0f);
    auto ot = fin::make_processor(fin::Variant::Track);
    CHECK(load_state(*ot, kOldTrack, err));
    CHECK(ot->param(kTrackLowCut) == 1.0f && ot->param(kTrackLowCutHz) == 30.0f);
    return 0;
}

const char* kOldMaster =
    R"({"processor": "org.sonora.finisher", "state_version": 1, "params": {"depth": 80, "match": 1, "ceiling": -1.5}})";

int test_old_state_loads_with_level_match_off() {
    std::string err;
    auto m = fin::make_processor(fin::Variant::Master);
    CHECK(load_state(*m, kOldMaster, err));
    CHECK(m->param(kLevelMatch) == 0.0f);
    CHECK(m->param(kDepth) == 80.0f && m->param(kMatch) == 1.0f && m->param(kCeiling) == -1.5f);
    // The ceiling it ran with is kept (ADR-0356 decision 12), clamped to -3..0.
    CHECK(m->param(kCeilingDbtp) == -1.5f);
    for (auto [saved, expect] : {std::pair<float, float>{-3.0f, -3.0f}, {-6.0f, -3.0f}, {0.0f, 0.0f}}) {
        auto o = fin::make_processor(fin::Variant::Master);
        const std::string text =
            std::string(R"({"processor": "org.sonora.finisher", "state_version": 1, "params": {"ceiling": )") +
            std::to_string(saved) + "}}";
        CHECK(load_state(*o, text, err));
        CHECK(o->param(kCeilingDbtp) == expect);
    }
    auto none = fin::make_processor(fin::Variant::Master);
    CHECK(load_state(*none, R"({"processor": "org.sonora.finisher", "state_version": 1, "params": {}})", err));
    CHECK(none->param(kCeilingDbtp) == -0.3f);  // the old default ceiling
    auto t = fin::make_processor(fin::Variant::Track);
    CHECK(load_state(*t, kOldTrack, err));
    CHECK(t->param(kTrackLevelMatch) == 0.0f && t->param(kDepth) == 80.0f);
    // A state of version 2 that names it holds what it says, ON included.
    auto n = fin::make_processor(fin::Variant::Master);
    CHECK(load_state(*n,
                     R"({"processor": "org.sonora.finisher", "state_version": 2, "params": {"level_match": 1, "ceiling_dbtp": -2}})",
                     err));
    CHECK(n->param(kLevelMatch) == 1.0f && n->param(kCeilingDbtp) == -2.0f);
    // A newer state is still refused.
    CHECK(!load_state(*n, R"({"processor": "org.sonora.finisher", "state_version": 4, "params": {}})", err));
    return 0;
}

int test_state_round_trip() {
    std::string err;
    for (fin::Variant v : {fin::Variant::Master, fin::Variant::Track}) {
        auto a = fin::make_processor(v);
        const std::uint32_t lm = v == fin::Variant::Master ? kLevelMatch : kTrackLevelMatch;
        CHECK(a->set_param(lm, 0.0f));
        if (v == fin::Variant::Master) CHECK(a->set_param(kCeilingDbtp, -2.5f));
        const std::string text = save_state(*a);
        CHECK(text.find("\"state_version\":3") != std::string::npos ||
              text.find("\"state_version\": 3") != std::string::npos);
        auto b = fin::make_processor(v);
        CHECK(load_state(*b, text, err));
        CHECK(b->param(lm) == 0.0f);
        if (v == fin::Variant::Master) CHECK(b->param(kCeilingDbtp) == -2.5f);
    }
    return 0;
}

const char* kTrackNoSide = R"({"schema": 1, "scope": "track", "profiles": [{
  "id": "x", "name": {"en": "X", "pt": "X"}, "source": "test",
  "spectrum": {"hz": [100, 1000], "db": [0, -6]},
  "band_hz": [50, 8000], "tonal": 0.8, "air_max_db": 2,
  "dynamics": {"threshold_db": 4, "ratio": 2, "attack_ms": 20, "release_ms": 200, "max_gr_db": 4}}]})";

std::string with_scope(std::string s, const char* scope) {
    s.replace(s.find("\"track\""), 7, std::string("\"") + scope + "\"");
    return s;
}

int test_side_field() {
    std::vector<fin::Profile> set, with;
    std::string error;
    CHECK(fin::parse_profiles(kTrackNoSide, set, error));
    // An old track file with `side` loads, and the curve does not reach the profile.
    std::string old = kTrackNoSide;
    old.insert(old.find("\"band_hz\""), "\"side\": {\"hz\": [100, 1000], \"db\": [-20, -10]},\n  ");
    CHECK(fin::parse_profiles(old, with, error));
    CHECK(with[0].rt.side_db == set[0].rt.side_db);
    // The master's width stage steers to it: still required there.
    CHECK(!fin::parse_profiles(with_scope(kTrackNoSide, "master"), set, error));
    CHECK(error.find("side") != std::string::npos);
    CHECK(fin::parse_profiles(with_scope(old, "master"), set, error));
    // The shipped track data has dropped it; the master's keeps it.
    CHECK(std::string(fin::embedded_profiles_json(fin::Variant::Track)).find("\"side\"") == std::string::npos);
    CHECK(std::string(fin::embedded_profiles_json(fin::Variant::Master)).find("\"side\"") != std::string::npos);
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    r = r != 0 ? r : test_ids_and_defaults();
    r = r != 0 ? r : test_old_state_loads_with_level_match_off();
    r = r != 0 ? r : test_state_round_trip();
    r = r != 0 ? r : test_side_field();
    r = r != 0 ? r : test_low_cut();
    if (r == 0) std::printf("test_native_finisher_contract: pass\n");
    return r;
}
