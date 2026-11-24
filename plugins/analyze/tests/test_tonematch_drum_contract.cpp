// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match Drum contract (ADR-0325, method ADR-0326): the drum
// families are registered and every kick/snare tolerance names one; the
// profiles search only their chain; the case gates tighten C over S over M
// and gate body f0 only with Voice (honesty); the hit map round-trips and
// refuses an unused hit without a reason; the fake extractor honours the
// seam; the trainer arguments are exact and refuse a print outside capture;
// the drum progress phases round-trip; the report round-trips and refuses a
// blend without a voice and too few hits.
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/analyze/drum_features.h"
#include "sonora/analyze/drum_profiles.h"
#include "sonora/analyze/hit_features.h"
#include "sonora/analyze/hit_features_fakes.h"
#include "sonora/analyze/tonematch_drum.h"
#include "sonora/analyze/tonematch_drum_fakes.h"
#include "sonora/tonematch_drum/card_drum.h"

namespace {

using namespace sonora::analyze;
namespace tm = sonora::tonematch;

int failures = 0;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, \
                         #cond);                                          \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

bool mentions(const std::vector<std::string>& r, const std::string& what) {
    for (const std::string& s : r)
        if (s.find(what) != std::string::npos) return true;
    return false;
}

const FeatureTolerance* find_tol(const ToneTolerances& t, const char* family, const char* value) {
    for (const auto& x : t)
        if (x.family == family && x.value == value) return &x;
    return nullptr;
}

bool registered(const FeatureTolerance& t) {
    const FeatureFamilySpec* spec = find_family_spec(t.family);
    if (spec == nullptr) return false;
    for (const auto& v : spec->values)
        if (t.value == v.id) return true;
    return false;
}

void test_profiles() {
    for (const InstrumentProfile& p : {kick_profile(), snare_profile()}) {
        for (const auto& f : p.families) CHECK(find_family_spec(f) != nullptr);
        for (const auto& t : p.tolerances) CHECK(registered(t) && t.tolerance > 0.0);
        for (const auto& sp : p.params) CHECK(p.allows_plugin(sp.plugin_id) && sp.min < sp.max);
        CHECK(!p.allows_plugin("amp") && !p.allows_plugin("reverb"));
        // A drum is not measured on the guitar grid.
        CHECK(make_feature_set(p.families).find("hit_spectrum", "fine_db")->values.size() == kHitBands);
    }
    CHECK(kick_profile().cls == InstrumentClass::Kick && snare_profile().cls == InstrumentClass::Snare);
    CHECK(find_tol(kick_profile().tolerances, "sub", "level_db") != nullptr);
    CHECK(find_tol(snare_profile().tolerances, "sub", "level_db") == nullptr);
    CHECK(find_tol(snare_profile().tolerances, "ring", "level_db") != nullptr);
    // The profiles are live (ADR-0325): the registry returns them.
    InstrumentProfile out;
    std::string error;
    CHECK(instrument_profile(InstrumentClass::Kick, out, error) && out.cls == InstrumentClass::Kick);
    CHECK(instrument_profile(InstrumentClass::Snare, out, error) && out.cls == InstrumentClass::Snare);
}

void test_gates() {
    for (InstrumentClass c : {InstrumentClass::Kick, InstrumentClass::Snare}) {
        const DrumGates m = drum_gates(c, tm::Mode::Mix, true);
        const DrumGates s = drum_gates(c, tm::Mode::Isolated, true);
        const DrumGates x = drum_gates(c, tm::Mode::Capture, true);
        for (const DrumGates* g : {&m, &s, &x})
            for (const auto& t : g->gated) CHECK(registered(t));
        const char* spec_f = "hit_spectrum";
        CHECK(find_tol(m.gated, spec_f, "fine_db")->tolerance == 1.5);
        CHECK(find_tol(s.gated, spec_f, "fine_db")->tolerance == 1.0);
        CHECK(find_tol(x.gated, spec_f, "fine_db")->tolerance == 0.5);
        CHECK(find_tol(x.gated, "decay", "t20_ms")->tolerance == 0.05);
        CHECK(!m.has_esr && !s.has_esr && x.has_esr && x.esr == 0.03);
        // Mix never gates tuning, even with Voice: the bass under the kick.
        CHECK(find_tol(m.gated, "body", "f0_hz") == nullptr && find_tol(m.residual_only, "body", "f0_hz"));
        CHECK(find_tol(s.gated, "body", "f0_hz")->tolerance == 0.03);
        const DrumGates s_nv = drum_gates(c, tm::Mode::Isolated, false);
        CHECK(find_tol(s_nv.gated, "body", "f0_hz") == nullptr);
        CHECK(find_tol(s_nv.residual_only, "body", "f0_hz") != nullptr);
    }
}

void test_hit_map() {
    const HitMap m = fakes::fake_hit_map(InstrumentClass::Snare);
    CHECK(m.used() == kDefaultCleanHits && has_enough_hits(m) && m.window_ms == 300.0f);
    HitMap back;
    CHECK(parse_hit_map(format_hit_map(m), back).empty());
    CHECK(back.cls == m.cls && back.hits.size() == m.hits.size() && back.used() == m.used());
    for (std::size_t i = 0; i < m.hits.size(); ++i)
        CHECK(back.hits[i].onset_s == m.hits[i].onset_s && back.hits[i].reason == m.hits[i].reason);
    CHECK(!has_enough_hits(fakes::fake_hit_map(InstrumentClass::Kick, 3)));
    CHECK(kMinCleanHits == sonora::tonematch_drum::kMinCleanHits);

    HitMap bad = m;
    bad.hits[0].used = false;  // unused, no reason
    CHECK(mentions(parse_hit_map(format_hit_map(bad), back), "needs a reason"));
    bad = m;
    bad.hits[1].onset_s = bad.hits[0].onset_s;
    CHECK(mentions(parse_hit_map(format_hit_map(bad), back), "increase"));
    bad = m;
    bad.cls = InstrumentClass::Guitar;
    CHECK(mentions(parse_hit_map(format_hit_map(bad), back), "kick or snare"));

    fakes::FakeHitExtractor ex;
    const float samples[4] = {0.0f, 0.1f, 0.0f, -0.1f};
    std::string error;
    HitMap got;
    CHECK(ex.extract(samples, 4, 10.0, InstrumentClass::Kick, got, error) && got.cls == InstrumentClass::Kick);
    CHECK(!ex.extract(samples, 4, 10.0, InstrumentClass::Guitar, got, error) && !error.empty());
}

DrumTrainerRequest request(tm::Mode mode) {
    DrumTrainerRequest q;
    q.mode = mode;
    q.owner_hits = "o.json";
    q.reference_hits = "r.json";
    q.owner_audio = "o.wav";
    q.reference_audio = "r.wav";
    q.baseline = "b.json";
    q.out_dir = "out";
    if (mode == tm::Mode::Capture) q.print_audio = "p.wav";
    return q;
}

void test_trainer() {
    DrumTrainerRequest q = request(tm::Mode::Isolated);
    CHECK(validate_trainer_request(q).empty());
    const std::vector<std::string> want = {"drumtone", "--class", "kick", "--mode", "isolated", "--owner-hits",
                                           "o.json", "--reference-hits", "r.json", "--owner-audio", "o.wav",
                                           "--reference-audio", "r.wav", "--baseline", "b.json", "--voice", "off",
                                           "--budget", "fast", "--good-enough", "on", "--out", "out"};
    CHECK(drum_trainer_args(q) == want);
    q = request(tm::Mode::Capture);
    CHECK(validate_trainer_request(q).empty());
    const std::vector<std::string> a = drum_trainer_args(q);
    CHECK(a.size() == want.size() + 2 && a[13] == "--print-audio" && a[14] == "p.wav");
    q.print_audio.clear();
    CHECK(mentions(validate_trainer_request(q), "print"));
    q = request(tm::Mode::Isolated);
    q.print_audio = "p.wav";
    CHECK(mentions(validate_trainer_request(q), "only for capture"));
    q = request(tm::Mode::Mix);
    q.voice = true;
    CHECK(mentions(validate_trainer_request(q), "Voice"));
    q = request(tm::Mode::Mix);
    q.cls = InstrumentClass::Guitar;
    q.baseline.clear();
    const auto r = validate_trainer_request(q);
    CHECK(mentions(r, "kick or snare") && mentions(r, "missing baseline"));
}

void test_progress() {
    for (bool voice : {false, true}) {
        const std::vector<std::string> lines = fakes::fake_drum_trainer_lines(voice);
        CHECK(lines.size() == (voice ? 10u : 8u));
        bool saw_shape = false, saw_voice = false;
        for (const std::string& l : lines) {
            CHECK(l.find('\n') == std::string::npos);
            TrainerProgress p;
            CHECK(parse_progress_line(l, p).empty());
            saw_shape = saw_shape || p.phase == FitPhase::Shape;
            saw_voice = saw_voice || p.phase == FitPhase::Voice;
        }
        CHECK(saw_shape && saw_voice == voice);
    }
    FitPhase ph;
    CHECK(parse_fit_phase("timbre", ph) && ph == FitPhase::Timbre);
    CHECK(std::string(fit_phase_name(FitPhase::Voice)) == "voice");
}

void test_report() {
    for (const TonematchDrumReport& rep : {fakes::fake_drum_report(), fakes::fake_drum_report_with_voice(),
                                           fakes::fake_drum_report(InstrumentClass::Snare, tm::Mode::Mix)}) {
        TonematchDrumReport back;
        const std::vector<std::string> r = parse_drum_report(format_drum_report(rep), back);
        CHECK(r.empty());
        CHECK(back.cls == rep.cls && back.hits_used == rep.hits_used && back.hits_excluded == rep.hits_excluded);
        CHECK(back.voice_enabled == rep.voice_enabled && back.has_voice == rep.has_voice && back.blend == rep.blend);
        CHECK(!back.has_voice || back.voice == rep.voice);
        CHECK(back.fit.mode == rep.fit.mode && back.fit.tier == rep.fit.tier &&
              back.fit.features.size() == rep.fit.features.size());
    }
    TonematchDrumReport bad = fakes::fake_drum_report();
    TonematchDrumReport out;
    bad.blend = 0.3f;
    CHECK(mentions(parse_drum_report(format_drum_report(bad), out), "without a voice"));
    bad = fakes::fake_drum_report();
    bad.hits_used = 3;
    CHECK(mentions(parse_drum_report(format_drum_report(bad), out), "fewer than 4"));
    bad = fakes::fake_drum_report_with_voice();
    bad.voice_enabled = false;
    CHECK(mentions(parse_drum_report(format_drum_report(bad), out), "Voice off"));
    bad = fakes::fake_drum_report();
    bad.cls = InstrumentClass::Guitar;
    CHECK(mentions(parse_drum_report(format_drum_report(bad), out), "kick or snare"));
    // The neural contract still holds underneath: no tier beyond the case.
    bad = fakes::fake_drum_report(InstrumentClass::Kick, tm::Mode::Mix);
    bad.fit.tier = tm::Tier::Exact;
    CHECK(mentions(parse_drum_report(format_drum_report(bad), out), "beyond mode"));
}

}  // namespace

int main() {
    test_profiles();
    test_gates();
    test_hit_map();
    test_trainer();
    test_progress();
    test_report();
    if (failures != 0) {
        std::fprintf(stderr, "analyze_tonematch_drum_contract: %d failure(s)\n", failures);
        return 1;
    }
    std::puts("analyze_tonematch_drum_contract: ok");
    return 0;
}
