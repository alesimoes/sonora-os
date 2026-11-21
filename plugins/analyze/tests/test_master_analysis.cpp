// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant's measurements (ADR-0318 §3, plan S2) and the pieces
// the search stands on: the diagnosis agrees with the ADR-0046 pass on every
// figure they share and finds a known imbalance, the mono-sum loss and the
// low-end side read what the signal holds, the Sonora curve is ADR-0046's
// table anchored, the excerpt picks the loud and the quiet parts, the real
// renderer keeps latency exact and meters gain reduction, and the seed chain
// only lists parameters the processors have.
#include <chrono>
#include <cmath>
#include <fstream>
#include <sstream>

#include "master_excerpt.h"
#include "master_pipeline.h"
#include "master_renderer.h"
#include "master_space.h"
#include "master_synth.h"
#include "sonora/analyze/mastering_rules.h"
#include "sonora/native/eq.h"
#include "sonora/native/imager.h"
#include "sonora/native/mastering.h"
#include "sonora/native/multiband.h"

using namespace sonora::analyze;
using namespace sonora::analyze::mtest;
namespace mst = sonora::analyze::master;
namespace nat = sonora::native;

namespace {

MasterDiagnosis diagnose(const StereoBuffer& b, const SpectralTarget& curve = mst::sonora_curve()) {
    mst::MasterAnalyser a;
    MasterDiagnosis d;
    std::string err;
    check(a.measure(b, curve, d, err), "measure: " + err);
    return d;
}

void test_agrees_with_adr0046() {
    MixSpec m;
    m.seconds = 12.0;
    const StereoBuffer b = make_mix(m);
    const MasterDiagnosis d = diagnose(b);
    std::vector<std::vector<float>> planar = {b.left, b.right};
    MemorySource src(planar, b.sample_rate);
    MixAnalysis a;
    std::string err;
    check(analyse_mix(src, RunOptions{}, a, err), "ADR-0046 pass runs");
    check(std::fabs(d.integrated_lufs - a.integrated_lufs) < 1e-6, "integrated LUFS is ADR-0046's");
    check(std::fabs(d.true_peak_dbtp - a.true_peak_dbtp) < 1e-6, "true peak is ADR-0046's");
    check(std::fabs(d.loudness_range_lu - a.loudness_range_lu) < 1e-6, "LRA is ADR-0046's");
    check(std::fabs(d.crest_db - a.crest_db) < 1e-6 && std::fabs(d.correlation - a.correlation) < 1e-9,
          "crest and correlation are ADR-0046's");
    check(std::fabs(d.integrated_lufs - m.lufs) < 0.05, "the synthetic mix lands on its asked loudness");
    // The balanced mix is the curve: every valid band within a dB of it.
    double worst = 0.0;
    for (int i = 0; i < kThirdOctaveBands; ++i) {
        check(d.band_valid[i], "all 27 bands valid at 48 kHz");
        worst = std::max(worst, std::fabs(d.deviation_db[i]));
    }
    check(worst < 1.0, "a balanced mix deviates from the curve by under 1 dB (worst " + std::to_string(worst) + ")");
}

void test_finds_the_imbalance() {
    MixSpec m;
    m.seconds = 12.0;
    m.bump_db = 4.0;
    const MasterDiagnosis d = diagnose(make_mix(m));
    int at250 = 0;
    for (int i = 0; i < kThirdOctaveBands; ++i)
        if (kThirdOctaveHz[i] == 250.0) at250 = i;
    check(d.deviation_db[at250] > 3.0 && d.deviation_db[at250] < 4.6,
          "+4 dB at 250 Hz reads about +4 dB (read " + std::to_string(d.deviation_db[at250]) + ")");
    check(std::fabs(d.deviation_db[kThirdOctaveBands - 1]) < 1.2, "a far band is not dragged by the anchor");
}

void test_stereo_measures() {
    // L = -R: out of phase. Mono fold loses everything, side is all there is.
    StereoBuffer b;
    b.sample_rate = kRate;
    const std::size_t n = 48000 * 4;
    b.left.resize(n);
    b.right.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const float s = 0.1f * std::sin(2.0f * 3.14159265f * 60.0f * float(i) / 48000.0f) +
                        0.1f * std::sin(2.0f * 3.14159265f * 1000.0f * float(i) / 48000.0f);
        b.left[i] = s;
        b.right[i] = -s;
    }
    MasterDiagnosis d = diagnose(b);
    check(d.correlation < -0.99, "L = -R: correlation -1");
    check(d.low_side_db > 30.0, "L = -R: side dominates the low end");
    int at1k = 0;
    for (int i = 0; i < kThirdOctaveBands; ++i)
        if (kThirdOctaveHz[i] == 1000.0) at1k = i;
    check(d.mono_loss_db[at1k] > 20.0, "L = -R: the 1 kHz band is lost in mono");

    // L = R: nothing lost, no side.
    b.right = b.left;
    d = diagnose(b);
    check(d.correlation > 0.999 && d.low_side_db < -60.0, "L = R: correlation 1, no side");
    check(d.mono_loss_db[at1k] < 0.05, "L = R: no mono loss");

    // Uncorrelated: the fold loses 3 dB.
    Rng rng(5);
    for (std::size_t i = 0; i < n; ++i) {
        b.left[i] = float(0.2 * (rng.uniform() - 0.5));
        b.right[i] = float(0.2 * (rng.uniform() - 0.5));
    }
    d = diagnose(b);
    check(std::fabs(d.mono_loss_db[at1k] - 3.0) < 0.5, "uncorrelated noise loses about 3 dB in mono");
}

void test_refusals() {
    mst::MasterAnalyser a;
    MasterDiagnosis d;
    std::string err;
    StereoBuffer tiny;
    tiny.left.assign(1000, 0.1f);
    tiny.right.assign(1000, 0.1f);
    check(!a.measure(tiny, mst::sonora_curve(), d, err) && err.find("too short") != std::string::npos, "short audio refused");
    StereoBuffer silent;
    silent.left.assign(48000 * 2, 0.0f);
    silent.right.assign(48000 * 2, 0.0f);
    check(!a.measure(silent, mst::sonora_curve(), d, err) && err.find("silent") != std::string::npos, "silence refused");
}

void test_low_rate_marks_bands_invalid() {
    MixSpec m;
    m.seconds = 6.0;
    StereoBuffer b = make_mix(m);
    // Keep only the first 4 s at a pretend 16 kHz rate: the top bands cannot be held.
    b.sample_rate = 16000.0;
    const MasterDiagnosis d = diagnose(b);
    check(!d.band_valid[kThirdOctaveBands - 1] && d.band_valid[10], "a 16 kHz file has no 16 kHz band, keeps the mids");
    for (int i = 0; i < kThirdOctaveBands; ++i)
        if (!d.band_valid[i]) check(d.deviation_db[i] == 0.0, "an invalid band carries no figure");
}

void test_curve() {
    const SpectralTarget c = mst::sonora_curve();
    double sum = 0.0;
    int n = 0;
    for (int i = 0; i < kThirdOctaveBands; ++i)
        if (kThirdOctaveHz[i] >= 500.0 && kThirdOctaveHz[i] <= 2000.0) {
            sum += c.band_db[i];
            ++n;
        }
    check(std::fabs(sum / n) < 1e-9, "the curve is anchored: 500 Hz to 2 kHz averages 0");
    check(c.band_db[4] > c.band_db[12] && c.band_db[26] < c.band_db[12], "bass emphasis, treble roll-off");
    // The knots are ADR-0046's table, to the digit.
    std::ifstream f(RULES_PATH);
    std::stringstream ss;
    ss << f.rdbuf();
    MasteringRules rules;
    std::string err;
    check(parse_mastering_rules(ss.str(), rules, err), "rules parse: " + err);
    for (int k = 0; k < mst::kCurveKnots; ++k) check(rules.target_db[k] == mst::kKnotDb[k], "knot equals ADR-0046's table");
    // A reference is a shape: loudness does not enter.
    MixSpec m;
    m.seconds = 8.0;
    m.shelf_db = -6.0;
    StereoBuffer ref = make_mix(m), loud = ref;
    scale(loud, 3.0);
    SpectralTarget a, b;
    check(mst::reference_curve(ref, "mine.wav", a, err) && mst::reference_curve(loud, "mine.wav", b, err), "reference curve");
    check(a.source == CurveSource::Reference && a.reference_name == "mine.wav", "name echoed as given");
    double worst = 0.0;
    for (int i = 0; i < kThirdOctaveBands; ++i) worst = std::max(worst, std::fabs(a.band_db[i] - b.band_db[i]));
    check(worst < 1e-6, "the reference curve is level-independent");
    check(a.band_db[24] < c.band_db[24] - 3.0, "a reference rolled off above 6 kHz reads as such");
}

void test_excerpt() {
    MixSpec m;
    m.seconds = 40.0;
    m.quiet_intro_s = 14.0;
    const StereoBuffer song = make_mix(m);
    mst::Excerpt ex;
    std::string err;
    check(mst::pick_excerpt(song, 12.0, 6.0, ex, err), "excerpt: " + err);
    check(ex.loud.left.size() == std::size_t(12 * 48000), "loud excerpt is 12 s");
    check(ex.loud_start >= std::size_t(14 * 48000) - 48000, "the loud excerpt sits in the loud part");
    check(ex.has_quiet && ex.quiet.left.size() == std::size_t(6 * 48000), "a quiet excerpt of 6 s");
    check(ex.quiet_start + ex.quiet.left.size() <= std::size_t(14 * 48000) + 48000, "the quiet excerpt sits in the intro");
    check(lufs_of(ex.loud) > lufs_of(ex.quiet) + 10.0, "loud is well above quiet");
    // Shorter than the loud excerpt: the song is the excerpt, no quiet part.
    mst::Excerpt whole;
    check(mst::pick_excerpt(song, 60.0, 6.0, whole, err) && whole.loud.left.size() == song.left.size() && !whole.has_quiet,
          "a song shorter than the excerpt is its own excerpt");
    // Below -40 LUFS is silence, not a quiet part.
    MixSpec s;
    s.seconds = 30.0;
    s.quiet_intro_s = 12.0;
    s.quiet_db = -50.0;
    const StereoBuffer deep = make_mix(s);
    mst::Excerpt d2;
    check(mst::pick_excerpt(deep, 12.0, 6.0, d2, err) && (!d2.has_quiet || d2.quiet_start >= std::size_t(12 * 48000)),
          "material below -40 LUFS is not a quiet excerpt");
}

nat::Descriptor const& descriptor_of(const std::string& plugin) {
    static auto eq = nat::make_eq();
    static auto mb = nat::make_multiband();
    static auto im = nat::make_imager();
    static auto ma = nat::make_mastering();
    if (plugin == "eq") return eq->descriptor();
    if (plugin == "multiband") return mb->descriptor();
    if (plugin == "imager") return im->descriptor();
    return ma->descriptor();
}

bool has_param(const nat::Descriptor& d, const std::string& id, float* lo = nullptr, float* hi = nullptr) {
    for (std::uint32_t i = 0; i < d.param_count; ++i)
        if (id == d.params[i].id) {
            if (lo) *lo = d.params[i].min;
            if (hi) *hi = d.params[i].max;
            return true;
        }
    return false;
}

// Every id the seed lists exists, every searched bound sits inside the
// descriptor's range, and the encoding round-trips.
void test_space_matches_descriptors() {
    MixSpec m;
    m.seconds = 12.0;
    m.bump_db = 6.0;
    m.shelf_db = -5.0;
    m.sub_side = 0.6;
    const MasterDiagnosis d = diagnose(make_mix(m));
    mst::ExtraMeasures x;
    x.spread_db = {8.0, 2.0, 2.0};
    x.sub_db = -3.0;
    const ChainProposal seed = mst::build_seed({d, x, LoudnessTarget{}});
    std::string why;
    check(seed.steps.size() == 4 && seed.steps.back().plugin_id == "mastering", "eq, multiband, imager, console");
    for (const auto& s : seed.steps)
        for (const auto& p : s.params) check(has_param(descriptor_of(s.plugin_id), p.id), "the seed's " + s.plugin_id + "." + p.id + " exists");
    const auto dims = mst::master_dims(seed);
    check(dims.size() > 12 && dims.size() <= 32, "a search space of a few dozen values (" + std::to_string(dims.size()) + ")");
    for (const auto& dim : dims) {
        const auto& s = seed.steps[dim.step];
        float lo = 0, hi = 0;
        check(has_param(descriptor_of(s.plugin_id), s.params[dim.param].id, &lo, &hi), "searched id exists");
        check(dim.lo >= lo - 1e-3 && dim.hi <= hi + 1e-3, "bounds of " + s.params[dim.param].id + " inside the descriptor's");
    }
    const auto u = mst::encode_point(dims, seed);
    const ChainProposal back = mst::decode_point(dims, seed, u);
    for (const auto& dim : dims)
        check(std::fabs(back.steps[dim.step].params[dim.param].value - seed.steps[dim.step].params[dim.param].value) < 1e-9 ||
                  seed.steps[dim.step].params[dim.param].value < dim.lo || seed.steps[dim.step].params[dim.param].value > dim.hi,
              "encode/decode round trip");
    // The console holds the destination's ceiling, auto-level off, look-ahead on.
    const ProposalStep* con = mst::find_step(seed, "mastering");
    check(mst::find_param(*con, "ceiling")->value == -2.0 && mst::find_param(*con, "auto_level")->value == 0.0 &&
              mst::find_param(*con, "latency")->value == 1.0,
          "ceiling, auto-level off and look-ahead set");
    // The +6 dB bump at 250 Hz gets a cut there; the wide sub gets a narrower low width.
    const ProposalStep* eq = mst::find_step(seed, "eq");
    const ProposalParam* f1 = mst::find_param(*eq, "bell1_freq");
    check(f1 && f1->value > 180.0 && f1->value < 350.0 && mst::find_param(*eq, "bell1_gain")->value < -2.0,
          "a cut near 250 Hz");
    check(mst::find_param(*mst::find_step(seed, "imager"), "width_low")->value < 100.0, "the wide low end is narrowed");
    check(mst::find_param(*eq, "hpf_on") != nullptr, "sub-bass excess switches the high-pass on");
    check(mst::find_param(*mst::find_step(seed, "multiband"), "b1_ratio")->value > 1.2, "a swinging low band gets compression");
    // Pruning drops what changes nothing and keeps the console.
    ChainProposal idle = seed;
    for (auto& s : idle.steps)
        for (auto& p : s.params) {
            if (p.id.find("_gain") != std::string::npos && s.plugin_id == "eq") p.value = 0.0;
            if (p.id.find("_ratio") != std::string::npos && s.plugin_id == "multiband") p.value = 1.0;
            if (p.id.rfind("width_", 0) == 0) p.value = 100.0;
            if (p.id == "hpf_on" || p.id == "output") p.value = 0.0;
        }
    const ChainProposal pruned = mst::prune_neutral(idle);
    check(pruned.steps.size() == 1 && pruned.steps[0].plugin_id == "mastering", "an all-neutral chain is only the console");
    // A gain move past the console's range spills into the eq output.
    ChainProposal g = mst::with_gain_delta(pruned, 20.0);
    const ProposalStep* geq = mst::find_step(g, "eq");
    const double console_gain = mst::find_param(*mst::find_step(g, "mastering"), "gain")->value;
    check(geq && console_gain == 12.0 && std::fabs(mst::find_param(*geq, "output")->value - (6.0 + 20.0 - 12.0)) < 1e-9,
          "a +20 dB move is 12 on the console and the rest on the eq");
}

// Latency is compensated whatever the console reports, and the gain-reduction
// meter reads the limiter and nothing else.
void test_renderer() {
    StereoBuffer in;
    in.sample_rate = kRate;
    const std::size_t n = 48000 * 2;
    in.left.assign(n, 0.0f);
    in.right.assign(n, 0.0f);
    in.left[20000] = 0.5f;
    in.right[20000] = 0.5f;
    ProposalStep con;
    con.plugin_id = "mastering";
    con.params = {{"ceiling", -0.5}, {"latency", 1.0}, {"gain", 0.0}};
    ChainProposal c;
    c.steps = {con};
    mst::NativeMasterRenderer r;
    StereoBuffer out;
    double gp = 0, ga = 0;
    std::string err;
    check(r.render(c, in, out, gp, ga, err), "render: " + err);
    check(out.left.size() == n && out.right.size() == n, "same length");
    std::size_t at = 0;
    for (std::size_t i = 0; i < n; ++i)
        if (std::fabs(out.left[i]) > std::fabs(out.left[at])) at = i;
    check(at == 20000, "the click comes out where it went in (latency compensated), at " + std::to_string(at));
    check(gp < 0.01, "a click under the ceiling is not gain reduction");

    // The same click +12 dB hot against a -6 dBTP ceiling: the limiter works.
    ChainProposal hot = c;
    hot.steps[0].params = {{"ceiling", -6.0}, {"latency", 1.0}, {"gain", 12.0}};
    StereoBuffer loud;
    loud.sample_rate = kRate;
    loud.left.assign(n, 0.0f);
    loud.right.assign(n, 0.0f);
    for (std::size_t i = 0; i < n; ++i) loud.left[i] = loud.right[i] = 0.2f * std::sin(0.05f * float(i));
    check(r.render(hot, loud, out, gp, ga, err), "hot render: " + err);
    check(gp > 3.0 && ga > 0.5, "the limiter's reduction is metered (peak " + std::to_string(gp) + ")");
    float peak = 0.0f;
    for (float v : out.left) peak = std::max(peak, std::fabs(v));
    check(peak <= std::pow(10.0f, -6.0f / 20.0f) + 0.01f, "the ceiling holds");

    ChainProposal bad;
    bad.steps = {ProposalStep{StepTarget::Track, "", "nonsuch", {}, "", "", std::nullopt}};
    check(!r.render(bad, in, out, gp, ga, err) && err.find("nonsuch") != std::string::npos, "an unknown plugin is refused");
    ChainProposal badparam = c;
    badparam.steps[0].params.push_back({"no_such_param", 1.0});
    check(!r.render(badparam, in, out, gp, ga, err) && err.find("no_such_param") != std::string::npos, "an unknown parameter is refused");
}

}  // namespace

// One render and one measurement of the whole chain, timed: what a search
// evaluation costs, printed so the PR can quote it.
void test_cost_of_an_evaluation() {
    MixSpec m;
    m.seconds = 16.0;
    m.bump_db = 4.0;
    const StereoBuffer song = make_mix(m);
    const MasterDiagnosis d = diagnose(song);
    mst::ExtraMeasures x;
    const ChainProposal seed = mst::build_seed({d, x, LoudnessTarget{}});
    mst::NativeMasterRenderer r;
    mst::MasterAnalyser a;
    StereoBuffer out;
    double gp = 0, ga = 0;
    std::string err;
    using clock = std::chrono::steady_clock;
    const auto t0 = clock::now();
    check(r.render(seed, song, out, gp, ga, err), "render: " + err);
    const auto t1 = clock::now();
    check(r.render(seed, song, out, gp, ga, err), "second render: " + err);
    const auto t2 = clock::now();
    MasterDiagnosis after;
    check(a.measure(out, mst::sonora_curve(), after, err), "measure: " + err);
    const auto t3 = clock::now();
    auto ms = [](clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
    std::printf("master evaluation of 16 s stereo: first render %.0f ms, reused render %.0f ms, measure %.0f ms\n", ms(t1 - t0),
                ms(t2 - t1), ms(t3 - t2));
}

int main() {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    test_cost_of_an_evaluation();
    test_agrees_with_adr0046();
    test_finds_the_imbalance();
    test_stereo_measures();
    test_refusals();
    test_low_rate_marks_bands_invalid();
    test_curve();
    test_excerpt();
    test_space_matches_descriptors();
    test_renderer();
    if (failures()) return 1;
    std::puts("analyze_master_analysis: ok");
    return 0;
}
