// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_fine.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "gr_reference.h"
#include "sonora/dsp/fft.h"
#include "sonora/dsp/loudness.h"

namespace sonora::analyze::guitar_rebuild {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kFloor = 1e-14;

double db(double p) { return 10.0 * std::log10(std::max(p, kFloor)); }

bool welch_power(const StereoBuffer& in, std::vector<double>& total, std::size_t& used) {
    dsp::RealFft fft;
    if (!fft.prepare(kFineFft)) return false;
    std::vector<double> win(kFineFft);
    double wsq = 0.0;
    for (std::uint32_t i = 0; i < kFineFft; ++i) {
        win[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(kFineFft));
        wsq += win[i] * win[i];
    }
    const double c = 1.0 / (double(kFineFft) * wsq);
    const std::size_t bins = kFineFft / 2 + 1;
    total.assign(bins, 0.0);
    std::vector<double> x(kFineFft);
    std::vector<std::complex<double>> X(bins);
    std::size_t frames = 0;
    for (std::size_t pos = 0; pos + kFineFft <= in.frames(); pos += kFineFft / 2, ++frames)
        for (const std::vector<float>* ch : {&in.l, &in.r}) {
            for (std::uint32_t i = 0; i < kFineFft; ++i) x[i] = win[i] * (*ch)[pos + i];
            fft.forward(x.data(), X.data());
            for (std::size_t k = 0; k < bins; ++k) total[k] += std::norm(X[k]) * c * ((k == 0 || k == kFineFft / 2) ? 1.0 : 2.0);
        }
    if (frames == 0) return false;
    used = frames;
    for (auto& v : total) v /= double(frames);
    return true;
}

bool lufs_of(const StereoBuffer& in, double& lufs) {
    dsp::LoudnessMeter meter;
    if (!meter.prepare(in.rate, 2, nullptr, false)) return false;
    for (std::size_t pos = 0; pos < in.frames(); pos += 4096) {
        const std::uint32_t n = static_cast<std::uint32_t>(std::min<std::size_t>(4096, in.frames() - pos));
        const float* ch[2] = {in.l.data() + pos, in.r.data() + pos};
        meter.process(ch, n);
    }
    lufs = meter.integrated_lufs();
    return lufs > dsp::LoudnessMeter::kFloorLufs + 1.0;
}

}  // namespace

std::size_t fine_bands() {
    return static_cast<std::size_t>(std::floor(kFinePerOctave * std::log2(kFineHighHz / kFineLowHz))) + 1;
}

double fine_hz(std::size_t i) { return kFineLowHz * std::pow(2.0, double(i) / kFinePerOctave); }

std::size_t grid_bands(double low_hz, double high_hz) {
    return static_cast<std::size_t>(std::floor(kFinePerOctave * std::log2(high_hz / low_hz))) + 1;
}

bool measure_fine(const StereoBuffer& in, bool weight_side, FineCurve& out, std::string& error) {
    return measure_curve(in, weight_side, kFineLowHz, kFineHighHz, out, error);
}

bool measure_curve(const StereoBuffer& in, bool weight_side, double low_hz, double high_hz, FineCurve& out, std::string& error) {
    if (in.l.size() != in.r.size() || double(in.frames()) < kFineMinFrames) {
        error = "guitar rebuild: the audio is too short for the fine spectrum (needs 1.4 s)";
        return false;
    }
    const StereoBuffer src = weight_side ? weight_toward_side(in) : in;
    if (!lufs_of(src, out.lufs)) {
        error = "guitar rebuild: the audio is silent";
        return false;
    }
    std::vector<double> p;
    if (!welch_power(src, p, out.frames)) {
        error = "guitar rebuild: could not set up the fine spectrum";
        return false;
    }
    const double ref_db = out.lufs + 0.691;
    const std::size_t n = grid_bands(low_hz, high_hz);
    out.hz.resize(n);
    out.db.resize(n);
    out.noise_db.resize(n);
    const double half = std::pow(2.0, 1.0 / (2.0 * kFinePerOctave));
    for (std::size_t i = 0; i < n; ++i) {
        const double f = low_hz * std::pow(2.0, double(i) / kFinePerOctave);
        out.hz[i] = f;
        const std::size_t a = static_cast<std::size_t>(std::ceil(f / half / kFineBinHz));
        const std::size_t b = static_cast<std::size_t>(std::floor(f * half / kFineBinHz));
        double v;
        double bins = 1.0;
        if (b >= a) {
            bins = double(b - a + 1);
            double s = 0.0;
            for (std::size_t k = a; k <= b; ++k) s += p[k];
            v = s / double(b - a + 1);
        } else {  // narrower than a bin: read between the two bins around it
            const double pos = f / kFineBinHz;
            const std::size_t k0 = static_cast<std::size_t>(std::floor(pos));
            const double fr = pos - double(k0);
            v = p[k0] * (1.0 - fr) + p[k0 + 1] * fr;
        }
        out.db[i] = db(v) - ref_db;
        // Hann at 50 % overlap: about two thirds of the frames are independent.
        out.noise_db[i] = 4.343 / std::sqrt(std::max(1.0, double(out.frames) * (2.0 / 3.0)) * bins);
    }
    return true;
}

FineCurve fine_target(const FineCurve& ref, const FineCurve& cur) {
    FineCurve t = ref;
    const double lim = api::kMaxRebuildTargetDb - 1e-6;
    const double ref_top = *std::max_element(ref.db.begin(), ref.db.end());
    const double cur_top = *std::max_element(cur.db.begin(), cur.db.end());
    t.live.assign(t.db.size(), 1);
    for (std::size_t i = 0; i < t.db.size(); ++i) {
        const bool dead = ref.db[i] < ref_top - kFineDeadDb || cur.db[i] < cur_top - kFineDeadDb;
        if (t.hz[i] < kFineTaperLowHz || dead) {
            t.db[i] = cur.db[i];
            t.live[i] = 0;
            continue;
        }
        t.db[i] = std::min(cur.db[i] + lim, std::max(cur.db[i] - lim, ref.db[i]));
    }
    return t;
}

double bell_response_db(double hz, double f0, double gain_db, double q) {
    if (gain_db == 0.0) return 0.0;
    const double a = std::pow(10.0, gain_db / 40.0);
    const double x = hz / f0;
    const double re = 1.0 - x * x;
    const double num = re * re + (x * a / q) * (x * a / q);
    const double den = re * re + (x / (a * q)) * (x / (a * q));
    return 10.0 * std::log10(num / den);
}

double eq_curve_db(const std::vector<api::RebuildEqBand>& bells, double hz) {
    double s = 0.0;
    for (const auto& b : bells)
        if (b.kind == api::RebuildEqKind::Bell) s += bell_response_db(hz, b.freq_hz, b.gain_db, b.q);
    return s;
}

std::vector<double> smooth_fine(const std::vector<double>& v) {
    std::vector<double> s(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) {
        const std::size_t a = i >= kFineSmoothHalf ? i - kFineSmoothHalf : 0, b = std::min(v.size() - 1, i + kFineSmoothHalf);
        double sum = 0.0;
        for (std::size_t k = a; k <= b; ++k) sum += v[k];
        s[i] = sum / double(b - a + 1);
    }
    return s;
}

namespace {

// Q of a bell whose -3 dB-ish width is `bw_oct` octaves (RBJ: BW = 2 asinh(1/2Q) / ln 2).
double q_for_width(double bw_oct) {
    const double w = std::max(bw_oct, 1e-3) * std::log(2.0) / 2.0;
    return 1.0 / (2.0 * std::sinh(w));
}

}  // namespace

void summarise_fine(FineEq& r) {
    std::vector<double> hz(r.residual_db.size());
    for (std::size_t i = 0; i < hz.size(); ++i) hz[i] = fine_hz(i);
    const std::vector<double> sm = smooth_fine(r.residual_db);
    r.max_smoothed_db = r.max_raw_db = 0.0;
    for (std::size_t i = 0; i < hz.size(); ++i) {
        if (hz[i] < kFineCorrectLowHz) continue;
        r.max_raw_db = std::max(r.max_raw_db, std::fabs(r.residual_db[i]));
        if (std::fabs(sm[i]) > r.max_smoothed_db) {
            r.max_smoothed_db = std::fabs(sm[i]);
            r.worst_hz = hz[i];
        }
    }
    // Raw runs over tolerance: too narrow for any bell inside the contract's Q 10
    // (1/14 octave) when under seven bands, which would need a matching filter.
    r.unresolved_runs = 0;
    r.unresolved_min_octaves = 0.0;
    std::size_t run = 0;
    for (std::size_t i = 0; i <= hz.size(); ++i) {
        const bool over = i < hz.size() && hz[i] >= kFineCorrectLowHz && std::fabs(r.residual_db[i]) > kFineTolDb;
        if (over) {
            ++run;
            continue;
        }
        if (run > 0) {
            ++r.unresolved_runs;
            const double oct = double(run) / kFinePerOctave;
            if (r.unresolved_min_octaves == 0.0 || oct < r.unresolved_min_octaves) r.unresolved_min_octaves = oct;
        }
        run = 0;
    }
}

FineCurve smooth_curve(const FineCurve& c) {
    FineCurve o = c;
    o.db = smooth_fine(c.db);
    return o;
}

FineEq fit_fine_eq(const std::vector<double>& desired, std::size_t max_bells, double aim_db, const std::vector<char>* live) {
    const std::size_t n = desired.size();
    std::vector<double> hz(n);
    for (std::size_t i = 0; i < n; ++i) hz[i] = fine_hz(i);
    FineEq r;
    r.residual_db = desired;
    auto fitted = [&](std::size_t i) { return hz[i] >= kFineCorrectLowHz && (!live || (*live)[i]); };
    for (std::size_t i = 0; i < n; ++i)
        if (!fitted(i)) r.residual_db[i] = 0.0;
    auto recompute = [&] {
        for (std::size_t i = 0; i < n; ++i) r.residual_db[i] = !fitted(i) ? 0.0 : desired[i] - eq_curve_db(r.bells, hz[i]);
    };
    while (r.bells.size() < max_bells) {
        const std::vector<double> sm = smooth_fine(r.residual_db);
        std::size_t at = 0;
        double peak = 0.0;
        for (std::size_t i = 0; i < n; ++i)
            if (fitted(i) && std::fabs(sm[i]) > peak) peak = std::fabs(sm[i]), at = i;
        if (peak <= aim_db) break;
        // Width: out to where the deviation falls to half its peak or turns over.
        std::size_t lo = at, hi = at;
        while (lo > 0 && hz[lo - 1] >= kFineCorrectLowHz && sm[lo - 1] * sm[at] > 0.0 && std::fabs(sm[lo - 1]) > 0.5 * peak) --lo;
        while (hi + 1 < n && sm[hi + 1] * sm[at] > 0.0 && std::fabs(sm[hi + 1]) > 0.5 * peak) ++hi;
        const double bw = double(hi - lo + 1) / kFinePerOctave;
        api::RebuildEqBand b;
        b.kind = api::RebuildEqKind::Bell;
        b.freq_hz = std::round(hz[at]);
        b.gain_db = std::round(std::max(-12.0, std::min(12.0, sm[at])) * 10.0) / 10.0;
        b.q = std::round(std::max(0.7, std::min(api::kMaxRebuildEqQ, q_for_width(bw))) * 100.0) / 100.0;  // the contract's top
        if (b.gain_db == 0.0) break;
        r.bells.push_back(b);
        recompute();
    }
    // Two sweeps of gain refinement: each bell takes the mean residual under it
    // (weighted by its own shape) on top of its gain, the others held.
    for (int sweep = 0; sweep < 2; ++sweep) {
        for (std::size_t k = 0; k < r.bells.size(); ++k) {
            api::RebuildEqBand& b = r.bells[k];
            double num = 0.0, den = 0.0;
            for (std::size_t i = 0; i < n; ++i) {
                if (!fitted(i)) continue;
                const double w = std::fabs(bell_response_db(hz[i], b.freq_hz, 1.0, b.q));
                num += w * r.residual_db[i];
                den += w;
            }
            if (den <= 1e-9) continue;
            b.gain_db = std::round(std::max(-12.0, std::min(12.0, b.gain_db + num / den)) * 10.0) / 10.0;
            recompute();
        }
    }
    r.bells.erase(std::remove_if(r.bells.begin(), r.bells.end(), [](const api::RebuildEqBand& b) { return std::fabs(b.gain_db) < 0.1; }),
                  r.bells.end());
    recompute();
    summarise_fine(r);
    return r;
}

}  // namespace sonora::analyze::guitar_rebuild
