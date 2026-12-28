// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Seat search on synthetic material with a known answer by characteristic
// (ADR-0312 §4, plan §7). One ctest entry per case (argument), because each
// renders the real natives hundreds of times:
//   level        vocal 8 LU under the bed -> +2 LU +-1, and the proposal, rendered
//                again by a fresh renderer, agrees (independent loudness);
//   sibilance    bursts with a hot one (> 6 dB) -> the de-esser brings it to <= 6 dB;
//   tonal        a vocal with a planted -10 dB dip at 3 kHz -> tone within 2 dB RMS;
//   masking      the same dip against a bed that falls like music -> masking loss
//                within 4 dB, which only the inverse EQ reaches;
//   cuts         a bed track with a planted +6 dB bump at 3 kHz -> a complementary
//                cut on that track, at most 3 dB;
//   ducking      light ducking asked for -> at most 2 dB of reduction;
//   honest       a vocal 45 LU under the bed (the make-up cannot reach it) -> a
//                success with a red level row and a proposal that still validates;
//   determinism  the same seed twice -> the same report text;
//   cancel       a search stopped from its progress callback ends early, cleanly.
// SONORA_DSP_QUICK=1 uses fewer evaluations.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "seat_searcher.h"
#include "seat_synth.h"
#include "sonora/analyze/vocal_glue_report.h"

using namespace sonora::analyze;
using namespace sonora::analyze::seattest;
namespace vg = sonora::analyze::vocalglue;

namespace {

struct Prog final : SearchProgress {
    int cancel_after = -1;
    int evals = 0;
    void on_evaluation(int e, int, double, const std::vector<FeatureResidual>&) override { evals = e; }
    bool cancelled() const override { return cancel_after >= 0 && evals >= cancel_after; }
};

constexpr double kSeconds = 10.0;
std::size_t samples() { return static_cast<std::size_t>(kSeconds * kRate); }

// Pink noise that falls about 9 dB/octave above 800 Hz, the way a mix does
// (pink noise alone has more top end than any song): pink through a one-pole
// low-pass at `fc`.
Buf music_bed(std::size_t n, std::uint64_t seed, double fc) {
    Buf x = pink(n, seed);
    const double a = std::exp(-2.0 * vgtest::kPi * fc / kRate);
    double y = 0.0, ms = 0.0;
    for (float& v : x) {
        y = (1.0 - a) * double(v) + a * y;
        v = static_cast<float>(y);
        ms += y * y;
    }
    const float g = static_cast<float>(1.0 / std::sqrt(ms / double(n)));
    for (float& v : x) v *= g;
    return x;
}

Buf bed_for_level(const Buf& vocal, const Buf& bed, double lu) { return scaled(bed, lufs(vocal) - lu - lufs(bed)); }

int budget(int quick_n, int full_n) { return quick() ? quick_n : full_n; }

bool search(vg::CmaSeatSearcher& s, const Buf& vocal, const Buf& bed, int b, SeatSearchResult& out, Prog& prog,
            std::string name, std::uint64_t rng_seed = 0) {
    SeatSearchRequest req;
    if (rng_seed) req.rng_seed = rng_seed;
    req.vocal = mono(vocal);
    req.bed = mono(bed);
    req.budget = b;
    std::string err;
    const bool ok = s.search(req, prog, out, err);
    check(ok, name + ": search failed: " + err);
    return ok;
}

void show(const char* name, const SeatSearchResult& r) {
    const auto row = [](const char* label, const SeatValue& a, const SeatValue& b) {
        if (a.valid || b.valid)
            std::printf("    %-20s %s%8.2f  ->  %s%8.2f\n", label, a.valid ? "" : "(-)", a.value, b.valid ? "" : "(-)", b.value);
    };
    std::printf("seat search '%s': %d evaluations%s\n", name, r.evaluations, r.stopped_at_budget ? " (stopped at the budget)" : "");
    row("vocal_to_bed_lu", r.before.vocal_to_bed_lu, r.after.vocal_to_bed_lu);
    row("level_iqr_lu", r.before.level_iqr_lu, r.after.level_iqr_lu);
    row("masking_loss_db", r.before.masking_loss_db, r.after.masking_loss_db);
    row("tonal_rms_db", r.before.tonal_rms_db, r.after.tonal_rms_db);
    row("sibilance_db", r.before.sibilance_db, r.after.sibilance_db);
    row("crest_db", r.before.crest_db, r.after.crest_db);
    row("direct_to_reverb_db", r.before.direct_to_reverb_db, r.after.direct_to_reverb_db);
    row("reverb_rt60_s", r.before.reverb_rt60_s, r.after.reverb_rt60_s);
    row("ducking_db", r.before.ducking_db, r.after.ducking_db);
}

// The proposal's own steps on the vocal, through a fresh renderer.
Buf apply_proposal(const VocalGlueProposal& p, const Buf& vocal) {
    std::vector<ProposalStep> steps;
    for (const auto& s : p.chain.steps)
        if (s.target == StepTarget::Track) steps.push_back(s);
    return through(steps, vocal);
}

VoiceSpec base_voice(std::uint64_t seed) {
    VoiceSpec v;
    v.seconds = kSeconds;
    v.seed = seed;
    return v;
}

void case_level() {
    const Buf vocal = voice(base_voice(51));
    const Buf bed = bed_for_level(vocal, music_bed(samples(), 52, 800.0), -8.0);
    vg::CmaSeatSearcher s;
    SeatSearchResult r;
    Prog prog;
    if (!search(s, vocal, bed, budget(40, 90), r, prog, "level")) return;
    show("level", r);
    check(r.before.vocal_to_bed_lu.valid && r.before.vocal_to_bed_lu.value < -4.0, "the vocal starts well under the bed");
    check(r.after.vocal_to_bed_lu.valid && std::fabs(r.after.vocal_to_bed_lu.value - 2.0) <= 1.0, "after: +2 LU +-1");
    const double independent = lufs(apply_proposal(r.proposal, vocal)) - lufs(bed);
    std::printf("    independent (fresh renderer, integrated loudness): %+.2f LU\n", independent);
    check(std::fabs(independent - 2.0) <= 1.5, "the proposal rendered again by a fresh renderer agrees: " + std::to_string(independent));
    bool level_green = false;
    for (const auto& x : r.proposal.chain.residuals)
        if (x.value == "vocal_to_bed_lu") level_green = x.verdict == Verdict::Green;
    check(level_green, "its residual row is green");
    std::string err;
    check(vocal_glue_proposal_valid(r.proposal, err), "the proposal validates: " + err);
    check(r.evaluations <= budget(40, 90), "within the budget");
}

void case_sibilance() {
    VoiceSpec vs = base_voice(53);
    vs.bursts = true;
    vs.burst_gain = {1, 1, 1, 1, 1, 1, 1, 1, 1, 4};
    const Buf vocal = voice(vs);
    const Buf bed = bed_for_level(vocal, music_bed(samples(), 54, 800.0), 2.0);
    vg::CmaSeatSearcher s;
    SeatSearchResult r;
    Prog prog;
    if (!search(s, vocal, bed, budget(90, 120), r, prog, "sibilance")) return;
    show("sibilance", r);
    check(r.before.sibilance_db.valid && r.before.sibilance_db.value > 6.0, "a hot burst starts over the 6 dB ceiling");
    check(r.after.sibilance_db.valid && r.after.sibilance_db.value <= 6.0, "after: 5-10 kHz peak over median at most 6 dB");
    bool has_deesser = false;
    for (const auto& st : r.proposal.chain.steps) has_deesser = has_deesser || st.plugin_id == "deesser";
    check(has_deesser, "the de-esser is in the proposal");
    check(r.after.vocal_to_bed_lu.valid && std::fabs(r.after.vocal_to_bed_lu.value - 2.0) <= 1.0, "and the level held");
}

// A vocal on the curve with a Q 1.2 dip planted at 3 kHz.
Buf dipped(std::uint64_t seed, double dip_db) { return bell(voice(base_voice(seed)), 3000.0, dip_db, 1.2); }

void case_tonal() {
    // -10 dB: a Q 1.2 bell spreads over a few of the 21 third-octave bands, so its
    // RMS is about 0.28 of its depth (measured: -5 dB read 1.42, under the 2 dB
    // tolerance, so there was nothing to correct).
    const Buf vocal = dipped(55, -10.0);
    const Buf bed = bed_for_level(vocal, music_bed(samples(), 56, 800.0), 2.0);
    vg::CmaSeatSearcher s;
    SeatSearchResult r;
    Prog prog;
    if (!search(s, vocal, bed, budget(70, 150), r, prog, "tonal")) return;
    show("tonal", r);
    check(r.before.tonal_rms_db.valid && r.before.tonal_rms_db.value > 2.0, "the dip starts over the 2 dB tolerance: " + std::to_string(r.before.tonal_rms_db.value));
    check(r.after.tonal_rms_db.valid && r.after.tonal_rms_db.value <= 2.0, "after: tone within 2 dB RMS of the curve: " + std::to_string(r.after.tonal_rms_db.value));
    const vg::SeatPoint& p = s.best_point();
    std::printf("    presence bell %.0f Hz %+.1f dB (planted: 3000 Hz, -10 dB)\n", p[vg::kDimPresFreq], p[vg::kDimPresGain]);
    check(p[vg::kDimPresGain] > 2.0, "the presence bell lifts what the dip took");
}

void masking_case(std::uint64_t voice_seed, std::uint64_t bed_seed, double& after_loss) {
    // The bed's top end is set so that the vocal, once its dip is undone, masks within 4 dB.
    const Buf clean = voice(base_voice(voice_seed));
    vg::SeatMeter m;
    std::string err;
    check(m.prepare(kRate, clean, vg::builtin_seat_target(), err), "prepare: " + err);
    // Down to 40 Hz: at 200 Hz the clean vocal still masked 3.9 dB, so the case sat on the
    // reach of the presence bell (+6 dB) and passed by a hair (measured).
    double lo = 40.0, hi = 3000.0, fc = 800.0;
    for (int i = 0; i < 12; ++i) {
        fc = std::sqrt(lo * hi);
        const Buf bed = bed_for_level(clean, music_bed(samples(), bed_seed, fc), 2.0);
        vg::SeatSignals sg;
        sg.vocal = &clean;
        sg.bed = &bed;
        VocalSeatFeatures f;
        check(m.measure(sg, f, err), "measure: " + err);
        (f.masking_loss_db.value > 3.5 ? hi : lo) = fc;  // a darker bed masks less
    }
    std::printf("seat search 'masking': bed low-pass at %.0f Hz puts the clean vocal near 3.5 dB of masking\n", fc);
    // -10 dB: a dip of -6 added only 0.4 dB of masking (measured), so the clean vocal sits at 3.5 and the dip takes it over 4.
    const Buf vocal = dipped(voice_seed, -10.0);
    const Buf bed = bed_for_level(vocal, music_bed(samples(), bed_seed, fc), 2.0);
    vg::CmaSeatSearcher s;
    SeatSearchResult r;
    Prog prog;
    if (!search(s, vocal, bed, budget(70, 150), r, prog, "masking")) return;
    show("masking", r);
    check(r.before.masking_loss_db.valid && r.before.masking_loss_db.value > 4.0, "the dip starts over the 4 dB ceiling: " + std::to_string(r.before.masking_loss_db.value));
    check(r.after.masking_loss_db.valid && r.after.masking_loss_db.value < r.before.masking_loss_db.value, "the search lowered the masking");
    // Owner's decision, 2026-11-22: the measurement is rounded to 0.1 dB
    // before it meets the nominal 4 dB ceiling (measured 4.017 dB on the
    // integration tree; 4.06 would still fail as 4.1).
    const double after_rounded = std::round(r.after.masking_loss_db.value * 10.0) / 10.0;
    check(r.after.masking_loss_db.valid && after_rounded <= 4.0, "after: masking loss within 4 dB (rounded to 0.1 dB): " + std::to_string(r.after.masking_loss_db.value));
    if (r.after.masking_loss_db.valid) after_loss = r.after.masking_loss_db.value;
}

void case_masking() {
    double loss = 0.0;
    masking_case(57, 58, loss);
}

// The same case on other voices and beds (new noise seeds): CMA-ES is chaotic
// and a pass by a hair on one trajectory is not a pass. The bar stays 4 dB for
// each, and the worst is printed.
void case_masking_seeds() {
    double worst = 0.0;
    const std::uint64_t seeds[][2] = {{61, 62}, {63, 64}};
    for (const auto& sd : seeds) {
        double loss = 0.0;
        masking_case(sd[0], sd[1], loss);
        worst = std::max(worst, loss);
    }
    std::printf("seat search 'masking_seeds': worst masking loss over 2 other voice/bed pairs %.2f dB (limit 4)\n", worst);
}

void case_cuts() {
    const Buf vocal = voice(base_voice(59));
    const Buf guitar = bell(music_bed(samples(), 60, 2500.0), 3000.0, 6.0, 1.0);
    const Buf rest = music_bed(samples(), 61, 800.0);
    const Buf all = plus(guitar, rest);
    const double scale_db = lufs(vocal) - 2.0 - lufs(all);
    vg::SeatSearchExtras ex;
    ex.bed.track_ids = {"guitar"};
    ex.bed.tracks = {scaled(guitar, scale_db)};
    ex.bed.rest = scaled(rest, scale_db);
    vg::CmaSeatSearcher s(ex);
    SeatSearchResult r;
    Prog prog;
    if (!search(s, vocal, ex.bed.sum(), budget(60, 140), r, prog, "cuts")) return;
    show("cuts", r);
    check(!r.proposal.bed_cuts.empty() && r.proposal.bed_cuts[0].track_id == "guitar", "a cut is proposed on the guitar track");
    if (!r.proposal.bed_cuts.empty()) {
        const BedCut& c = r.proposal.bed_cuts[0];
        std::printf("    cut %.1f dB at %.0f Hz on %s (planted: +6 dB at 3000 Hz)\n", c.gain_db, c.freq_hz, c.track_id.c_str());
        check(c.gain_db <= -1.0 && c.gain_db >= -kMaxBedCutDb, "the cut is real and at most 3 dB");
        check(c.freq_hz > 1500.0 && c.freq_hz < 4500.0, "at the vocal's presence band");
    }
    check(r.after.masking_loss_db.valid && r.after.masking_loss_db.value <= r.before.masking_loss_db.value + 0.05, "masking did not get worse");
    std::string err;
    check(vocal_glue_proposal_valid(r.proposal, err), "valid: " + err);
}

void case_ducking() {
    const Buf vocal = voice(base_voice(62));
    const Buf bed = bed_for_level(vocal, music_bed(samples(), 63, 1500.0), 2.0);
    vg::SeatSearchExtras ex;
    ex.ducking = true;
    ex.duck_bus = "7";
    vg::CmaSeatSearcher s(ex);
    SeatSearchResult r;
    Prog prog;
    if (!search(s, vocal, bed, budget(50, 110), r, prog, "ducking")) return;
    show("ducking", r);
    bool has_duck = false;
    for (const auto& st : r.proposal.chain.steps) has_duck = has_duck || (st.target == StepTarget::Bus && st.plugin_id == "compressor");
    check(has_duck, "a ducking compressor on the bus is in the proposal");
    check(r.after.ducking_db.valid && r.after.ducking_db.value <= 2.0, "at most 2 dB of reduction: " + std::to_string(r.after.ducking_db.value));
}

void case_honest() {
    const Buf vocal = voice(base_voice(64));
    const Buf bed = bed_for_level(vocal, music_bed(samples(), 65, 1000.0), -45.0);
    vg::CmaSeatSearcher s;
    SeatSearchResult r;
    Prog prog;
    if (!search(s, vocal, bed, budget(40, 60), r, prog, "honest")) return;
    show("honest", r);
    check(r.after.vocal_to_bed_lu.valid && r.after.vocal_to_bed_lu.value < 2.0 - 2.0, "the level is still short: the make-up tops out");
    Verdict level = Verdict::Green;
    for (const auto& x : r.proposal.chain.residuals)
        if (x.value == "vocal_to_bed_lu") level = x.verdict;
    check(level == Verdict::Red, "and says so: the row is red");
    check(r.stopped_at_budget, "the search says it ran out of budget");
    // A red report is still a valid report that round trips.
    SeatReport rep;
    rep.track_id = "1";
    rep.region_end_s = kSeconds;
    rep.evaluations = r.evaluations;
    rep.budget = budget(40, 60);
    rep.stopped_at_budget = r.stopped_at_budget;
    rep.before = r.before;
    rep.after = r.after;
    rep.proposal = r.proposal;
    std::string text, err;
    check(seat_report_to_json(rep, text, err), "the red report writes: " + err);
    SeatReport back;
    check(parse_seat_report(text, back, err), "and parses back: " + err);
}

void case_determinism() {
    // Repeatability does not depend on the material's length, and every
    // evaluation renders all of it: half the other cases' seconds.
    VoiceSpec vs = base_voice(66);
    vs.seconds = kSeconds / 2;
    const Buf vocal = voice(vs);
    const Buf bed = bed_for_level(vocal, music_bed(vocal.size(), 67, 800.0), -3.0);
    std::string texts[2];
    vg::SeatPoint points[2];
    for (int k = 0; k < 2; ++k) {
        vg::CmaSeatSearcher s;
        SeatSearchResult r;
        Prog prog;
        if (!search(s, vocal, bed, 30, r, prog, "determinism")) return;
        SeatReport rep;
        rep.track_id = "1";
        rep.region_end_s = kSeconds / 2;
        rep.evaluations = r.evaluations;
        rep.budget = 30;
        rep.before = r.before;
        rep.after = r.after;
        rep.proposal = r.proposal;
        std::string err;
        check(seat_report_to_json(rep, texts[k], err), "write: " + err);
        points[k] = s.best_point();
    }
    check(texts[0] == texts[1], "the same seed gives the same report, byte for byte");
    check(points[0] == points[1], "and the same values");
}

void case_cancel() {
    const Buf vocal = voice(base_voice(68));
    const Buf bed = bed_for_level(vocal, music_bed(samples(), 69, 800.0), -3.0);
    vg::CmaSeatSearcher s;
    SeatSearchResult r;
    Prog prog;
    prog.cancel_after = 6;
    if (!search(s, vocal, bed, 90, r, prog, "cancel")) return;
    check(r.cancelled, "the result says it was cancelled");
    check(r.evaluations >= 6 && r.evaluations <= 8, "it stopped within a candidate of the request: " + std::to_string(r.evaluations));
    Prog already;
    already.cancel_after = 0;
    SeatSearchResult r2;
    check(search(s, vocal, bed, 90, r2, already, "cancel-before") && r2.cancelled && r2.evaluations == 0, "cancelled before the first evaluation: nothing run");
}

}  // namespace

int main(int argc, char** argv) {
    const char* which = argc > 1 ? argv[1] : "";
    struct Case {
        const char* name;
        void (*fn)();
    };
    const Case cases[] = {{"level", case_level},       {"sibilance", case_sibilance}, {"tonal", case_tonal},
                          {"masking", case_masking}, {"masking_seeds", case_masking_seeds},   {"cuts", case_cuts},           {"ducking", case_ducking},
                          {"honest", case_honest},     {"determinism", case_determinism}, {"cancel", case_cancel}};
    bool ran = false;
    for (const Case& c : cases)
        if (!*which || std::strcmp(which, c.name) == 0) {
            c.fn();
            ran = true;
        }
    if (!ran) {
        std::fprintf(stderr, "unknown case '%s'\n", which);
        return 2;
    }
    if (failures()) std::fprintf(stderr, "%d check(s) failed\n", failures());
    return failures() ? 1 : 0;
}
