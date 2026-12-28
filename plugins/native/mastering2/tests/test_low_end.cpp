// SPDX-License-Identifier: GPL-3.0-or-later
//
// Stage 5 (ADR-0389 section 7; plan section 7, rows 11 to 17): more weight on
// kick and toms and nothing else moved, the low end evened without going past
// 4 dB, harmonics a small speaker plays, and no boost under 40 Hz.
#include <memory>

#include "low_end.h"
#include "low_signals.h"

using namespace m2_test;
using namespace sonora::native;
namespace le = sonora::native::mastering2::low_end;
namespace m2 = sonora::native::mastering2;

namespace {

std::unique_ptr<Processor> stage(float level, float hit_db, float harmonics) {
    auto p = m2::make_low_end();
    p->set_param(le::kLevel, level);
    p->set_param(le::kHit, hit_db);
    p->set_param(le::kHarmonics, harmonics);
    CHECK(p->prepare(kFs, 128, 2));
    return p;
}

Chans through(Processor& p, const Chans& x) { return aligned(render(p, x), p.latency()); }

double change_db(const Chans& y, const Chans& x, double lo, double hi, std::size_t from = 0) {
    // As much of the input as there is output: the output is shorter by the latency.
    const std::vector<float> same(x[0].begin(), x[0].begin() + static_cast<std::ptrdiff_t>(y[0].size()));
    return db(band_power(y[0], lo, hi, from) / band_power(same, lo, hi, from));
}

void neutral() {
    auto p = stage(0.0f, 0.0f, 0.0f);
    p->set_param(le::kMonoWidth, 100.0f);
    const Chans x = noise(48000, 0.4, 3u);
    const Chans y = render(*p, x);
    CHECK(max_diff(y, x, p->latency()) < 1e-5, "%g", max_diff(y, x, p->latency()));
}

void hits_get_weight() {
    const Programme p = low_programme(8.0);
    auto s = stage(0.0f, 2.0f, 0.0f);  // the Bass macro at +50 %
    const Chans y = through(*s, p.x);

    const std::vector<double> in = band(p.x[0], 60.0, 100.0), out = band(y[0], 60.0, 100.0);
    const double gained = db(hit_power(out, p.hits, true) / hit_power(in, p.hits, true));
    CHECK(gained > 1.5 && gained < 2.5, "hit windows gain %.2f dB", gained);
    const double between = db(hit_power(out, p.hits, false) / hit_power(in, p.hits, false));
    CHECK(between < 0.6, "between the hits: %.2f dB", between);

    for (double f = 280.0; f < 16000.0; f *= 1.2599) {
        const double d = change_db(y, p.x, f * 0.891, f * 1.122);
        CHECK(std::fabs(d) < 0.5, "%.0f Hz moved by %.2f dB", f, d);
    }
    CHECK(change_db(y, p.x, 10.0, 34.0) < 0.1, "under 40 Hz: %.2f dB", change_db(y, p.x, 10.0, 34.0));

    // The hits stay hits: the band's crest loses less than 1 dB.
    const auto crest = [](const std::vector<double>& v) {
        double top = 0.0;
        for (const double a : v) top = std::max(top, std::fabs(a));
        return 20.0 * std::log10(top) - db(power(v, 0, v.size()));
    };
    const double lost = crest(band(p.x[0], 40.0, 100.0)) - crest(band(y[0], 40.0, 100.0));
    CHECK(lost < 1.0, "crest lost %.2f dB", lost);
}

// Deviation of the 1/6-octave levels, 60-250 Hz, from their own line.
double spread(const std::vector<double>& level) {
    const double n = static_cast<double>(level.size());
    double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    for (std::size_t i = 0; i < level.size(); ++i) {
        const double x = static_cast<double>(i);
        sx += x;
        sy += level[i];
        sxx += x * x;
        sxy += x * level[i];
    }
    const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx), base = (sy - slope * sx) / n;
    double sum = 0.0;
    for (std::size_t i = 0; i < level.size(); ++i) {
        const double d = level[i] - base - slope * static_cast<double>(i);
        sum += d * d;
    }
    return std::sqrt(sum / n);
}

void uneven_low_end_is_evened() {
    // Steady noise with a hump at 85 Hz, a hole at 140 and a smaller hump at
    // 210. Its true levels are the filters', so the noise's own scatter over a
    // few seconds is not counted as unevenness.
    const sonora::dsp::FilterSpec shape[] = {{sonora::dsp::Shape::Peak, 85.0, 2.5, 6.0},
                                             {sonora::dsp::Shape::Peak, 140.0, 2.5, -5.0},
                                             {sonora::dsp::Shape::Peak, 210.0, 3.0, 3.0}};
    Chans x = noise(static_cast<std::size_t>(20.0 * kFs), 0.2, 91u, 1);
    for (const auto& s : shape) {
        const auto c = sonora::dsp::design_matched(s, kFs);
        sonora::dsp::BiquadState st;
        for (float& v : x[0]) v = static_cast<float>(st.tick(c, v));
    }
    x.push_back(x[0]);
    auto p = stage(100.0f, 0.0f, 0.0f);
    const Chans y = through(*p, x);
    const std::size_t from = static_cast<std::size_t>(10.0 * kFs);

    std::vector<double> before, after;
    for (int k = 0; k <= 12; ++k) {
        const double f = 60.0 * std::pow(2.0, k / 6.0);
        double level = 0.0;
        for (const auto& s : shape) level += 20.0 * std::log10(std::abs(sonora::dsp::response(sonora::dsp::design_matched(s, kFs), f, kFs)));
        before.push_back(level);
        after.push_back(level + change_db(y, x, f * 0.944, f * 1.059, from));
    }
    const double a = spread(before), b = spread(after);
    CHECK(b < 0.6 * a, "spread %.2f dB, was %.2f", b, a);

    float gains[le::kBands];
    dynamic_cast<m2::LowEndSide&>(*p).level_gains(gains);
    for (const float g : gains) CHECK(std::fabs(g) <= 4.0f, "a band is moved by %.2f dB", double(g));
    CHECK(std::fabs(change_db(y, x, 1000.0, 8000.0, from)) < 0.1, "the mids moved");
    CHECK(change_db(y, x, 10.0, 34.0, from) < 0.1, "under 40 Hz: %.2f dB", change_db(y, x, 10.0, 34.0, from));
}

// Evening the bass does not flatten the kick.
void leveller_leaves_hits() {
    const Programme p = low_programme(16.0);
    auto s = stage(100.0f, 0.0f, 0.0f);
    const Chans y = through(*s, p.x);
    const std::vector<double> in = band(p.x[0], 40.0, 100.0), out = band(y[0], 40.0, 100.0);
    const auto contrast = [&](const std::vector<double>& v) {
        return db(hit_power(v, p.hits, true) / hit_power(v, p.hits, false));
    };
    CHECK(contrast(in) - contrast(out) < 1.0, "hits lost %.2f dB over what is between them",
          contrast(in) - contrast(out));
}

void harmonics() {
    const std::size_t n = 48000 * 4;
    Chans x = zeros(n);
    for (std::size_t i = 0; i < n; ++i) x[0][i] = x[1][i] = static_cast<float>(0.3 * std::sin(2.0 * kPi * 55.0 * i / kFs));
    // Something in 100-250 Hz to be compared with.
    for (std::size_t i = 0; i < n; ++i) {
        const auto v = static_cast<float>(0.08 * std::sin(2.0 * kPi * 173.0 * i / kFs));
        x[0][i] += v;
        x[1][i] += v;
    }
    auto p = stage(0.0f, 0.0f, 50.0f);
    const Chans y = through(*p, x);
    const std::size_t from = 48000;
    const double rise = change_db(y, x, 100.0, 250.0, from) - change_db(y, x, 40.0, 100.0, from);
    CHECK(rise > 1.5, "100-250 over 40-100 Hz rises %.2f dB", rise);

    // One tone, harmonics full on: everything above 2 kHz is what the envelope
    // and any alias left.
    Chans tone = zeros(n);
    for (std::size_t i = 0; i < n; ++i) tone[0][i] = tone[1][i] = static_cast<float>(0.5 * std::sin(2.0 * kPi * 82.0 * i / kFs));
    auto full = stage(0.0f, 0.0f, 100.0f);
    const Chans z = through(*full, tone);
    const double residue = db(power(band(z[0], 2000.0, 20000.0), from, z[0].size()));
    CHECK(residue < -80.0, "above 2 kHz: %.1f dBFS", residue);
}

void silence_is_silence() {
    Programme p = low_programme(3.0);
    for (auto& c : p.x) c.resize(static_cast<std::size_t>(10.0 * kFs), 0.0f);
    auto s = stage(100.0f, 4.0f, 100.0f);
    const Chans y = render(*s, p.x);
    double tail = 0.0;
    for (std::size_t i = static_cast<std::size_t>(9.0 * kFs); i < y[0].size(); ++i) tail = std::max(tail, std::fabs(double(y[0][i])));
    CHECK(tail < 1e-6, "%g after six seconds of silence", tail);
}

// The same programme after no silence and after some sounds the same, so a
// host that ran the stage before play renders what a fresh one does. Both
// leads are whole control periods (256), so the clocks agree.
void silence_before_does_not_count() {
    const auto n = static_cast<std::size_t>(1.0 * kFs);
    const std::size_t at = static_cast<std::size_t>(0.1 * kFs), lead = 40 * 256;
    Chans x = zeros(n), late = zeros(n + lead);
    for (std::size_t i = 0; i < n; ++i) {
        double v = 0.05 * std::sin(2.0 * kPi * 100.0 * i / kFs);
        // A kick inside the detector's first 150 ms.
        if (i >= at) v += 0.8 * std::exp(-(i - at) / (0.08 * kFs)) * std::sin(2.0 * kPi * 60.0 * (i - at) / kFs);
        x[0][i] = x[1][i] = late[0][lead + i] = late[1][lead + i] = static_cast<float>(v);
    }
    auto a = stage(100.0f, 4.0f, 0.0f), b = stage(100.0f, 4.0f, 0.0f);
    const double w = max_diff(render(*b, late), render(*a, x), lead);
    CHECK(w < 1e-9, "%g apart", w);
}

}  // namespace

int main() {
    silence_before_does_not_count();
    neutral();
    hits_get_weight();
    uneven_low_end_is_evened();
    leveller_leaves_hits();
    harmonics();
    silence_is_silence();
    return finish("mastering2 low end");
}
