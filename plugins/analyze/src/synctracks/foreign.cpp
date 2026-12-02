// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/foreign.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <vector>
#include <cstdint>

#include "sonora/dsp/fft.h"

namespace sonora::analyze::synctracks {

namespace {

constexpr int kBands = 8;
constexpr double kLowestHz = 50.0;  // octaves 50 Hz .. 12.8 kHz (4.2c)
using Bands = std::array<double, kBands>;

// One transform size for every segment: the attack ([peak, end], at most
// 30 ms) and its 10 ms before fit in it zero-padded, and its bins (23 Hz at
// 48 kHz) are finer than the lowest octave.
std::uint32_t fft_size(double rate) {
    std::uint32_t n = 256;
    while (double(n) < rate / 40.0) n *= 2;
    return n;
}

int band_of(double hz) {
    if (hz < kLowestHz) return -1;
    const int b = int(std::floor(std::log2(hz / kLowestHz)));
    return b < kBands ? b : -1;
}

struct BandMeter {
    dsp::RealFft fft;
    std::vector<double> frame;
    std::vector<std::complex<double>> spec;
    std::vector<int> band;  // per bin

    bool prepare(double rate) {
        const std::uint32_t n = fft_size(rate);
        if (!fft.prepare(n)) return false;
        frame.assign(n, 0.0);
        spec.assign(n / 2 + 1, {});
        band.assign(n / 2 + 1, -1);
        for (std::size_t k = 1; k < band.size(); ++k) band[k] = band_of(double(k) * rate / double(n));
        return true;
    }

    // Mean power per band of x[from, to) (rectangular, zero-padded), added to `out`.
    void add_segment(const std::vector<float>& x, std::int64_t from, std::int64_t to, Bands& out) {
        const std::int64_t n = std::int64_t(frame.size());
        to = std::min(to, from + n);
        if (to <= from) return;
        std::fill(frame.begin(), frame.end(), 0.0);
        for (std::int64_t i = from; i < to; ++i)
            if (i >= 0 && i < std::int64_t(x.size())) frame[std::size_t(i - from)] = x[std::size_t(i)];
        add_spectrum(1.0 / double(to - from), out);
    }

    void add_spectrum(double scale, Bands& out) {
        fft.forward(frame.data(), spec.data());
        for (std::size_t k = 1; k < spec.size(); ++k)
            if (band[k] >= 0) out[std::size_t(band[k])] += scale * std::norm(spec[k]);
    }
};

double percentile90(std::vector<double>& v) {
    if (v.empty()) return 0.0;
    const std::size_t k = std::size_t(std::floor(0.9 * double(v.size() - 1)));
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(k), v.end());
    return v[k];
}

}  // namespace

void measure_amplitude(const std::vector<const std::vector<float>*>& members, double rate, std::vector<Onset>& onsets) {
    BandMeter bm;
    if (!bm.prepare(rate)) return;
    const std::int64_t before = std::int64_t(std::llround(0.010 * rate));
    for (Onset& o : onsets) {
        Bands post{}, pre{};
        const std::int64_t peak = std::int64_t(std::llround(o.peak));
        // At least 20 ms after the peak (deviation, ADR-0353 amendments): a
        // soft onset's `end` is peak + 5 ms, too short to hold one period of
        // a bass note, whose rise then read as its -20 dB pluck alone.
        const std::int64_t end = std::max(peak + std::int64_t(std::llround(0.020 * rate)), std::int64_t(std::llround(o.end)));
        const std::int64_t start = std::int64_t(std::llround(o.start));
        for (const auto* m : members) {
            bm.add_segment(*m, peak, end, post);
            bm.add_segment(*m, start - before, start, pre);
        }
        Bands rise{};
        for (int k = 0; k < kBands; ++k) rise[std::size_t(k)] = std::max(0.0, post[std::size_t(k)] - pre[std::size_t(k)]);
        // A_i as the amplitude of the power rise, not the timing band's flux
        // peak (deviation, ADR-0353 amendments): in a 2.7 ms window a bass
        // fundamental sits in the excluded DC bin, so a -25 dB hat's flux
        // read 0.5 of the bass notes' (S21) and no level rule could see it.
        double sum = 0.0;
        for (double v : rise) sum += v;
        o.amp = float(std::sqrt(sum));
    }
}

void mark_foreign(std::vector<Onset>& onsets, double window) {
    // The faint rule alone (4.2c, 2026-12-01): the spectral clause is
    // withdrawn; bleed above 0.1 of A_top is the acoustic-copy rule's
    // (copy_rule.h), which needs the matches.
    std::vector<double> near;
    std::vector<double> all;
    for (const Onset& o : onsets) all.push_back(o.amp);
    std::vector<double> tmp(all);
    const double unit_top = percentile90(tmp);
    std::size_t lo = 0, hi = 0;
    for (std::size_t i = 0; i < onsets.size(); ++i) {
        // Onsets are in time order: a sliding window.
        while (onsets[i].peak - onsets[lo].peak > window) ++lo;
        while (hi < onsets.size() && onsets[hi].peak - onsets[i].peak <= window) ++hi;
        double top = unit_top;
        if (hi - lo >= 8) {
            near.assign(all.begin() + std::ptrdiff_t(lo), all.begin() + std::ptrdiff_t(hi));
            top = percentile90(near);
        }
        const double a = onsets[i].amp;
        onsets[i].foreign = top > 0.0 && a < 0.1 * top;
    }
}

std::vector<Onset> own_onsets(const std::vector<Onset>& onsets, double rate) {
    std::vector<Onset> out;
    const Onset* prev = nullptr;
    const double reach = 0.050 * rate;
    for (const Onset& o : onsets) {
        if (o.foreign || o.beating) continue;  // 00.3: a beating zone is ignored the same way
        const bool tail = prev && !o.transient && o.strength < 0.5f * prev->strength && o.peak - prev->peak < reach;
        prev = &o;
        if (!tail) out.push_back(o);
    }
    return out;
}

std::size_t foreign_count(const std::vector<Onset>& onsets) {
    return std::size_t(std::count_if(onsets.begin(), onsets.end(), [](const Onset& o) { return o.foreign; }));
}

}  // namespace sonora::analyze::synctracks
