// SPDX-License-Identifier: GPL-3.0-or-later
#include "gl_shape.h"

#include <cstdio>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <utility>
#include <complex>

#include "gl_filters.h"
#include "sonora/dsp/fft.h"

namespace sonora::analyze::guitar_layer {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr std::uint32_t kFrame = 4096;
constexpr double kPresenceHz = 3162.0, kPresenceQ = 0.7;
constexpr double kAirShelfHz = 9000.0;
// The fizz cut is a shelf from just under the band, not a bell: a bell
// centred in 5-9 kHz leaves the band's edges nearly uncut, so the band's
// power hardly moved under a dark reference's ceiling. The air shelf above
// 9 kHz gives back what the cut takes from the top.
constexpr double kFizzShelfHz = 4500.0;
constexpr double kMaxShelfDb = 18.0, kMaxFizzCutDb = 30.0;
constexpr int kPasses = 12;
constexpr double kSettledDb = 0.25;
constexpr double kFizzMarginDb = 0.15;

struct Power {
    double presence = 0.0, air = 0.0, fizz = 0.0, broad = 0.0;
};

double rel_db(double band, double broad) { return band > 0.0 && broad > 0.0 ? 10.0 * std::log10(band / broad) : -200.0; }

// Power per band of x[first, last), Hann frames of kFrame with half overlap.
Power band_power(const std::vector<float>& x, std::size_t first, std::size_t last, double rate) {
    Power p;
    last = std::min(last, x.size());
    if (last <= first) return p;
    dsp::RealFft fft;
    fft.prepare(kFrame);
    std::vector<double> frame(kFrame);
    std::vector<std::complex<double>> bins(kFrame / 2 + 1);
    const double bin_hz = rate / kFrame;
    const double top = std::min(kBroadHighHz, 0.45 * rate);
    for (std::size_t at = first; at < last; at += kFrame / 2) {
        for (std::uint32_t i = 0; i < kFrame; ++i) {
            const std::size_t s = at + i;
            const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * (i + 0.5) / kFrame);
            frame[i] = s < last ? w * x[s] : 0.0;
        }
        fft.forward(frame.data(), bins.data());
        for (std::size_t k = 1; k < bins.size(); ++k) {
            const double hz = double(k) * bin_hz, e = std::norm(bins[k]);
            if (hz >= kBroadLowHz && hz < top) p.broad += e;
            if (hz >= kPresenceLowHz && hz < kPresenceHighHz) p.presence += e;
            if (hz >= api::kLayerFizzLowHz && hz < api::kLayerFizzHighHz) p.fizz += e;
            if (hz >= kAirLowHz && hz < std::min(kAirHighHz, top)) p.air += e;
        }
    }
    return p;
}

std::vector<float> run_chain(const std::vector<float>& x, double rate, double presence_db, double air_db,
                             double fizz_cut_db) {
    std::vector<float> y = x;
    filter_in_place(y, {peaking(kPresenceHz, kPresenceQ, presence_db, rate), high_shelf(kAirShelfHz, air_db, rate),
                        high_shelf(kFizzShelfHz, -fizz_cut_db, rate)});
    return y;
}

double worst_of(const std::vector<double>& v) {
    double w = -200.0;
    for (const double d : v) w = std::max(w, d);
    return w;
}

}  // namespace

Bands measure_bands(const std::vector<float>& x, double rate) {
    const Power p = band_power(x, 0, x.size(), rate);
    return {rel_db(p.presence, p.broad), rel_db(p.air, p.broad), rel_db(p.fizz, p.broad)};
}

std::vector<double> fizz_windows_db(const std::vector<float>& x, double rate) {
    std::vector<double> out;
    const std::size_t w = std::size_t(std::lround(rate));
    for (std::size_t at = 0; at < x.size(); at += w) {
        const std::size_t end = std::min(x.size(), at + w);
        double e = 0.0;
        for (std::size_t i = at; i < end; ++i) e += double(x[i]) * x[i];
        if (end - at < w / 4 || 10.0 * std::log10(e / double(end - at) + 1e-30) < kFizzWindowGateDb) continue;
        const Power p = band_power(x, at, end, rate);
        out.push_back(rel_db(p.fizz, p.broad));
    }
    return out;
}

ShapeTarget layer_target(const Bands& guitar, const Bands* reference, const api::LayerSettings& s) {
    ShapeTarget t;
    if (reference) {
        t.presence_db = reference->presence_db;
        t.air_db = reference->air_db;
        t.fizz_db = reference->fizz_db;
    } else {
        t.presence_db = guitar.presence_db + kDefaultPresenceOverGuitarDb;
        t.air_db = guitar.air_db + kDefaultAirOverGuitarDb;
        t.fizz_db = guitar.fizz_db;
    }
    t.presence_db += s.presence_db;
    t.air_db += s.air_db;
    return t;
}

bool shape_layer(std::vector<float>& layer, double rate, const ShapeTarget& t, const api::LayerSettings& s,
                 ShapeResult& out, std::string& error) {
    out = ShapeResult{};
    filter_in_place(layer, {highpass(s.low_cut_hz, 0.5412, rate), highpass(s.low_cut_hz, 1.3066, rate)});
    const double ceiling = t.fizz_db + s.fizz_tolerance_db;
    double gp = 0.0, ga = 0.0, gf = 0.0;
    std::vector<float> y = layer;
    bool settled = false;
    for (int pass = 0; pass < kPasses && !settled; ++pass) {
        y = run_chain(layer, rate, gp, ga, gf);
        out.after = measure_bands(y, rate);
        out.worst_fizz_db = worst_of(fizz_windows_db(y, rate));
        const double dp = t.presence_db - out.after.presence_db, da = t.air_db - out.after.air_db;
        const double over = out.worst_fizz_db - (ceiling - kFizzMarginDb);
        settled = std::fabs(dp) < kSettledDb && std::fabs(da) < kSettledDb && over <= 0.0;
        if (settled) break;
        gp = std::clamp(gp + dp, -kMaxShelfDb, kMaxShelfDb);
        ga = std::clamp(ga + da, -kMaxShelfDb, kMaxShelfDb);
        // The rule is a ceiling: the cut only ever deepens.
        if (over > 0.0) gf = std::min(kMaxFizzCutDb, gf + over + kFizzMarginDb);
    }
    // Out of passes: the shelves stay where they got to, but the ceiling is
    // the rule, so the cut keeps deepening until it holds; at the deepest cut
    // the air shelf, which also feeds 5-9 kHz, comes down instead.
    for (int guard = 0; !settled && guard < 2 * kPasses; ++guard) {
        y = run_chain(layer, rate, gp, ga, gf);
        out.after = measure_bands(y, rate);
        out.worst_fizz_db = worst_of(fizz_windows_db(y, rate));
        const double over = out.worst_fizz_db - (ceiling - kFizzMarginDb);
        if (over <= 0.0) break;
        if (gf < kMaxFizzCutDb) {
            gf = std::min(kMaxFizzCutDb, gf + over + kFizzMarginDb);
        } else if (ga > -kMaxShelfDb) {
            ga = std::max(-kMaxShelfDb, ga - over - kFizzMarginDb);
        } else {
            break;
        }
    }
    if (out.worst_fizz_db > ceiling) {
        // The plan's rule is never above the ceiling: no render rather than a fizzy one.
        char msg[160];
        std::snprintf(msg, sizeof msg,
                      "guitar-layer: the 5-9 kHz band stays %.1f dB over its ceiling at the deepest cut; "
                      "raise the fizz tolerance or use a brighter reference",
                      out.worst_fizz_db - ceiling);
        error = msg;
        return false;
    }
    out.presence_gain_db = gp;
    out.air_gain_db = ga;
    out.fizz_cut_db = gf;
    if (std::fabs(t.presence_db - out.after.presence_db) > 1.0)
        out.notes.push_back("presence could not reach its target");
    if (std::fabs(t.air_db - out.after.air_db) > 1.0) out.notes.push_back("air could not reach its target");
    layer = std::move(y);
    return true;
}

bool set_level(std::vector<float>& layer, const std::vector<float>& guitar, double level_db) {
    double el = 0.0, eg = 0.0;
    for (const float v : layer) el += double(v) * v;
    for (const float v : guitar) eg += double(v) * v;
    if (!(el > 0.0) || !(eg > 0.0)) return false;
    const double rl = std::sqrt(el / double(layer.size())), rg = std::sqrt(eg / double(guitar.size()));
    const double g = rg / rl * std::pow(10.0, level_db / 20.0);
    for (float& v : layer) v = static_cast<float>(v * g);
    return true;
}

}  // namespace sonora::analyze::guitar_layer
