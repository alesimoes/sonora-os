// SPDX-License-Identifier: GPL-3.0-or-later
#include "master_analyser.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

#include "sonora/dsp/fft.h"
#include "sonora/dsp/loudness.h"
#include "sonora/dsp/math.h"

namespace sonora::analyze::master {
namespace {

constexpr std::uint32_t kFrame = 16384;
constexpr std::uint32_t kHop = kFrame / 2;
// A frame quieter than this (mean square of both channels) is silence for
// the spectrum: -70 dBFS RMS, as ADR-0046's pass.
constexpr double kGateMeanSquare = 1e-7;
constexpr double kAnchorLoHz = 500.0;
constexpr double kAnchorHiHz = 2000.0;

double db10(double power, double floor_power = 1e-300) { return 10.0 * std::log10(std::fmax(power, floor_power)); }

// Exact base-2 centres (1000 Hz = index 14), so adjacent bands share an edge
// and tile the spectrum; the nominal centres only label them.
double exact_centre(int band) noexcept { return 1000.0 * std::pow(2.0, (band - 14) / 3.0); }

// Per-bin powers of one frame.
struct FrameBins {
    std::vector<double> stereo;  // |L|^2 + |R|^2
    std::vector<double> fold;    // |L + R|^2 / 2, the power-preserving mono fold
    std::vector<double> mid2;    // |L + R|^2
    std::vector<double> side2;   // |L - R|^2
};

// Welch frames of a stereo buffer; `fn(bins)` for every frame above the gate.
class Welch {
public:
    explicit Welch(const StereoBuffer& a) : a_(a) {}

    bool prepare(std::string& error) {
        if (a_.left.size() != a_.right.size() || a_.left.size() < kFrame) {
            error = "the audio is shorter than 16384 samples (or its channels differ): too short to measure a spectrum";
            return false;
        }
        if (!fft_.prepare(kFrame)) {
            error = "could not set up the spectrum";
            return false;
        }
        window_.resize(kFrame);
        for (std::uint32_t i = 0; i < kFrame; ++i) window_[i] = 0.5 - 0.5 * std::cos(dsp::kTwoPi * i / kFrame);
        const std::size_t bins = kFrame / 2 + 1;
        tl_.assign(kFrame, 0.0);
        tr_.assign(kFrame, 0.0);
        xl_.assign(bins, {});
        xr_.assign(bins, {});
        fb_.stereo.assign(bins, 0.0);
        fb_.fold.assign(bins, 0.0);
        fb_.mid2.assign(bins, 0.0);
        fb_.side2.assign(bins, 0.0);
        return true;
    }

    template <class F>
    void run(F&& fn) {
        const std::size_t n = a_.left.size();
        for (std::size_t start = 0; start + kFrame <= n; start += kHop) {
            double ms = 0.0;
            for (std::uint32_t i = 0; i < kFrame; ++i) {
                const double l = a_.left[start + i], r = a_.right[start + i];
                ms += l * l + r * r;
            }
            if (ms / (2.0 * kFrame) < kGateMeanSquare) continue;
            for (std::uint32_t i = 0; i < kFrame; ++i) {
                tl_[i] = a_.left[start + i] * window_[i];
                tr_[i] = a_.right[start + i] * window_[i];
            }
            fft_.forward(tl_.data(), xl_.data());
            fft_.forward(tr_.data(), xr_.data());
            for (std::size_t k = 0; k < xl_.size(); ++k) {
                const std::complex<double> s = xl_[k] + xr_[k], d = xl_[k] - xr_[k];
                fb_.stereo[k] = std::norm(xl_[k]) + std::norm(xr_[k]);
                fb_.mid2[k] = std::norm(s);
                fb_.fold[k] = 0.5 * std::norm(s);
                fb_.side2[k] = std::norm(d);
            }
            fn(fb_);
        }
    }

private:
    const StereoBuffer& a_;
    dsp::RealFft fft_;
    std::vector<double> window_, tl_, tr_;
    std::vector<std::complex<double>> xl_, xr_;
    FrameBins fb_;
};

struct BinRange {
    std::size_t lo = 0, hi = 0;  // [lo, hi)
};

BinRange bins_for(double lo_hz, double hi_hz, double rate) {
    auto bin = [rate](double hz) { return static_cast<std::size_t>(std::ceil(hz * kFrame / rate)); };
    return {bin(lo_hz), bin(hi_hz)};
}

double sum_range(const std::vector<double>& v, BinRange r) {
    double s = 0.0;
    for (std::size_t k = r.lo; k < r.hi && k < v.size(); ++k) s += v[k];
    return s;
}

}  // namespace

double third_lower_hz(int band) noexcept { return exact_centre(band) * std::pow(2.0, -1.0 / 6.0); }
double third_upper_hz(int band) noexcept { return exact_centre(band) * std::pow(2.0, 1.0 / 6.0); }

namespace {

struct BandSums {
    std::array<double, kThirdOctaveBands> stereo{}, fold{};
    double low_mid2 = 0.0, low_side2 = 0.0;
    std::uint32_t frames = 0;
    std::array<bool, kThirdOctaveBands> valid{};
};

BandSums accumulate(Welch& w, double rate) {
    BandSums s;
    std::array<BinRange, kThirdOctaveBands> r{};
    for (int b = 0; b < kThirdOctaveBands; ++b) {
        r[b] = bins_for(third_lower_hz(b), third_upper_hz(b), rate);
        s.valid[b] = third_upper_hz(b) <= 0.5 * rate && r[b].hi >= r[b].lo + 2;
    }
    const BinRange low = bins_for(1.0, kLowSideHz, rate);
    w.run([&](const FrameBins& f) {
        for (int b = 0; b < kThirdOctaveBands; ++b) {
            if (!s.valid[b]) continue;
            s.stereo[b] += sum_range(f.stereo, r[b]);
            s.fold[b] += sum_range(f.fold, r[b]);
        }
        s.low_mid2 += sum_range(f.mid2, low);
        s.low_side2 += sum_range(f.side2, low);
        ++s.frames;
    });
    return s;
}

// Mean of the anchor bands' dB, false when one of them cannot be measured.
bool anchor_of(const std::array<double, kThirdOctaveBands>& band_db, const std::array<bool, kThirdOctaveBands>& valid,
               double& anchor) {
    double sum = 0.0;
    int n = 0;
    for (int b = 0; b < kThirdOctaveBands; ++b) {
        if (kThirdOctaveHz[b] < kAnchorLoHz || kThirdOctaveHz[b] > kAnchorHiHz) continue;
        if (!valid[b]) return false;
        sum += band_db[b];
        ++n;
    }
    if (n == 0) return false;
    anchor = sum / n;
    return true;
}

}  // namespace

bool third_octave_shape(const StereoBuffer& audio, std::array<double, kThirdOctaveBands>& shape_db,
                        std::array<bool, kThirdOctaveBands>& valid, std::string& error) {
    Welch w(audio);
    if (!w.prepare(error)) return false;
    const BandSums s = accumulate(w, audio.sample_rate);
    if (s.frames == 0) {
        error = "the audio is silent (nothing above -70 dBFS): no spectrum to read";
        return false;
    }
    std::array<double, kThirdOctaveBands> db{};
    for (int b = 0; b < kThirdOctaveBands; ++b)
        if (s.valid[b]) db[b] = db10(s.stereo[b] / s.frames);
    double anchor = 0.0;
    if (!anchor_of(db, s.valid, anchor)) {
        error = "the sample rate is too low to anchor the spectrum on 500 Hz to 2 kHz";
        return false;
    }
    for (int b = 0; b < kThirdOctaveBands; ++b) {
        valid[b] = s.valid[b];
        shape_db[b] = s.valid[b] ? db[b] - anchor : 0.0;
    }
    return true;
}

bool MasterAnalyser::measure(const StereoBuffer& audio, const SpectralTarget& curve, MasterDiagnosis& out,
                             std::string& error) {
    Welch w(audio);
    if (!w.prepare(error)) return false;
    const double rate = audio.sample_rate;
    dsp::LoudnessMeter meter;
    if (!meter.prepare(rate, 2, nullptr, true)) {
        error = "unsupported sample rate for the loudness meter";
        return false;
    }
    constexpr std::size_t kBlock = 4800;
    double peak = 0.0, sum_sq = 0.0, sum_ll = 0.0, sum_rr = 0.0, sum_lr = 0.0;
    const std::size_t n = audio.left.size();
    for (std::size_t pos = 0; pos < n; pos += kBlock) {
        const std::uint32_t m = static_cast<std::uint32_t>(std::min(kBlock, n - pos));
        const float* p[2] = {audio.left.data() + pos, audio.right.data() + pos};
        meter.process(p, m);
        for (std::uint32_t i = 0; i < m; ++i) {
            const double l = p[0][i], r = p[1][i];
            peak = std::fmax(peak, std::fmax(std::fabs(l), std::fabs(r)));
            sum_sq += l * l + r * r;
            sum_ll += l * l;
            sum_rr += r * r;
            sum_lr += l * r;
        }
    }
    MasterDiagnosis d;
    d.integrated_lufs = meter.integrated_lufs();
    d.max_short_term_lufs = meter.max_short_term_lufs();
    d.loudness_range_lu = meter.loudness_range_lu();
    d.true_peak_dbtp = meter.true_peak_dbtp();
    const double peak_db = dsp::gain_to_db(peak);
    const double rms_db = db10(sum_sq / (2.0 * double(n)), 1e-20);
    d.crest_db = peak_db - rms_db;
    d.plr_db = d.true_peak_dbtp - d.integrated_lufs;
    if (sum_ll > 0.0 && sum_rr > 0.0) d.correlation = sum_lr / std::sqrt(sum_ll * sum_rr);
    if (d.integrated_lufs < -70.0) {
        error = "the mix is silent (nothing above -70 dBFS): nothing to analyse";
        return false;
    }

    const BandSums s = accumulate(w, rate);
    if (s.frames == 0) {
        error = "the mix is silent (nothing above -70 dBFS): nothing to analyse";
        return false;
    }
    d.low_side_db = std::fmax(-120.0, db10(s.low_side2 + 1e-20) - db10(s.low_mid2 + 1e-20));
    for (int b = 0; b < kThirdOctaveBands; ++b) {
        d.band_valid[b] = s.valid[b];
        if (!s.valid[b]) continue;
        d.band_db[b] = db10(s.stereo[b] / s.frames);
        d.mono_loss_db[b] = std::fmax(0.0, db10(s.stereo[b]) - db10(s.fold[b]));
    }
    double anchor = 0.0;
    if (!anchor_of(d.band_db, d.band_valid, anchor)) {
        error = "the sample rate is too low to anchor the spectrum on 500 Hz to 2 kHz";
        return false;
    }
    for (int b = 0; b < kThirdOctaveBands; ++b) {
        if (!d.band_valid[b]) continue;
        d.deviation_db[b] = (d.band_db[b] - anchor) - curve.band_db[b];
    }
    out = d;
    return true;
}

bool measure_extras(const StereoBuffer& audio, ExtraMeasures& out, std::string& error) {
    Welch w(audio);
    if (!w.prepare(error)) return false;
    const double rate = audio.sample_rate;
    const BinRange lo = bins_for(1.0, 200.0, rate), mid = bins_for(200.0, 2000.0, rate),
                   hi = bins_for(2000.0, std::fmin(16000.0, 0.5 * rate), rate);
    const BinRange sub = bins_for(1.0, 25.0, rate), bass = bins_for(40.0, 80.0, rate);
    std::vector<std::array<double, 3>> frames;
    double sub_sum = 0.0, bass_sum = 0.0;
    w.run([&](const FrameBins& f) {
        frames.push_back({sum_range(f.stereo, lo), sum_range(f.stereo, mid), sum_range(f.stereo, hi)});
        sub_sum += sum_range(f.stereo, sub);
        bass_sum += sum_range(f.stereo, bass);
    });
    if (frames.empty()) {
        error = "the audio is silent (nothing above -70 dBFS)";
        return false;
    }
    out = ExtraMeasures{};
    out.sub_db = db10(sub_sum + 1e-20) - db10(bass_sum + 1e-20);
    // 3 s windows (18 frames of 0.17 s at 48 kHz), moved by a third of that.
    const std::size_t win = std::max<std::size_t>(1, static_cast<std::size_t>(3.0 * rate / kHop));
    const std::size_t step = std::max<std::size_t>(1, win / 3);
    for (int band = 0; band < 3; ++band) {
        std::vector<double> levels;
        for (std::size_t at = 0; at + win <= frames.size(); at += step) {
            double sum = 0.0;
            for (std::size_t i = 0; i < win; ++i) sum += frames[at + i][band];
            levels.push_back(db10(sum / win, 1e-20));
        }
        if (levels.size() < 2) continue;
        std::sort(levels.begin(), levels.end());
        const std::size_t i10 = levels.size() / 10, i90 = levels.size() - 1 - levels.size() / 10;
        out.spread_db[band] = levels[i90] - levels[i10];
    }
    return true;
}

}  // namespace sonora::analyze::master
