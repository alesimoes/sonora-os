// SPDX-License-Identifier: GPL-3.0-or-later
//
// Learn (plan finisher.role_rack S3; ADR-0356 section 13), the neutral half:
//   - the bias is bounded (+-6 dB), broad (Q <= 1.5) and never a notch;
//   - `recording` taste entries are re-measured and only suggested, `generic`
//     ones are reported applied;
//   - resolve() twice is the same, apply() twice writes nothing the second
//     time, and an at-target measurement writes nothing at all;
//   - a Classic instance (and the Master) refuses, writing nothing;
//   - the processor reads the slots in Modern only: Classic stays
//     bit-identical with the slots set, Modern moves.
// The report-facing half (validator failures, the fake measurer) is in
// plugins/analyze (analyze_learn).
#include <cmath>
#include <cstdio>
#include <string>

#include "check.h"
#include "classic_render.h"
#include "sonora/finisher/modern/learn.h"
#include "sonora/native/finisher.h"
#include "sonora/native/processor.h"

using namespace sonora::native::finisher_params;
namespace fin = sonora::finisher;
namespace mod = sonora::finisher::modern;

namespace {

class ProcessorPort final : public mod::ParamPort {
public:
    explicit ProcessorPort(sonora::native::Processor& p) : p_(p) {}
    float get(std::uint32_t i) const noexcept override { return p_.param(i); }
    bool set(std::uint32_t i, float v) noexcept override { return p_.set_param(i, v); }

private:
    sonora::native::Processor& p_;
};

constexpr double kEdges[7] = {20.0, 60.0, 150.0, 400.0, 2000.0, 6000.0, 16000.0};

mod::LearnInput input(const double (&delta)[6]) {
    mod::LearnInput in;
    for (std::size_t i = 0; i < 6; ++i) in.tone[i] = {kEdges[i], kEdges[i + 1], delta[i], false};
    for (int i = 0; i < 58; ++i) in.spectrum.push_back({20.0 * std::pow(2.0, i / 6.0), -30.0});
    return in;
}

mod::ModernTonal profile() {
    mod::ModernTonal p;
    p.low_boost_max_db = 4.0;
    p.hpf_hz = 15.0;
    p.taste.push_back({mod::BandKind::Notch, 3160.0, -10.7, 18.0, mod::TasteOrigin::Recording, "taste_1"});
    p.taste.push_back({mod::BandKind::Bell, 250.0, -2.0, 1.0, mod::TasteOrigin::Generic, ""});
    return p;
}

std::unique_ptr<sonora::native::Processor> modern_track() {
    auto p = fin::make_processor(fin::Variant::Track);
    p->set_param(kTrackEngine, static_cast<float>(Engine::Modern));
    return p;
}

int test_bias_limits() {
    const double d[6] = {9.0, -9.0, 2.0, 40.0, -40.0, 0.4};
    mod::LearnResult r;
    std::string err;
    CHECK(mod::resolve(profile(), input(d), r, err));
    CHECK(!r.at_target);
    CHECK(r.bias_db[0] == 4.0f);    // the profile's low-boost budget, hpf 15 <= 17.3
    CHECK(r.bias_db[1] == -6.0f);   // clamped, either way
    CHECK(r.bias_db[2] == 2.0f);
    CHECK(r.bias_db[3] == 6.0f && r.bias_db[4] == -6.0f);
    CHECK(r.bias_db[5] == 0.0f);    // 0.4 dB is inside the 1.5 dB tolerance
    for (float b : r.bias_db) CHECK(std::fabs(b) <= 6.0f);

    // No high-pass: no sub boost at all; a cut is still allowed.
    mod::ModernTonal p = profile();
    p.hpf_hz = 0.0;
    CHECK(mod::resolve(p, input(d), r, err) && r.bias_db[0] == 0.0f);
    const double down[6] = {-3.0, 0, 0, 0, 0, 0};
    CHECK(mod::resolve(p, input(down), r, err) && r.bias_db[0] == -3.0f);
    // A band the raw does not have (cut_here) is never boosted.
    mod::LearnInput in = input(d);
    in.tone[3].cut_here = true;
    CHECK(mod::resolve(profile(), in, r, err) && r.bias_db[3] == 0.0f);
    in.tone[3].delta_db = -3.0;
    CHECK(mod::resolve(profile(), in, r, err) && r.bias_db[3] == -3.0f);
    // The budget the profile's own sub boost already spent is not spent twice.
    p = profile();
    p.target.push_back({40.0, 3.5});
    CHECK(mod::resolve(p, input(d), r, err) && r.bias_db[0] == 0.5f);
    return 0;
}

int test_broad_never_notch() {
    const double d[6] = {-5.0, 5.0, -5.0, 5.0, -5.0, 5.0};
    mod::LearnResult r;
    std::string err;
    mod::ModernTonal p = profile();
    p.low_boost_max_db = 8.0;
    CHECK(mod::resolve(p, input(d), r, err));
    CHECK(r.moves.size() == 6);
    for (const mod::LearnMove& m : r.moves) CHECK(m.q > 0.0 && m.q <= mod::kLearnMaxQ);
    // The profile's Q 18 notch is not among the moves or the slots.
    for (const mod::LearnMove& m : r.moves) CHECK(std::fabs(m.hz - 3160.0) > 1.0);
    // The curve the corrector gets is smooth: no step between neighbouring
    // bands above what a Q 1.5 bell could make over an ERB band.
    std::array<double, 24> centres, db{};
    for (int b = 0; b < 24; ++b) centres[b] = 30.0 * std::pow(16000.0 / 30.0, b / 23.0);
    mod::bias_to_bands(r.bias_db, centres, db);
    for (int b = 1; b < 24; ++b) CHECK(std::fabs(db[b] - db[b - 1]) < 3.0);
    for (double x : db) CHECK(std::fabs(x) <= 6.0 + 1e-9);
    return 0;
}

int test_taste_recording_vs_generic() {
    const double none[6] = {0, 0, 0, 0, 0, 0};
    mod::LearnInput in = input(none);
    mod::LearnResult r;
    std::string err;
    CHECK(mod::resolve(profile(), in, r, err));
    CHECK(r.taste.size() == 2);
    CHECK(r.taste[0].origin == mod::TasteOrigin::Recording && r.taste[0].suggested && !r.taste[0].applied);
    CHECK(!r.taste[0].found);       // a flat spectrum has no resonance at 3.16 kHz
    CHECK(r.taste[1].origin == mod::TasteOrigin::Generic && r.taste[1].applied && !r.taste[1].suggested);
    // A 7 dB peak at the notch (half of 10.7 dB is 5.35): found, still only suggested.
    for (auto& l : in.spectrum)
        if (std::fabs(std::log2(l.hz / 3160.0)) < 0.08) l.level_db += 7.0;
    CHECK(mod::resolve(profile(), in, r, err));
    CHECK(r.taste[0].found && r.taste[0].suggested && !r.taste[0].applied && r.taste[0].excess_db >= 5.35);
    // A 3 dB bump is under half the depth.
    for (auto& l : in.spectrum)
        if (std::fabs(std::log2(l.hz / 3160.0)) < 0.08) l.level_db -= 4.0;
    CHECK(mod::resolve(profile(), in, r, err) && !r.taste[0].found);
    // Learn never turns taste into slot values.
    CHECK(r.at_target);
    return 0;
}

int test_idempotent_and_at_target() {
    const double d[6] = {2.5, -3.0, 0.0, 4.0, 0.0, -2.0};
    mod::LearnResult a, b;
    std::string err;
    CHECK(mod::resolve(profile(), input(d), a, err) && mod::resolve(profile(), input(d), b, err));
    CHECK(a.bias_db == b.bias_db && a.moves.size() == b.moves.size());

    auto p = modern_track();
    ProcessorPort port(*p);
    std::vector<mod::ParamChange> ch;
    CHECK(mod::apply(fin::Variant::Track, port, a, ch, err));
    CHECK(ch.size() == 4);
    for (std::size_t i = 0; i < 6; ++i) CHECK(p->param(kTrackLearnSub + i) == a.bias_db[i]);
    // Learn twice: same parameters, nothing left to undo.
    CHECK(mod::apply(fin::Variant::Track, port, b, ch, err) && ch.empty());
    for (std::size_t i = 0; i < 6; ++i) CHECK(p->param(kTrackLearnSub + i) == a.bias_db[i]);

    // Already at target: no write, the user's slots stay as they are.
    const double ok[6] = {0.2, -0.5, 1.0, 0.0, -1.4, 0.9};
    CHECK(mod::resolve(profile(), input(ok), b, err) && b.at_target && b.moves.empty());
    CHECK(mod::apply(fin::Variant::Track, port, b, ch, err) && ch.empty());
    for (std::size_t i = 0; i < 6; ++i) CHECK(p->param(kTrackLearnSub + i) == a.bias_db[i]);

    // The changes are exactly before/after, so one group is one undo step.
    auto q = modern_track();
    q->set_param(kTrackLearnMid, 1.0f);
    ProcessorPort qp(*q);
    CHECK(mod::apply(fin::Variant::Track, qp, a, ch, err));
    bool saw_mid = false;
    for (const auto& c : ch)
        if (c.index == kTrackLearnMid) saw_mid = c.before == 1.0f && c.after == a.bias_db[3];
    CHECK(saw_mid);
    return 0;
}

int test_classic_and_master_refuse() {
    const double d[6] = {0, 3.0, 0, 0, 0, 0};
    mod::LearnResult r;
    std::string err;
    CHECK(mod::resolve(profile(), input(d), r, err));
    auto classic = fin::make_processor(fin::Variant::Track);
    ProcessorPort port(*classic);
    std::vector<mod::ParamChange> ch;
    CHECK(!mod::apply(fin::Variant::Track, port, r, ch, err) && err.find("Classic") != std::string::npos);
    CHECK(ch.empty());
    for (std::size_t i = 0; i < 6; ++i) CHECK(classic->param(kTrackLearnSub + i) == 0.0f);
    auto master = fin::make_processor(fin::Variant::Master);
    ProcessorPort mp(*master);
    master->set_param(kMasterEngine, static_cast<float>(Engine::Modern));
    CHECK(!mod::apply(fin::Variant::Master, mp, r, ch, err));
    return 0;
}

int test_bad_input_rejected() {
    const double d[6] = {0, 0, 0, 0, 0, 0};
    mod::LearnInput in = input(d);
    in.tone[2].delta_db = std::nan("");
    mod::LearnResult r;
    std::string err;
    CHECK(!mod::resolve(profile(), in, r, err) && !err.empty());
    in = input(d);
    in.tolerance_db = -1.0;
    CHECK(!mod::resolve(profile(), in, r, err));
    in = input(d);
    in.spectrum[3].level_db = INFINITY;
    CHECK(!mod::resolve(profile(), in, r, err));
    return 0;
}

// The slots reach the sound in Modern only. The seed has no Modern stages
// yet, so Modern with all slots 0 equals Classic (test_engine), and any
// difference below is the bias alone.
int test_processor_reads_slots_in_modern_only() {
    using namespace classic_test;
    const Planar x = make_signal(Signal::Noise, 2, static_cast<std::size_t>(1.5 * kRate));
    auto c0 = fin::make_processor(fin::Variant::Track);
    const Planar classic = render(*c0, x);
    CHECK(!classic.empty());
    auto c1 = fin::make_processor(fin::Variant::Track);
    for (std::uint32_t i = kTrackLearnSub; i <= kTrackLearnAir; ++i) c1->set_param(i, 6.0f);
    CHECK(render(*c1, x) == classic);          // Classic bit-identical

    auto m0 = modern_track();
    CHECK(render(*m0, x) == classic);
    auto m1 = modern_track();
    for (std::uint32_t i : {kTrackLearnMid, kTrackLearnPresence}) m1->set_param(i, -6.0f);
    const Planar moved = render(*m1, x);
    CHECK(!moved.empty() && moved != classic);
    for (const auto& ch : moved)
        for (float v : ch) CHECK(std::isfinite(v));
    return 0;
}

// Lever 4 (research 2026-12-22): a band the profile itself removes is never
// boosted, and the result says why.
int test_band_inside_profile_cut() {
    std::string err;
    mod::LearnResult r;
    const double want[6] = {0, 6.0, 0, 0, 0, 6.0};   // a stem lacking bass and air
    // hpf 120 Hz: 60-150 Hz is 76 % removed (log), so learn_bass stays 0.
    mod::ModernTonal hp = profile();
    hp.hpf_hz = 120.0;
    CHECK(mod::resolve(hp, input(want), r, err));
    CHECK(r.bias_db[1] == 0.0f && r.inside_profile_cut[1]);
    CHECK(std::string(mod::kInsideProfileCut) == "band inside profile cut");
    CHECK(r.bias_db[5] == 6.0f && !r.inside_profile_cut[5]);   // air has no lpf here

    // No high-pass: the old behaviour, +6 on the rail.
    mod::ModernTonal none = profile();
    none.hpf_hz = 0.0;
    CHECK(mod::resolve(none, input(want), r, err));
    CHECK(r.bias_db[1] == 6.0f && !r.inside_profile_cut[1]);

    // Boundary: hpf 90 Hz removes ln(1.5)/ln(2.5) = 44 % of 60-150 Hz, and
    // the centre (94.9 Hz) is passed at -3 dB: still boosted. At 100 Hz it is 56 %.
    mod::ModernTonal half = profile();
    half.hpf_hz = 90.0;
    CHECK(mod::resolve(half, input(want), r, err) && r.bias_db[1] == 6.0f);
    half.hpf_hz = 100.0;
    CHECK(mod::resolve(half, input(want), r, err) && r.bias_db[1] == 0.0f && r.inside_profile_cut[1]);

    // A filter that attenuates the centre by more than 12 dB counts even if
    // less than half the band is removed: lpf 3 kHz on 6-16 kHz is already
    // removed, so use a lpf inside the band: 6 kHz centre of air is 9.8 kHz.
    mod::ModernTonal lp = profile();
    lp.lpf_hz = 6648.0;   // keys: air 6-16 kHz is 90 % above it
    CHECK(mod::resolve(lp, input(want), r, err));
    CHECK(r.bias_db[5] == 0.0f && r.inside_profile_cut[5] && r.bias_db[1] == 6.0f);
    lp.lpf_hz = 12000.0;  // 28 % above, centre -2.7 dB: still boosted
    CHECK(mod::resolve(lp, input(want), r, err) && r.bias_db[5] == 6.0f);
    lp.lpf_hz = 4000.0;   // 6-16 kHz: fully removed, and the centre is -22 dB
    CHECK(mod::resolve(lp, input(want), r, err) && r.bias_db[5] == 0.0f);

    // A fixed cut band in the role data counts the same.
    mod::ModernTonal cut = profile();
    cut.cut.push_back({20.0, 158.0});
    CHECK(mod::resolve(cut, input(want), r, err) && r.bias_db[1] == 0.0f && r.inside_profile_cut[1]);

    // A cut still goes through: only boosts are dropped.
    const double neg[6] = {0, -4.0, 0, 0, 0, -3.0};
    CHECK(mod::resolve(hp, input(neg), r, err));
    CHECK(r.bias_db[1] == -4.0f && !r.inside_profile_cut[1]);

    // The sub rule is unchanged: hpf 25 Hz is not "mostly cut" for 20-60 Hz,
    // and the boost stays bounded by the budget.
    mod::ModernTonal sub = profile();
    sub.hpf_hz = 15.0;
    const double s6[6] = {6.0, 0, 0, 0, 0, 0};
    CHECK(mod::resolve(sub, input(s6), r, err) && r.bias_db[0] == 4.0f && !r.inside_profile_cut[0]);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_bias_limits();
    failed += test_broad_never_notch();
    failed += test_taste_recording_vs_generic();
    failed += test_idempotent_and_at_target();
    failed += test_classic_and_master_refuse();
    failed += test_bad_input_rejected();
    failed += test_band_inside_profile_cut();
    failed += test_processor_reads_slots_in_modern_only();
    if (failed == 0) std::printf("test_native_finisher_learn: pass\n");
    return failed == 0 ? 0 : 1;
}
