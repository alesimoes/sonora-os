// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Mastering against quality.json: the checks every processor runs, and the
// ceiling on the 16x reference. What each stage does, and the console's
// switching, auditions and readings, are in the native_mastering2_* tests.
#include <cmath>
#include <string>

#include "sonora/measure/measure.h"
#include "sonora/native/mastering2.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

void ceiling(Suite& s) {
    const double fs = 48000.0;
    double worst = -400.0;
    for (const Chans& x : {measure::noise(fs, -3.0, 2.0, 41u), measure::sine(fs, 997.0, -1.0, 2.0),
                           measure::sine(fs, 55.0, -1.0, 2.0)}) {
        for (const float ceil : {-0.3f, -3.0f}) {
            auto p = s.make();
            measure::apply(*p, {{"destination", 3.0f}, {"ceiling_dbtp", ceil}, {"s13_drive", 12.0f}});
            p->prepare(fs, 128, 2);
            const Chans y = measure::render(*p, x);
            for (const auto& ch : y) {
                worst = std::fmax(worst, measure::to_db(measure::reference_true_peak(ch, 0.3)) - ceil);
            }
        }
    }
    s.check_le("true peak over the ceiling, +12 dB hot, 16x reference (dB re ceiling)", worst,
               s.bar("ceiling.max_dbtp"), "dB");
}

Config everything_on() {
    Config c;
    for (const char* id : {"s03_on", "s04_on", "s05_on", "s06_on", "s07_on", "s08_on", "s09_on", "s10_on", "s11_on",
                           "s12_on"}) {
        c.push_back({id, 1.0f});
    }
    for (const auto& kv : Config{{"s03_bell1_gain", -2.0f}, {"s03_high_gain", 1.0f}, {"s06_lf_boost", 2.0f},
                                 {"s07_threshold", -18.0f}, {"s08_b1_threshold", -24.0f}, {"s10_attack", 2.0f},
                                 {"s11_width_high", 120.0f}, {"s12_drive", 2.0f}, {"s13_drive", 6.0f}}) {
        c.push_back(kv);
    }
    return c;
}

}  // namespace

// What a Master run typically turns on.
measure::Config mastering2_golden_config() {
    return {{"s03_on", 1.0f},        {"s03_hpf_on", 1.0f},     {"s03_bell1_gain", -2.0f}, {"s03_high_gain", 1.5f},
            {"s05_on", 1.0f},        {"s07_on", 1.0f},         {"s07_threshold", -20.0f}, {"s09_on", 1.0f},
            {"s11_on", 1.0f},        {"s11_width_high", 115.0f}, {"s13_drive", 4.0f}};
}

int mastering2(const measure::Args& args) {
    Suite s("mastering2", make_mastering2, args);
    ceiling(s);
    const Config golden = mastering2_golden_config();
    // Without the image stage: widened, its crossovers' phase moves the peak of
    // the correlation by a sample or two, which is no delay a host can take out.
    Config line = golden;
    line.push_back({"s11_on", 0.0f});
    measure::check_latency(s, {{"default", {}}, {"high quality", {{"quality", 1.0f}}}, {"golden, image off", line}});
    measure::check_nonfinite(s, golden);
    measure::check_reset(s, golden);
    measure::check_denormals(s, golden);
    measure::check_zipper(s, everything_on());
    measure::check_golden(s, golden);
    if (args.cpu) {
        measure::check_cpu(s, golden, "typical master");
        measure::check_cpu(s, everything_on(), "every stage on, live", false);
        Config high = everything_on();
        high.push_back({"quality", 1.0f});
        measure::check_cpu(s, high, "every stage on, high", false);
    }
    return s.finish();
}

}  // namespace sonora::native::suites
