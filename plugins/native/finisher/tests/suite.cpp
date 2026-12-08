// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Finisher (the master processor) against its bars, as a host sees
// it: exact latency in both qualities, identity with every amount at 0, the
// Range as a ceiling at the output, the true-peak ceiling (a 16x reference
// meter), the loudness kept per profile, block-size independence, the
// level-matched A/B, and the harness's common checks.
#include <cmath>
#include <string>

#include "sonora/native/finisher.h"
#include "suite_common.h"
#include "suite_loudness.h"

namespace sonora::native::suites {

namespace {

using namespace finisher_checks;

const Config kOff = {{"depth", 0.0f},    {"open", 0.0f},    {"dynamics", 0.0f}, {"width", 0.0f},
                     {"ambience", 0.0f}, {"balance", 0.0f}, {"guard", 0.0f}, {"low_cut", 0.0f}};
// Level match off wherever a test reads the stages' own gain: it would
// compensate it.
const Config kSpectralOnly = {{"depth", 100.0f},  {"open", 0.0f},    {"dynamics", 0.0f},    {"width", 0.0f},
                              {"ambience", 0.0f}, {"balance", 0.0f}, {"guard", 0.0f},       {"level_match", 0.0f},
                              {"low_cut", 0.0f}};

// The true-peak ceiling (dBTP, 4x, ADR-0356): hot programme with every lift
// engaged (white noise band-limited at 20 kHz, as programme is: a 4x
// detector reads what a 4x BS.1770 meter reads), and a sine at fs/4 and 45
// degrees whose samples read -3 dBFS and whose peak between them reads
// 0 dBTP, which a sample-peak ceiling lets by. Output true peak by the 16x
// reference meter, over the ceiling. Content right up to Nyquist (unfiltered
// white noise) can read up to 0.7 dB over on that reference, as
// dsp::LookaheadLimiter's own header records; its figure is in the note.
void output_ceiling(Suite& s) {
    Chans noise = measure::noise(kFs, -1.0, settle_seconds() / 2.0, 21);
    const Chans full_band = noise;
    measure::band_limit_and_fade(noise, kFs, 20000.0);
    Chans inter = measure::silence(kFs, 2.0);
    for (auto& ch : inter)
        for (std::size_t i = 0; i < ch.size(); ++i)
            ch[i] = static_cast<float>(std::sin(1.5707963267948966 * static_cast<double>(i) + 0.7853981633974483));
    for (double ceiling : {-1.0, -3.0}) {
        const Config lifts = {{"depth", 100.0f}, {"range", 6.0f}, {"open", 100.0f},
                              {"ceiling_dbtp", static_cast<float>(ceiling)}};
        const Chans y = run(s, lifts, noise);
        const double tp = true_peak_dbtp(y);
        const double tp_full = true_peak_dbtp(run(s, lifts, full_band));
        s.check_le("ceiling " + std::to_string(ceiling) + " dBTP, hot noise to 20 kHz: true peak - ceiling", tp - ceiling,
                   s.bar("guard_over_db"), "dB",
                   "true peak " + std::to_string(tp) + " dBTP; unfiltered, to Nyquist: " + std::to_string(tp_full - ceiling) +
                       " dB over (not held)");
        const Chans z = run(s, {{"depth", 0.0f}, {"open", 0.0f}, {"dynamics", 0.0f}, {"width", 0.0f},
                                {"ambience", 0.0f}, {"balance", 0.0f}, {"level_match", 0.0f},
                                {"ceiling_dbtp", static_cast<float>(ceiling)}},
                            inter);
        const double tz = true_peak_dbtp(z);
        s.check_le("ceiling " + std::to_string(ceiling) + " dBTP, fs/4 sine at 45 deg (0 dBTP in): true peak - ceiling",
                   tz - ceiling, s.bar("guard_over_db"), "dB", "true peak " + std::to_string(tz) + " dBTP");
    }
}

// The densest laws (Rock 3.0, Electronic 2.6 at 100 %) with every lift on and
// the compressor at its default and at 100 %: the ceiling still holds the
// true peak, read by the 16x reference.
void dense_profiles_ceiling(Suite& s) {
    Chans noise = measure::noise(kFs, -1.0, settle_seconds() / 2.0, 23);
    measure::band_limit_and_fade(noise, kFs, 20000.0);
    auto probe = s.make();
    const ParamInfo& profile = probe->descriptor().params[measure::param_index(*probe, "profile")];
    for (std::uint32_t i = 0; i < profile.choice_count; ++i) {
        const std::string id = profile.choices[i];
        if (id != "Rock" && id != "Electronic") continue;
        for (float dynamics : {30.0f, 100.0f}) {
            const Config c = {{"depth", 100.0f}, {"range", 6.0f}, {"open", 100.0f}, {"profile", static_cast<float>(i)},
                              {"dynamics", dynamics}, {"ceiling_dbtp", -1.0f}};
            const double tp = true_peak_dbtp(run(s, c, noise));
            s.check_le(id + ", Dynamics " + std::to_string(static_cast<int>(dynamics)) + " %, hot noise to 20 kHz: true peak - ceiling",
                       tp + 1.0, s.bar("guard_over_db"), "dB", "true peak " + std::to_string(tp) + " dBTP");
        }
    }
}

}  // namespace

measure::Config finisher_golden_config() {
    return {{"depth", 100.0f}, {"speed", 2.0f}, {"open", 100.0f}, {"dynamics", 100.0f}, {"width", 100.0f}};
}

int finisher(const measure::Args& args) {
    Suite s("finisher", [] { return make_finisher(); }, args);
    identity(s, kOff);
    range_ceiling(s, kSpectralOnly);
    output_ceiling(s);
    dense_profiles_ceiling(s);
    const Config golden = finisher_golden_config();
    Config busy = golden;
    busy.push_back({"match", 1.0f});
    block_independence(s, busy);
    level_match(s, kSpectralOnly);
    loudness_in_out(s, {}, "defaults, ");
    loudness_in_out(s, golden, "golden settings, ");
    measure::check_latency(s, {{"Live", {}}, {"High", {{"quality", 1.0f}}}});
    measure::check_nonfinite(s, golden);
    measure::check_reset(s, golden);
    measure::check_denormals(s, golden);
    measure::check_zipper(s, golden);
    measure::check_golden(s, golden);
    measure::check_cpu(s, golden, "");
    // High is the other selectable quality: it is held to the same class.
    Config high = golden;
    high.push_back({"quality", 1.0f});
    measure::check_cpu(s, high, ", High");
    // The low guard's worst case (ADR-0356 section 9): the white-ish programme
    // is far under every target's bass, Amount 100 / Range 6 asks for the most.
    measure::check_cpu(s, {{"depth", 100.0f}, {"range", 6.0f}, {"profile", 3.0f}}, ", Amount 100 Range 6 Acoustic");
    return s.finish();
}

}  // namespace sonora::native::suites
