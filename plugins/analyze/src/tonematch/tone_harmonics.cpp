// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

#include "sonora/dsp/fft.h"
#include "sonora/pitch/segment.h"
#include "sonora/pitch/tracker.h"
#include "tone_audio.h"
#include "tone_notes.h"

namespace sonora::analyze::tonematch {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMinNoteMs = 150.0;
constexpr std::size_t kSkip = 2400;  // 50 ms: the pick's attack is not the sustain
constexpr std::uint32_t kWin = 8192, kFft = 16384;
constexpr double kPeakTol = 0.025;
constexpr double kH1Margin = 25.0;  // H1 must be within this of the strongest peak

struct NoteHarmonics {
    std::array<double, kHarmonicCount> rel_db{};  // H2..H7 against H1
    double thd_db = 0.0;                          // power sum of H2..H7 against H1
    double odd_even_db = 0.0;
    double level_db = 0.0;                        // RMS of the analysed window
};

class HarmonicAnalyser {
public:
    explicit HarmonicAnalyser(double rate) : rate_(rate), win_(kWin), buf_(kFft), spec_(kFft / 2 + 1) {
        fft_.prepare(kFft);
        for (std::uint32_t i = 0; i < kWin; ++i) {
            win_[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(kWin));
            wsum_ += win_[i];
        }
    }

    bool analyse(const std::vector<float>& x, const NoteSpan& n, NoteHarmonics& out) {
        const std::size_t a = n.start + kSkip;
        if (n.end > x.size() || a + kWin > n.end) return false;
        if ((kHarmonicCount + 1) * n.f0_hz > 0.45 * rate_) return false;
        std::fill(buf_.begin(), buf_.end(), 0.0);
        for (std::uint32_t i = 0; i < kWin; ++i) buf_[i] = double(x[a + i]) * win_[i];
        fft_.forward(buf_.data(), spec_.data());
        const double bin_hz = rate_ / double(kFft);
        // The amplitude of a sinusoid on a bin is |X| / (sum(w) / 2).
        const double norm = 2.0 / wsum_;
        double strongest = 0.0;
        const std::size_t lo = static_cast<std::size_t>(40.0 / bin_hz), hi = static_cast<std::size_t>(5000.0 / bin_hz);
        for (std::size_t b = lo; b < hi; ++b) strongest = std::max(strongest, std::abs(spec_[b]) * norm);
        std::array<double, kHarmonicCount + 1> level{};
        for (int h = 1; h <= kHarmonicCount + 1; ++h) {
            const double c = double(h) * n.f0_hz;
            const std::size_t b0 = static_cast<std::size_t>(std::max(1.0, std::floor((c * (1.0 - kPeakTol)) / bin_hz)));
            const std::size_t b1 = std::min(static_cast<std::size_t>(std::ceil((c * (1.0 + kPeakTol)) / bin_hz)), spec_.size() - 1);
            double m = 0.0;
            for (std::size_t b = b0; b <= b1; ++b) m = std::max(m, std::abs(spec_[b]) * norm);
            level[std::size_t(h) - 1] = 20.0 * std::log10(m + 1e-12);
        }
        if (level[0] < 20.0 * std::log10(strongest + 1e-12) - kH1Margin) return false;
        double thd = 0.0, odd = 0.0, even = 0.0;
        for (int h = 2; h <= kHarmonicCount + 1; ++h) {
            const double rel = level[std::size_t(h) - 1] - level[0];
            out.rel_db[std::size_t(h) - 2] = rel;
            const double p = std::pow(10.0, rel / 10.0);
            thd += p;
            (h % 2 ? odd : even) += p;
        }
        out.thd_db = power_db(thd);
        out.odd_even_db = power_db(odd) - power_db(even);
        out.level_db = power_db(mean_square(x, a, a + kWin));
        return true;
    }

private:
    double rate_;
    sonora::dsp::RealFft fft_;
    std::vector<double> win_, buf_;
    std::vector<std::complex<double>> spec_;
    double wsum_ = 0.0;
};

// Least squares slope of y on x.
bool slope_of(const std::vector<double>& xs, const std::vector<double>& ys, double& slope) {
    const double n = double(xs.size());
    double mx = 0.0, my = 0.0;
    for (std::size_t i = 0; i < xs.size(); ++i) mx += xs[i], my += ys[i];
    mx /= n, my /= n;
    double sxx = 0.0, sxy = 0.0;
    for (std::size_t i = 0; i < xs.size(); ++i) sxx += (xs[i] - mx) * (xs[i] - mx), sxy += (xs[i] - mx) * (ys[i] - my);
    if (!(sxx > 1e-9)) return false;
    slope = sxy / sxx;
    return true;
}

}  // namespace

bool track_notes(const std::vector<float>& x, double rate, std::vector<NoteSpan>& notes, std::string& why) {
    notes.clear();
    sonora::pitch::YinConfig cfg;
    cfg.hop_ms = 10.0;
    sonora::pitch::YinTracker tracker(cfg);
    sonora::pitch::Contour contour;
    if (!tracker.track(x, static_cast<std::uint32_t>(rate), contour, why)) return false;
    std::vector<sonora::pitch::Note> found;
    if (!sonora::pitch::segment_notes(contour, found, why)) return false;
    const std::size_t min_len = static_cast<std::size_t>(kMinNoteMs * 0.001 * rate);
    for (const auto& n : found) {
        if (n.end - n.start < min_len) continue;
        notes.push_back({n.start, n.end, sonora::pitch::cents_to_hz(n.median_cents, cfg.a4_hz)});
    }
    if (notes.empty()) why = "no sustained monophonic note found";
    return !notes.empty();
}

void fill_harmonics(const std::vector<float>& x, double rate, const std::vector<NoteSpan>& notes, FeatureValue& levels,
                    FeatureValue& odd_even, FeatureValue& slope) {
    levels.valid = odd_even.valid = slope.valid = false;
    HarmonicAnalyser an(rate);
    std::vector<NoteHarmonics> hs;
    for (const auto& n : notes) {
        NoteHarmonics h;
        if (an.analyse(x, n, h)) hs.push_back(h);
    }
    if (hs.size() < 2) return;
    for (int k = 0; k < kHarmonicCount; ++k) {
        double m = 0.0;
        for (const auto& h : hs) m += h.rel_db[std::size_t(k)];
        levels.values[std::size_t(k)] = m / double(hs.size());
    }
    double oe = 0.0;
    for (const auto& h : hs) oe += h.odd_even_db;
    odd_even.values[0] = oe / double(hs.size());
    levels.valid = odd_even.valid = true;
    if (hs.size() < 3) return;
    std::vector<double> lv, thd;
    for (const auto& h : hs) lv.push_back(h.level_db), thd.push_back(h.thd_db);
    const double span = *std::max_element(lv.begin(), lv.end()) - *std::min_element(lv.begin(), lv.end());
    double s = 0.0;
    if (span >= 4.0 && slope_of(lv, thd, s)) {
        slope.values[0] = 10.0 * s;
        slope.valid = true;
    }
}

}  // namespace sonora::analyze::tonematch
