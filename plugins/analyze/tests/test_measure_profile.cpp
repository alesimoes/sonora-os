// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real RoleProfiler on synthetic strips (plan finisher.role_rack, A1): a
// raw/finished pair with a known EQ boost against a mix, the role targets, the
// parallel-path contribution from a stem drop, the never-boost-an-empty-band
// rule and the refusals. Every report goes through the contract validator.
#include <cstdio>

#include "measure_synth.h"
#include "sonora/analyze/measure/mix_role_profiler.h"

namespace m = sonora::analyze::measure;
using mt::check;
using mt::near;

namespace {

constexpr int kRate = 48000;

struct Strips {
    std::vector<float> raw, finished, mix;
    mt::Biquad eq;
};

// raw: pink stereo. finished: the same through a +6 dB peak at 1 kHz and 6 dB
// down. mix: a louder, different noise (the strip sits under it).
Strips make_strips(std::uint64_t seed) {
    Strips s;
    s.eq = mt::Biquad::peaking(kRate, 1000.0, 1.0, 6.0);
    const auto l = mt::pink(mt::noise_seconds(), kRate, seed, 0.1);
    const auto r = mt::pink(mt::noise_seconds(), kRate, seed + 1, 0.1);
    s.raw = mt::interleave(l, r);
    s.finished = mt::interleave(mt::scaled(mt::through(l, s.eq), 0.5), mt::scaled(mt::through(r, s.eq), 0.5));
    s.mix = mt::interleave(mt::pink(mt::noise_seconds(), kRate, seed + 2, 0.3),
                           mt::pink(mt::noise_seconds(), kRate, seed + 3, 0.3));
    return s;
}

m::RoleProfileRequest profile_request(const Strips& s, const std::string& role) {
    m::RoleProfileRequest rq;
    rq.role = role;
    rq.raw = mt::request(s.raw, 2, kRate, "raw");
    rq.finished = mt::request(s.finished, 2, kRate, "finished");
    rq.mix = mt::request(s.mix, 2, kRate, "mix");
    return rq;
}

void a_known_boost() {
    const Strips s = make_strips(100);
    m::MixRoleProfiler profiler;
    m::MeasureReport r;
    std::string error;
    check(profiler.profile(profile_request(s, "role_a"), r, error), "profile runs (" + error + ")");
    mt::valid(r, "profile");
    check(r.kind == m::ReportKind::RoleProfile && r.role == "role_a" && r.source == "raw", "kind, role, label");
    check(r.loudness.has_level_re_mix, "level re mix present");
    // pink at rms 0.1 against 0.3: the mix is 9.5 LU louder.
    check(near(r.loudness.level_re_mix_lu, -9.54, 0.4), "raw level re mix about -9.5 LU");
    const m::RoleTargets& t = r.role_targets;
    check(t.level_re_mix_lu.finished < t.level_re_mix_lu.raw - 3.0, "finished is quieter than raw re mix");
    check(t.level_re_mix_lu.target == t.level_re_mix_lu.finished, "target is the finished value");
    check(near(t.correlation.raw, 0.0, 0.1) && near(t.correlation.finished, 0.0, 0.1), "uncorrelated pair");
    check(t.lra_lu.target == t.lra_lu.finished && t.crest400_db.target == t.crest400_db.finished, "targets follow finished");

    // Band gains are the equal-power shape: their differences are the filter's response.
    const double want = s.eq.response_db(kRate, m::grid_center_hz(34)) - s.eq.response_db(kRate, m::grid_center_hz(20));
    check(near(r.bands[34].gain_db - r.bands[20].gain_db, want, 0.8), "band gain follows the EQ");
    check(near(r.bands[34].target_db, r.bands[34].level_db + r.bands[34].gain_db, 1e-9), "target = level + gain");
    check(r.tone.size() == 6 && r.tone[3].delta_db > 1.5, "mid tone up");
    check(r.tone[3].delta_db > r.tone[0].delta_db + 2.0 && r.tone[3].delta_db > r.tone[5].delta_db + 2.0,
          "mid above sub and air");
    for (const m::ToneBand& tb : r.tone) check(tb.delta_db == tb.target_db, "profile tone target = delta");
    check(r.paths.empty(), "no probes, no paths");
}

void an_empty_raw_band_is_only_cut() {
    // The raw strip is high-passed: its low bands hold nothing. The finished
    // strip has the full spectrum, so the shape would ask for a boost there.
    Strips s = make_strips(200);
    auto l = mt::pink(mt::noise_seconds(), kRate, 201, 0.1);
    auto hp = l;
    for (int k = 0; k < 4; ++k) hp = mt::through(hp, mt::Biquad::highpass(kRate, 4000.0, 0.707));
    s.raw = mt::interleave(hp, hp);
    s.finished = mt::interleave(l, l);
    m::MixRoleProfiler profiler;
    m::MeasureReport r;
    std::string error;
    check(profiler.profile(profile_request(s, "role_b"), r, error), "high-passed raw: runs (" + error + ")");
    mt::valid(r, "high-passed raw");
    check(r.bands[6].cut_here && r.bands[6].gain_db <= 0.0, "empty band: cut_here, no boost");
    check(r.tone[0].cut_here && r.tone[0].delta_db <= 0.0 && r.tone[0].target_db <= 0.0,
          "empty broad band: cut_here, no boost");
}

void paths_from_a_stem_drop() {
    // finished = raw + an independent path 6 dB under it. Without the path it
    // is the raw: a drop of 10 log10(1.25) = 0.97 LU (Medium), the path 7.0 dB
    // under the stem (0.25 of 1.25 of the power).
    const auto l = mt::pink(mt::noise_seconds(), kRate, 300, 0.1);
    const auto r2 = mt::pink(mt::noise_seconds(), kRate, 301, 0.1);
    const auto pl = mt::scaled(mt::pink(mt::noise_seconds(), kRate, 302, 0.1), 0.5);
    const auto pr = mt::scaled(mt::pink(mt::noise_seconds(), kRate, 303, 0.1), 0.5);
    Strips s;
    s.raw = mt::interleave(l, r2);
    s.finished = mt::interleave(mt::summed(l, pl), mt::summed(r2, pr));
    s.mix = mt::interleave(mt::pink(mt::noise_seconds(), kRate, 304, 0.3), mt::pink(mt::noise_seconds(), kRate, 305, 0.3));
    const std::vector<float> without = s.raw;
    std::vector<m::PathProbe> probes;
    probes.push_back({"path_a", mt::request(without, 2, kRate, "without_a")});
    // A path that adds nothing: the stem without it is the stem itself.
    probes.push_back({"path_b", mt::request(s.finished, 2, kRate, "without_b")});
    m::MixRoleProfiler profiler;
    m::MeasureReport r;
    std::string error;
    check(profiler.profile_with_paths(profile_request(s, "role_c"), probes, r, error), "paths: runs (" + error + ")");
    mt::valid(r, "paths");
    check(r.paths.size() == 2 && r.paths[0].name == "path_a", "paths: in order");
    check(near(r.paths[0].stem_drop_lu, 0.97, 0.15), "path_a: stem drop 0.97 LU");
    check(r.paths[0].priority == m::PathPriority::Medium, "path_a: Medium");
    check(near(r.paths[0].level_re_stem_db, -6.99, 0.8), "path_a: -7 dB re the stem");
    check(r.paths[0].estimated, "paths are estimated");
    check(r.paths[1].priority == m::PathPriority::None && r.paths[1].level_re_stem_db == -120.0,
          "path_b: adds nothing, n/a");

    check(m::priority_of_drop(1.9) == m::PathPriority::Essential && m::priority_of_drop(1.0) == m::PathPriority::Essential,
          "priority: Essential from 1 LU");
    check(m::priority_of_drop(0.5) == m::PathPriority::Medium && m::priority_of_drop(0.3) == m::PathPriority::Medium,
          "priority: Medium 0.3-1");
    check(m::priority_of_drop(0.2) == m::PathPriority::Cosmetic && m::priority_of_drop(0.1) == m::PathPriority::Cosmetic,
          "priority: Cosmetic 0.1-0.3");
    check(m::priority_of_drop(0.0) == m::PathPriority::None && m::priority_of_drop(-0.5) == m::PathPriority::None,
          "priority: None under 0.1");

    probes[0].name.clear();
    check(!profiler.profile_with_paths(profile_request(s, "role_c"), probes, r, error), "unnamed path refused");
}

void sections_apply() {
    const Strips s = make_strips(400);
    auto rq = profile_request(s, "role_d");
    rq.raw.sections = rq.finished.sections = rq.mix.sections = {{2.0, 8.0}};
    m::MixRoleProfiler profiler;
    m::MeasureReport r;
    std::string error;
    check(profiler.profile(rq, r, error), "sections: runs (" + error + ")");
    mt::valid(r, "sections");
    check(r.sections.size() == 1 && r.sections[0].start_s == 2.0 && near(r.sections[0].duration_s, 6.0, 1e-9),
          "sections: the raw's window is recorded");
}

void refusals() {
    const Strips s = make_strips(500);
    m::MixRoleProfiler profiler;
    m::MeasureReport r;
    std::string error;
    check(!profiler.profile(profile_request(s, ""), r, error), "empty role refused");

    auto rq = profile_request(s, "role_e");
    rq.finished = m::MeasureRequest();
    check(!profiler.profile(rq, r, error) && error.find("finished") != std::string::npos,
          "no finished refused (no stored targets in A1)");

    const std::vector<float> z(s.raw.size(), 0.0f);
    rq = profile_request(s, "role_e");
    rq.mix = mt::request(z, 2, kRate, "mix");
    check(!profiler.profile(rq, r, error) && error.find("silent") != std::string::npos, "silent mix refused");
    rq = profile_request(s, "role_e");
    rq.raw = mt::request(z, 2, kRate, "raw");
    check(!profiler.profile(rq, r, error), "silent raw refused");

    rq = profile_request(s, "role_e");
    rq.mix = mt::request(s.mix, 2, 44100, "mix");
    check(!profiler.profile(rq, r, error) && error.find("sample rate") != std::string::npos, "rate mismatch refused");

    rq = profile_request(s, "role_e");
    rq.raw.sections = {{1.0, 0.5}};
    check(!profiler.profile(rq, r, error), "inverted raw window refused");
}

}  // namespace

int main() {
    a_known_boost();
    an_empty_raw_band_is_only_cut();
    paths_from_a_stem_drop();
    sections_apply();
    refusals();
    if (mt::failures()) {
        std::fprintf(stderr, "%d check(s) failed\n", mt::failures());
        return 1;
    }
    std::puts("measure profile: ok");
    return 0;
}
