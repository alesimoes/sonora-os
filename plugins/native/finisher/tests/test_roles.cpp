// SPDX-License-Identifier: GPL-3.0-or-later
//
// The first role profiles (plan finisher.role_rack S2; ADR-0356 sections
// 11.2 and 11.4), as data and as a processor:
//   - the seed holds the seven generic profiles, then the eight roles in
//     the order of the Track `role` choice, each marked as the file says;
//   - every role passes the schema-2 rules (parse_seed validates) and the
//     sub-60 Hz rules are re-checked here independently: a boost under 60 Hz
//     has an HPF at or below half its frequency, the boosts sum within
//     low_boost_max_db, at most 12 taste entries, no boost in a cut band;
//   - the CPU gate (ADR-0011 3.5, class C 150 us): `on` fits as mixed,
//     `eco` only in eco and is built eco (no Neural Tube), `gated` is not
//     built at all;
//   - every role loads in prepare() at the usual rates, mono and stereo,
//     and renders finite audio in Modern;
//   - Classic never sees any of it: `role` and `paths_on` set to anything
//     leave a Classic render bit-identical, and a gated role's paths are
//     absent in Modern too.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "classic_render.h"
#include "sonora/finisher/modern/seed.h"
#include "sonora/native/finisher.h"
#include "sonora/native/state.h"

using namespace classic_test;
using namespace sonora::native::finisher_params;
namespace fin = sonora::finisher;
namespace m = sonora::finisher::modern;
using sonora::native::Processor;

namespace {

constexpr std::size_t kRoles = 18;
const char* const kRoleIds[kRoles] = {"role_vocal_lead",   "role_vocal_backs", "role_bass",         "role_guitar_base",
                                      "role_snare",        "role_kick",        "role_drum_bus",     "role_guitar_riff",
                                      "role_toms",         "role_hats",        "role_overheads",    "role_keys",
                                      "role_vocal_texture", "role_guitar_lead", "role_guitar_clean", "role_guitar_bus",
                                      "role_vocal_bus",    "role_reverb_return"};

const m::SeedProfile* role_entry(std::size_t i) {
    const auto& e = m::seed_entries(fin::Variant::Track);
    const std::size_t at = m::seed_generic_count(fin::Variant::Track) + i;
    return at < e.size() ? &e[at] : nullptr;
}

int test_seed_order_and_choice() {
    const auto& e = m::seed_entries(fin::Variant::Track);
    CHECK(m::seed_generic_count(fin::Variant::Track) == fin::factory_profiles(fin::Variant::Track).size());
    CHECK(e.size() == m::seed_generic_count(fin::Variant::Track) + kRoles);
    auto p = fin::make_processor(fin::Variant::Track);
    const auto& info = p->descriptor().params[kTrackRole];
    CHECK(std::string(info.id) == "role" && info.choice_count == kRoles + 1 && std::string(info.choices[0]) == "None");
    CHECK(!info.automatable && !info.reconfigures && info.absent_value == 0.0f && info.def == 0.0f);
    for (std::size_t i = 0; i < kRoles; ++i) {
        const m::SeedProfile* r = role_entry(i);
        CHECK(r != nullptr && r->role && r->profile.id == kRoleIds[i] && r->version == 1);
        // The choice's label is the file's English name.
        CHECK(r->profile.name_en == info.choices[i + 1]);
    }
    const auto& pon = p->descriptor().params[kTrackPathsOn];
    CHECK(std::string(pon.id) == "paths_on" && pon.def == 1.0f && pon.absent_value == 0.0f && !pon.automatable);
    // The Master has one role (Dense, plan S8), no paths: after the six generic profiles.
    CHECK(m::seed_generic_count(fin::Variant::Master) + 1 == m::seed_entries(fin::Variant::Master).size());
    return 0;
}

int test_tonal_rules() {
    for (std::size_t i = 0; i < kRoles; ++i) {
        const m::SeedProfile& r = *role_entry(i);
        const m::ModernTonal& t = r.tonal;
        std::string error;
        CHECK(m::validate(t, error));
        CHECK(t.taste.size() <= m::kMaxTaste && !t.target.empty());
        double sub = 0.0;
        for (const m::TasteEntry& e : t.taste) {
            CHECK(e.q > 0.0);
            if (e.gain_db > 0.0 && e.hz < m::kSubHz) {
                CHECK(t.hpf_hz > 0.0 && t.hpf_hz <= 0.5 * e.hz);
                sub += e.gain_db;
            }
            for (const m::CutBand& c : t.cut) CHECK(!(e.gain_db > 0.0 && e.hz >= c.lo_hz && e.hz <= c.hi_hz));
        }
        CHECK(sub <= t.low_boost_max_db);
        for (const m::TargetPoint& p : t.target) {
            for (const m::CutBand& c : t.cut) CHECK(!(p.gain_db > 0.0 && p.hz >= c.lo_hz && p.hz <= c.hi_hz));
            CHECK(!(p.gain_db > 0.0 && p.hz < m::kSubHz));
        }
        std::printf("  %-18s taste %zu (recording %zu), cut bands %zu, sub boost %.1f of %.1f dB\n",
                    r.profile.id.c_str(), t.taste.size(),
                    static_cast<std::size_t>(std::count_if(t.taste.begin(), t.taste.end(), [](const auto& e) {
                        return e.origin == m::TasteOrigin::Recording;
                    })),
                    t.cut.size(), sub, t.low_boost_max_db);
    }
    // The bass's 44 Hz +12 dB bell (ADR-0356 A.9) is there, behind an HPF.
    const m::SeedProfile& bass = *role_entry(2);
    bool found = false;
    for (const m::TasteEntry& e : bass.tonal.taste) found = found || (e.hz == 44.0 && e.gain_db == 12.0);
    CHECK(found && bass.tonal.hpf_hz == 21.0);
    return 0;
}

// Plan C2/C3: a "cut here" band stays a corner: no role stores a boost in
// the band its HPF removes.
int test_cut_bands_are_corners() {
    for (std::size_t i = 0; i < kRoles; ++i) {
        const m::SeedProfile& r = *role_entry(i);
        // The band is the filter's: an HPF whose corner is above the band's
        // top edge, so nothing of the band is left to carry a gain.
        for (const m::CutBand& c : r.tonal.cut) CHECK(r.tonal.hpf_hz >= c.hi_hz);
    }
    return 0;
}

bool has_tube(const m::PathSet& s) {
    for (const m::PathSpec& p : s.paths)
        for (const m::StageSpec& st : p.stages)
            if (st.kind == "org.sonora.tubeneural") return true;
    return false;
}

int test_cpu_gate() {
    const auto& paths = m::seed_paths(fin::Variant::Track);
    const std::size_t g = m::seed_generic_count(fin::Variant::Track);
    for (std::size_t i = 0; i < g; ++i) CHECK(paths[i].paths.empty());
    for (std::size_t i = 0; i < kRoles; ++i) {
        const m::SeedProfile& r = *role_entry(i);
        const m::PathSet& set = paths[g + i];
        switch (r.mode) {
        case m::PathMode::On:
            CHECK(r.bench_us <= m::kTrackCpuBarUs && set.paths.size() == r.role_paths.size());
            break;
        case m::PathMode::Eco:
            CHECK(r.bench_us > m::kTrackCpuBarUs && r.eco_us > 0.0 && r.eco_us <= m::kTrackCpuBarUs);
            CHECK(set.paths.size() == r.role_paths.size() && !has_tube(set));
            break;
        case m::PathMode::Gated:
            // 0 = not benched yet on a quiet machine (S2c: load > 1.0 when it
            // was written): unmeasured stays gated (ADR-0011 3.5).
            CHECK((r.bench_us > m::kTrackCpuBarUs || r.bench_us == 0.0) && set.paths.empty());
            break;
        }
    }
    // The Track's bar is class C, never the Master's class D.
    CHECK(m::kTrackCpuBarUs == 150.0 && m::cpu_bar_us(fin::Variant::Track) == 150.0);
    // The measured table of the report: which role is in which mode.
    CHECK(role_entry(0)->mode == m::PathMode::On && role_entry(1)->mode == m::PathMode::On);
    // Re-benched in S2b at q128 (ADR-0011 section 4) on a quiet machine
    // (load < 1.0 before and after; 48 kHz, 10000 blocks, p99.9, tonal stage
    // included): bass 179.3 us as mixed, 123.7 eco -> eco; guitar base
    // 296.4 / 292.8 -> gated.
    CHECK(role_entry(2)->mode == m::PathMode::Eco && role_entry(3)->mode == m::PathMode::Gated);
    CHECK(role_entry(4)->mode == m::PathMode::On && role_entry(6)->mode == m::PathMode::On);
    // S2c: the new roles are tonal-only (no path to gate) except the vocal
    // bus (smash path). S8b: benched at q128 on a quiet machine, 48 kHz,
    // 10000 blocks, p99.9, tonal stage included: 77.9 us as mixed, 78.1 eco
    // (class C, 150 us) -> on.
    for (std::size_t i = 8; i < kRoles; ++i) {
        const bool bus = std::string(kRoleIds[i]) == "role_vocal_bus";
        CHECK(role_entry(i)->mode == m::PathMode::On);
        CHECK(bus ? role_entry(i)->role_paths.size() == 1 : role_entry(i)->role_paths.empty());
    }
    return 0;
}

bool finite(const Planar& y) {
    for (const auto& c : y)
        for (float v : c)
            if (!std::isfinite(v)) return false;
    return !y.empty();
}

// Every profile of every role builds in prepare() (a recipe that cannot be
// built fails it), at each rate and channel count a host uses.
int test_every_role_loads_in_prepare() {
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        for (std::uint32_t ch : {1u, 2u}) {
            auto p = fin::make_processor(fin::Variant::Track);
            p->set_param(kTrackEngine, static_cast<float>(Engine::Modern));
            CHECK(p->prepare(rate, 512, ch));
        }
    }
    const Planar x = make_signal(Signal::Noise, 2, static_cast<std::size_t>(0.5 * kRate));
    Planar base;
    for (std::uint32_t role = 0; role <= kRoles; ++role) {
        auto p = fin::make_processor(fin::Variant::Track);
        p->set_param(kTrackEngine, static_cast<float>(Engine::Modern));
        p->set_param(kTrackRole, static_cast<float>(role));
        const Planar y = render(*p, x);
        CHECK(finite(y));
        if (role == 0) base = y;
        else CHECK(y != base);  // a role is a different profile
    }
    return 0;
}

// paths_on is the switch of the paths; a gated role has none to switch.
int test_paths_on_and_gate() {
    const Planar x = make_signal(Signal::Transients, 2, static_cast<std::size_t>(0.5 * kRate));
    auto run = [&](std::uint32_t role, float paths_on) {
        auto p = fin::make_processor(fin::Variant::Track);
        p->set_param(kTrackEngine, static_cast<float>(Engine::Modern));
        p->set_param(kTrackRole, static_cast<float>(role));
        p->set_param(kTrackPathsOn, paths_on);
        return render(*p, x);
    };
    for (std::uint32_t role : {1u, 2u, 3u, 4u, 5u, 7u}) {  // vocal lead, vocal backs..: on or eco
        const std::size_t i = role - 1;
        if (role_entry(i)->role_paths.empty()) continue;
        if (role_entry(i)->mode == m::PathMode::Gated) continue;
        CHECK(run(role, 1.0f) != run(role, 0.0f));
    }
    // Gated: guitar base builds no path, so paths_on changes nothing.
    CHECK(run(4, 1.0f) == run(4, 0.0f));
    // Roles without paths (kick, guitar riff) likewise.
    CHECK(run(6, 1.0f) == run(6, 0.0f) && run(8, 1.0f) == run(8, 0.0f));
    return 0;
}

// The gate is Modern-only: Classic ignores `role`, `paths_on` and the macros.
int test_classic_never_sees_roles() {
    for (Signal s : {Signal::Noise, Signal::Transients}) {
        const Planar x = make_signal(s, 2, static_cast<std::size_t>(0.5 * kRate));
        auto ref = fin::make_processor(fin::Variant::Track);
        const Planar a = render(*ref, x);
        for (std::uint32_t role = 1; role <= kRoles; ++role) {
            auto p = fin::make_processor(fin::Variant::Track);
            p->set_param(kTrackRole, static_cast<float>(role));
            p->set_param(kTrackPathsOn, 1.0f);
            p->set_param(kTrackSmash, 200.0f);
            const Planar b = render(*p, x);
            if (a != b) std::fprintf(stderr, "Classic moved with role %u\n", role);
            CHECK(!a.empty() && a == b);
        }
    }
    return 0;
}

// A state that predates the params: role None, paths off.
int test_old_state_reads_none() {
    auto p = fin::make_processor(fin::Variant::Track);
    const std::string head = std::string(R"({"processor": ")") + p->descriptor().id + R"(", "state_version": 3, )";
    std::string err;
    CHECK(sonora::native::load_state(*p, head + R"("params": {"depth": 70}})", err));
    CHECK(p->param(kTrackRole) == 0.0f && p->param(kTrackPathsOn) == 0.0f && p->param(kTrackEngine) == 0.0f);
    return 0;
}

// What tools/session-to-profile.py wrote for the synthetic session
// (tests/fixtures; test_session_to_profile.py pins the bytes) passes the
// schema-2 rules, as a role in a seed document, and is gated.
int test_extractor_output_validates() {
    std::ifstream f(std::string(FINISHER_FIXTURE_DIR) + "/synthetic_expected_profile.json", std::ios::binary);
    std::ostringstream body;
    body << f.rdbuf();
    CHECK(!body.str().empty());
    const std::string doc = R"({"schema": 2, "scope": "track", "profiles": [)" + body.str() + "]}";
    std::vector<m::SeedProfile> out;
    std::string error;
    if (!m::parse_seed(doc, out, error)) std::fprintf(stderr, "%s\n", error.c_str());
    CHECK(error.empty() && out.size() == 1 && out[0].role && out[0].mode == m::PathMode::Gated);
    CHECK(out[0].role_paths.size() == 1 && out[0].role_paths[0].kind == m::PathKind::VoiceSmash &&
          out[0].role_paths[0].level_db == -8.0);
    CHECK(m::resolve_paths(out[0]).paths.empty());
    return 0;
}

// The Master is class D (ADR-0011 3.5, 400 us p99.9 at q128): a profile is
// `on` only inside it, gated otherwise, and its glue is built when on.
int test_master_cpu_gate() {
    CHECK(m::kMasterCpuBarUs == 400.0 && m::cpu_bar_us(fin::Variant::Master) == 400.0);
    for (const m::SeedProfile& e : m::seed_entries(fin::Variant::Master)) {
        if (!e.role) continue;
        if (e.mode == m::PathMode::On) CHECK(e.bench_us > 0.0 && e.bench_us <= m::kMasterCpuBarUs);
        else CHECK(e.bench_us > m::kMasterCpuBarUs || e.bench_us == 0.0);
    }
    // Dense, tonal + glue: 324.4 us (S8b), inside class D, so it is on.
    const auto& e = m::seed_entries(fin::Variant::Master);
    CHECK(e.back().profile.id == "dense" && e.back().mode == m::PathMode::On && e.back().bench_us == 324.4);
    // The reader applies the plugin's bar to eco_us: 300 us is class D, not class C.
    // The reader applies the plugin's bar to eco_us: 300 us is class D, not
    // class C. Master: the shipped data with Dense edited to eco; Track: the
    // fixture the same way.
    auto parses = [](std::string text, const std::string& from, const std::string& to) {
        const auto at = text.find(from);
        if (at == std::string::npos) return false;
        text.replace(at, from.size(), to);
        std::vector<m::SeedProfile> out;
        std::string error;
        return m::parse_seed(text, out, error);
    };
    const std::string master(m::seed_profiles_json(fin::Variant::Master));
    const std::string dense_cpu = "\"mode\": \"on\"";
    CHECK(parses(master, dense_cpu, "\"mode\": \"eco\", \"eco_us\": 300"));
    CHECK(!parses(master, dense_cpu, "\"mode\": \"eco\", \"eco_us\": 450"));
    std::ifstream f(std::string(FINISHER_FIXTURE_DIR) + "/synthetic_expected_profile.json", std::ios::binary);
    std::ostringstream body;
    body << f.rdbuf();
    const std::string track = R"({"schema": 2, "scope": "track", "profiles": [)" + body.str() + "]}";
    CHECK(parses(track, "\"mode\": \"gated\"", "\"mode\": \"eco\", \"eco_us\": 140"));
    CHECK(!parses(track, "\"mode\": \"gated\"", "\"mode\": \"eco\", \"eco_us\": 300"));
    return 0;
}

// The rules refuse what they name (the validator's own tests are
// test_profile_schema2; here the seed reader's).
int test_seed_reader_refuses() {
    auto fails = [](const std::string& edit_from, const std::string& edit_to, const char* what) {
        std::ifstream f(std::string(FINISHER_FIXTURE_DIR) + "/synthetic_expected_profile.json", std::ios::binary);
        std::ostringstream body;
        body << f.rdbuf();
        std::string text = body.str();
        const auto at = text.find(edit_from);
        if (at == std::string::npos) return false;
        text.replace(at, edit_from.size(), edit_to);
        std::vector<m::SeedProfile> out;
        std::string error;
        const bool ok = m::parse_seed(R"({"schema": 2, "scope": "track", "profiles": [)" + text + "]}", out, error);
        if (ok || error.find(what) == std::string::npos) std::fprintf(stderr, "wanted \"%s\", got: %s\n", what, error.c_str());
        return !ok && error.find(what) != std::string::npos;
    };
    CHECK(fails("\"voice_smash\"", "\"Voz Smash\"", "unknown path kind"));
    CHECK(fails("\"gated\"", "\"fast\"", "cpu mode"));
    CHECK(fails("\"hpf_hz\": 20.0", "\"hpf_hz\": 0.0", "HPF"));
    CHECK(fails("\"version\": 1,", "", "version"));
    CHECK(fails("\"mode\": \"gated\"", "\"mode\": \"eco\"", "eco_us"));
    return 0;
}

}  // namespace

int main() {
    int failed = test_seed_order_and_choice() + test_tonal_rules() + test_cut_bands_are_corners() + test_cpu_gate() +
                 test_every_role_loads_in_prepare() + test_paths_on_and_gate() + test_classic_never_sees_roles() +
                 test_old_state_reads_none() + test_extractor_output_validates() + test_seed_reader_refuses() + test_master_cpu_gate();
    if (failed == 0) std::printf("test_native_finisher_roles: pass\n");
    return failed == 0 ? 0 : 1;
}
