// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a processor that matches levels (common/dsp level_match.h) promises on
// programme: the track is as loud as it was and does not clip where it did not.
#include <cmath>

#include "sonora/dsp/math.h"
#include "sonora/measure/measure.h"

namespace sonora::measure {

Chans hits(double fs, double dbfs_peak, double seconds) {
    // 60 Hz decaying by half every 55 ms, twice a second: a kick's body, with
    // the crest factor (about 12 dB) a level match has to live with.
    const double a = dsp::db_to_gain(dbfs_peak);
    const auto every = static_cast<std::size_t>(0.5 * fs);
    Chans x = silence(fs, seconds);
    for (auto& c : x) {
        for (std::size_t i = 0; i < c.size(); ++i) {
            const double t = static_cast<double>(i % every) / fs;
            c[i] = static_cast<float>(a * std::exp(-t / 0.08) * std::cos(dsp::kTwoPi * 60.0 * t));
        }
    }
    return x;
}

void check_level_matched(Suite& s, const Config& c, const std::string& what) {
    const double lowest_db = s.bar("level_match.lowest_db"), highest_db = s.bar("level_match.highest_db");
    const double fs = 48000.0;
    struct Signal {
        const char* name;
        Chans x;
    };
    Signal signals[] = {{"hits at -2 dBFS", hits(fs, -2.0, 4.0)}, {"noise at -12 dBFS", noise(fs, -12.0, 4.0, 99u)}};
    for (Signal& sig : signals) {
        auto p = s.make();
        apply(*p, c);
        if (!p->prepare(fs, 128, 2)) {
            s.fail(what + ": prepare failed");
            return;
        }
        const std::uint32_t lat = p->latency();
        Chans padded = sig.x;
        for (auto& ch : padded) ch.resize(ch.size() + lat, 0.0f);
        Chans y = render(*p, padded);
        for (auto& ch : y) ch.erase(ch.begin(), ch.begin() + lat);
        // The level once the match has heard two hits; the peak from the start.
        const std::size_t from = static_cast<std::size_t>(fs);
        const double level = to_db(rms(y[0], from) / rms(sig.x[0], from));
        const double peak_db = to_db(measure::peak(y[0]) / measure::peak(sig.x[0]));
        s.check(what + ", " + sig.name + ": level out against in", level, highest_db,
                level >= lowest_db && level <= highest_db, "dB");
        s.check_le(what + ", " + sig.name + ": peak out over peak in", peak_db, 0.1, "dB");
    }
}

}  // namespace sonora::measure
