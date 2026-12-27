// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Filter against its bars (quality.json, ADR-0415): the small-signal
// response and the wet path's latency against the analytic ladder, the
// self-oscillation, the decay under it, the envelope both ways, stability
// under abuse, aliasing, then the common checks.
#include <cmath>
#include <string>
#include <vector>

#include "sonora/dsp/math.h"
#include "sonora/measure/measure.h"
#include "sonora/native/filter.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

std::string hz_name(double fs) { return std::to_string(static_cast<int>(fs)) + " Hz"; }

// An impulse small enough to leave the saturator linear.
void response(Suite& s) {
    const float kImpulse = 0.01f;
    for (double fs : measure::kRates) {
        for (float quality : {3.0f, 1.0f}) {
            for (int poles : {2, 4}) {
                auto p = s.make();
                measure::apply(*p, {{"cutoff", 800.0f}, {"resonance", 50.0f}, {"poles", poles == 4 ? 1.0f : 0.0f},
                                    {"quality", quality}});
                p->prepare(fs, 128, 2);
                Chans x = measure::silence(fs, 1.0);
                x[0][0] = x[1][0] = kImpulse;
                Chans y = measure::render(*p, x);
                for (float& v : y[0]) v /= kImpulse;
                double mag = 0.0, phase = 0.0;
                for (double f : {30.0, 100.0, 400.0, 800.0, 1600.0, 3200.0, 6400.0, 12000.0}) {
                    const auto want = ladder::small_signal(f, fs, ladder::oversampling_factor(quality), 800.0, 50.0, poles);
                    const double want_db = 20.0 * std::log10(std::abs(want));
                    if (want_db < s.bar("response_floor_db")) continue;
                    const auto got = measure::response_db_deg(y[0], f, fs, static_cast<double>(p->latency()));
                    mag = std::fmax(mag, std::fabs(got.first - want_db));
                    const double d = std::remainder(got.second - std::arg(want) * 180.0 / dsp::kPi, 360.0);
                    phase = std::fmax(phase, std::fabs(d));
                }
                const std::string what = std::to_string(poles) + " poles, quality " +
                                         std::to_string(static_cast<int>(quality)) + ", " + hz_name(fs);
                s.check_le("magnitude vs the ladder, " + what, mag, s.bar("response_db"), "dB");
                s.check_le("phase after the latency, " + what, phase, s.bar("phase_deg"), "deg");
            }
        }
    }
}

double frequency_of(const std::vector<float>& y, std::size_t from, double fs) {
    std::vector<double> ups;
    for (std::size_t i = from + 1; i < y.size(); ++i) {
        if (y[i - 1] < 0.0f && y[i] >= 0.0f) ups.push_back(static_cast<double>(i - 1) + -y[i - 1] / (y[i] - y[i - 1]));
    }
    if (ups.size() < 3) return 0.0;
    return fs * static_cast<double>(ups.size() - 1) / (ups.back() - ups.front());
}

void oscillation(Suite& s) {
    for (double fs : measure::kRates) {
        for (double cutoff : {200.0, 1000.0, 6000.0}) {
            auto p = s.make();
            measure::apply(*p, {{"cutoff", static_cast<float>(cutoff)}, {"resonance", 100.0f}});
            p->prepare(fs, 128, 2);
            const Chans y = measure::render(*p, measure::silence(fs, 3.0));
            const auto from = static_cast<std::size_t>(2.0 * fs);
            const std::string what = std::to_string(static_cast<int>(cutoff)) + " Hz cutoff, " + hz_name(fs);
            s.check_le("self-oscillation frequency, " + what,
                       std::fabs(frequency_of(y[0], from, fs) / cutoff - 1.0), s.bar("osc_freq_ratio"), "ratio");
            const double level = measure::to_db(measure::peak(y[0], from));
            s.check("self-oscillation level, " + what, level, s.bar("osc_max_dbfs"),
                    level >= s.bar("osc_min_dbfs") && level <= s.bar("osc_max_dbfs"), "dBFS");
        }
        auto p = s.make();
        measure::apply(*p, {{"cutoff", 1000.0f}, {"resonance", 80.0f}});
        p->prepare(fs, 128, 2);
        Chans x = measure::silence(fs, 2.0);
        x[0][0] = x[1][0] = 0.5f;
        const Chans y = measure::render(*p, x);
        s.check_le("under the edge an impulse dies away, " + hz_name(fs),
                   measure::to_db(measure::peak(y[0], static_cast<std::size_t>(1.5 * fs))), s.bar("decay_dbfs"), "dBFS");
    }
}

// A 4 kHz tone through a 200 Hz filter: shut with no envelope, open with the
// envelope five octaves up, and the other way round from 6.4 kHz downwards.
void envelope(Suite& s) {
    const double fs = 48000.0;
    const Chans x = measure::sine(fs, 4000.0, -12.0, 1.0);
    auto level = [&](float cutoff, float amount, float speed) {
        auto p = s.make();
        measure::apply(*p, {{"cutoff", cutoff}, {"resonance", 0.0f}, {"env_amount", amount}, {"env_sens", 36.0f},
                            {"response", speed}});
        p->prepare(fs, 128, 2);
        const Chans y = measure::render(*p, x);
        const auto from = static_cast<std::size_t>(0.5 * fs);
        return measure::to_db(measure::rms(y[0], from) / measure::rms(x[0], from));
    };
    for (float speed : {0.0f, 1.0f}) {
        const std::string what = speed > 0.5f ? ", fast" : ", smooth";
        s.check_le("envelope 0: 4 kHz shut by a 200 Hz cutoff" + what, level(200.0f, 0.0f, speed),
                   s.bar("envelope_shut_db"), "dB");
        const double open = level(400.0f, 5.0f, speed);
        s.check("envelope +5 octaves opens it" + what, open, -s.bar("envelope_open_db"),
                open >= -s.bar("envelope_open_db"), "dB");
        s.check_le("envelope -5 octaves shuts an open filter" + what, level(6400.0f, -5.0f, speed),
                   s.bar("envelope_shut_db"), "dB");
    }
}

// Hot noise, everything at maximum, the cutoff and poles jumping each 10 ms.
void stability(Suite& s) {
    for (double fs : measure::kRates) {
        for (float quality : {0.0f, 1.0f, 2.0f, 3.0f}) {
            auto p = s.make();
            measure::apply(*p, {{"resonance", 100.0f}, {"drive", 24.0f}, {"env_amount", 5.0f}, {"env_sens", 36.0f},
                                {"response", 1.0f}, {"quality", quality}});
            p->prepare(fs, 128, 2);
            std::vector<measure::Event> ev;
            const auto step = static_cast<std::uint64_t>(0.01 * fs);
            for (std::uint64_t i = 0; i < 100; ++i) {
                ev.push_back({i * step, ladder::kCutoff, i % 2 == 0 ? 50.0f : 12800.0f});
            }
            const Chans y = measure::render(*p, measure::noise(fs, 24.0, 1.0, 3u), ev);
            double worst = 0.0;
            bool finite = true;
            for (const auto& ch : y) {
                for (float v : ch) finite = finite && std::isfinite(v);
                worst = std::fmax(worst, measure::peak(ch));
            }
            const std::string what = "quality " + std::to_string(static_cast<int>(quality)) + ", " + hz_name(fs);
            s.check_le("stability, peak under abuse, " + what, finite ? worst : 1e9, s.bar("max_abs"), "linear");
        }
    }
}

void aliasing(Suite& s) {
    const double fs = 48000.0;
    for (float quality : {3.0f, 1.0f, 2.0f}) {
        auto p = s.make();
        measure::apply(*p, {{"cutoff", 12800.0f}, {"resonance", 0.0f}, {"drive", 12.0f}, {"quality", quality}});
        p->prepare(fs, 128, 2);
        const Chans y = measure::render(*p, measure::sine(fs, 5000.0, -18.0, 2.0));
        const double a = measure::alias_dbc(y[0], static_cast<std::size_t>(fs), fs, 5000.0);
        const std::string what = "aliasing, 5 kHz, drive 12 dB, quality " + std::to_string(static_cast<int>(quality));
        if (quality == 1.0f) s.check_le(what, a, s.bar("aliasing_dbc"), "dBc");
        else s.info(what, a, "dBc");
    }
}

}  // namespace

measure::Config filter_golden_config() {
    return {{"cutoff", 800.0f}, {"resonance", 60.0f}, {"env_amount", 2.0f}, {"drive", 6.0f}, {"quality", 1.0f}};
}

int filter(const measure::Args& args) {
    Suite s("filter", [] { return make_filter(); }, args);
    response(s);
    oscillation(s);
    envelope(s);
    stability(s);
    aliasing(s);
    const Config golden = filter_golden_config();
    // Latency by cross-correlation on the dry path: a low-pass delays its own
    // signal; the wet path's latency is the phase check above.
    const Config zip = {{"cutoff", 1000.0f}, {"resonance", 30.0f}, {"env_amount", 1.0f}};
    measure::check_common(s, golden,
                          {{"dry path, off", {{"mix", 0.0f}}},
                           {"dry path, 2x", {{"mix", 0.0f}, {"quality", 0.0f}}},
                           {"dry path, 4x", {{"mix", 0.0f}, {"quality", 1.0f}}},
                           {"dry path, 8x", {{"mix", 0.0f}, {"quality", 2.0f}}}},
                          &zip);
    return s.finish();
}

}  // namespace sonora::native::suites
