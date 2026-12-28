// SPDX-License-Identifier: GPL-3.0-or-later
#include "root_partials.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "sonora/dsp/fft.h"
#include "sonora/pitch/tracker.h"

namespace sonora::pitch::roots {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kLowRate = 6000.0;      // what the signal is brought down to, about
constexpr double kLowestPartialHz = 30.0;
constexpr double kHighestPartialHz = 1500.0;
// Long enough to part the root and the fifth of a chord on C2 (33 Hz) and to
// place a partial within a hertz; its Hann window weighs mostly the middle
// 70 ms. 90, 120 and 170 ms did no better on synthetic riffs (ADR-0413 section 8).
constexpr double kWindowSeconds = 0.140;
constexpr double kLevelSeconds = 0.030;
constexpr double kPartialRangeDb = 45.0;  // partials this far under the loudest are noise
constexpr std::size_t kMaxPartials = 48;

constexpr int kHarmonics = 10;
constexpr double kDecay = 0.85;           // each harmonic counts this much of the one before
constexpr double kSigmaCents = 25.0;
constexpr double kReachCents = 60.0;
// The share of the root itself (or of its 5th and 7th partials, which a power
// chord's shared sub-octave does not have) at which a root counts in full.
constexpr double kPresence = 0.35;
constexpr double kAbsent = 0.3;           // the score's factor without any

// Within this of a harmonic of the root, or of its fifth, a partial is explained.
constexpr double kExplainCents = 40.0;
// Further up than the score's own harmonics: counted to the 10th only, a bright
// low string left its upper half unexplained and the octave above, whose 10th is
// the root's 20th, won. Past these the harmonics lie closer than kExplainCents
// tells apart.
constexpr double kExplainHarmonics = 20.0, kExplainFifths = 13.0;

double cents_of(double hz) { return hz_to_cents(hz, 440.0); }

// A windowed-sinc low-pass at half the way to the new rate's image band, kept
// every `factor` samples; sample i of the result is input sample i * factor.
std::vector<double> brought_down(const std::vector<float>& x, std::size_t factor) {
    const auto half = std::ptrdiff_t(4 * factor);
    std::vector<double> h(std::size_t(2 * half + 1));
    double sum = 0.0;
    for (std::ptrdiff_t i = -half; i <= half; ++i) {
        const double t = double(i) / double(factor);
        const double sinc = i == 0 ? 1.0 : std::sin(kPi * t) / (kPi * t);
        const double w = 0.5 + 0.5 * std::cos(kPi * double(i) / double(half + 1));
        h[std::size_t(i + half)] = sinc * w;
        sum += sinc * w;
    }
    std::vector<double> out(x.size() / factor + 1, 0.0);
    const auto n = std::ptrdiff_t(x.size());
    for (std::size_t k = 0; k < out.size(); ++k) {
        const auto centre = std::ptrdiff_t(k * factor);
        double y = 0.0;
        for (std::ptrdiff_t i = std::max(-half, -centre); i <= half && centre + i < n; ++i) {
            const double v = double(x[std::size_t(centre + i)]);
            if (std::isfinite(v)) y += h[std::size_t(i + half)] * v;
        }
        out[k] = y / sum;
    }
    return out;
}

double level_db(const std::vector<double>& x, std::ptrdiff_t centre, std::ptrdiff_t span) {
    const std::ptrdiff_t from = std::max<std::ptrdiff_t>(0, centre - span / 2);
    const std::ptrdiff_t to = std::min(std::ptrdiff_t(x.size()), centre + span / 2 + 1);
    double sum = 0.0;
    for (std::ptrdiff_t i = from; i < to; ++i) sum += x[std::size_t(i)] * x[std::size_t(i)];
    return to > from ? 10.0 * std::log10(sum / double(to - from) + 1e-20) : -200.0;
}

class Ear {
public:
    explicit Ear(double rate) : rate_(rate), window_(std::size_t(kWindowSeconds * rate)) {
        std::uint32_t size = 1024;
        while (size < 3 * window_.size()) size *= 2;
        fft_.prepare(size);
        in_.resize(size);
        spectrum_.resize(size / 2 + 1);
        for (std::size_t i = 0; i < window_.size(); ++i)
            window_[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * (double(i) + 0.5) / double(window_.size()));
    }

    void partials(const std::vector<double>& x, std::ptrdiff_t centre, std::vector<Partial>& out) {
        std::fill(in_.begin(), in_.end(), 0.0);
        const std::ptrdiff_t first = centre - std::ptrdiff_t(window_.size() / 2);
        for (std::size_t i = 0; i < window_.size(); ++i) {
            const std::ptrdiff_t at = first + std::ptrdiff_t(i);
            if (at >= 0 && at < std::ptrdiff_t(x.size())) in_[i] = window_[i] * x[std::size_t(at)];
        }
        fft_.forward(in_.data(), spectrum_.data());
        const double bin = rate_ / double(fft_.size());
        const auto lo = std::size_t(kLowestPartialHz / bin);
        const std::size_t hi = std::min(std::size_t(kHighestPartialHz / bin), spectrum_.size() - 2);
        double loudest = 0.0;
        for (std::size_t k = lo; k <= hi; ++k) loudest = std::max(loudest, std::abs(spectrum_[k]));
        out.clear();
        if (!(loudest > 1e-12)) return;
        const double least = loudest * std::pow(10.0, -kPartialRangeDb / 20.0);
        for (std::size_t k = std::max<std::size_t>(lo, 1); k <= hi; ++k) {
            const double a = std::abs(spectrum_[k - 1]), b = std::abs(spectrum_[k]), c = std::abs(spectrum_[k + 1]);
            if (b < least || b < a || b <= c) continue;
            // The top of a parabola through the three, in dB: exact to a few cents
            // for a Hann lobe this finely sampled.
            const double la = std::log(a + 1e-30), lb = std::log(b), lc = std::log(c + 1e-30);
            const double den = la - 2.0 * lb + lc;
            const double off = den < 0.0 ? std::clamp(0.5 * (la - lc) / den, -0.5, 0.5) : 0.0;
            out.push_back({cents_of((double(k) + off) * bin), std::sqrt(b / loudest)});
        }
        if (out.size() <= kMaxPartials) return;
        std::nth_element(out.begin(), out.begin() + std::ptrdiff_t(kMaxPartials), out.end(),
                         [](const Partial& p, const Partial& q) { return p.weight > q.weight; });
        out.resize(kMaxPartials);
        std::sort(out.begin(), out.end(), [](const Partial& p, const Partial& q) { return p.cents < q.cents; });
    }

private:
    double rate_;
    std::vector<double> window_, in_;
    std::vector<std::complex<double>> spectrum_;
    dsp::RealFft fft_;
};

// The share of the frame's amplitude that the root's harmonics and its fifth's
// account for. It tells a power chord's root from the octave above it, which
// leaves the root, the fifth and their odd harmonics unexplained. Cubed: on
// synthetic chords with a thin root the octave won without it.
double explained_by_chord(const Frame& f, double cents) {
    double near = 0.0, all = 0.0;
    for (const Partial& p : f.partials) {
        const double amplitude = p.weight * p.weight;
        all += amplitude;
        const double ratio = std::exp2((p.cents - cents) / 1200.0);
        const auto close = [&](double base, double most) {
            const double h = std::round(ratio / base);
            return h >= 1.0 && h <= most && std::fabs(1200.0 * std::log2(ratio / (base * h))) <= kExplainCents;
        };
        if (close(1.0, kExplainHarmonics) || close(1.5, kExplainFifths)) near += amplitude;
    }
    return all > 0.0 ? near / all : 0.0;
}

}  // namespace

bool listen(const std::vector<float>& mono, uint32_t rate, std::vector<Frame>& out, const std::atomic<bool>* cancel,
            std::atomic<int>* percent) {
    const auto factor = std::max<std::size_t>(1, std::size_t(double(rate) / kLowRate));
    const std::vector<double> x = brought_down(mono, factor);
    const double low_rate = double(rate) / double(factor);
    Ear ear(low_rate);
    out.assign(std::size_t(double(mono.size()) / (kHopSeconds * rate)) + 1, Frame{});
    const auto span = std::ptrdiff_t(kLevelSeconds * low_rate);
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (cancel && cancel->load()) return false;
        if (percent) percent->store(int(90 * i / out.size()));
        const auto centre = std::ptrdiff_t(std::llround(double(i) * kHopSeconds * low_rate));
        out[i].level_db = level_db(x, centre, span);
        ear.partials(x, centre, out[i].partials);
    }
    return true;
}

Fit fit_root(const Frame& f, double cents) {
    // The interval of harmonic h over the root.
    static const std::vector<double> above = [] {
        std::vector<double> c;
        for (int h = 1; h <= kHarmonics; ++h) c.push_back(1200.0 * std::log2(double(h)));
        return c;
    }();
    double found[kHarmonics] = {};
    double sum = 0.0, strongest = 0.0, energy = 0.0, all = 0.0, offset = 0.0, offset_weight = 0.0, w = 1.0;
    for (const Partial& p : f.partials) all += std::pow(p.weight, 4.0);  // weight^2 is the amplitude
    auto from = f.partials.begin();
    for (int h = 0; h < kHarmonics; ++h, w *= kDecay) {
        const double want = cents + above[std::size_t(h)];
        from = std::lower_bound(from, f.partials.end(), want - kReachCents,
                                [](const Partial& p, double c) { return p.cents < c; });
        const Partial* best = nullptr;
        double heard = 0.0, off = 0.0;
        for (auto it = from; it != f.partials.end() && it->cents <= want + kReachCents; ++it) {
            const double d = it->cents - want;
            const double v = it->weight * std::exp(-0.5 * (d / kSigmaCents) * (d / kSigmaCents));
            if (v > heard) {
                heard = v;
                off = d;
                best = &*it;
            }
        }
        if (best == nullptr) continue;
        found[h] = heard;
        strongest = std::max(strongest, heard);
        sum += w * heard;
        energy += std::pow(best->weight, 4.0);
        offset += w * heard * off;
        offset_weight += w * heard;
    }
    Fit fit;
    fit.cents = cents;
    if (!(strongest > 0.0) || !(all > 0.0)) return fit;
    const double presence = std::max(found[0], 0.5 * (found[4] + found[6])) / strongest;
    const double chord = explained_by_chord(f, cents);
    fit.score = sum * chord * chord * chord * (kAbsent + (1.0 - kAbsent) * std::min(1.0, presence / kPresence));
    fit.explained = std::min(1.0, energy / all);
    fit.cents = cents + offset / offset_weight;
    return fit;
}

}  // namespace sonora::pitch::roots
