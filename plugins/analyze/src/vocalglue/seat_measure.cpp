// SPDX-License-Identifier: GPL-3.0-or-later
#include "seat_measure.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::vocalglue {
namespace {

constexpr double kFloorLufs = -100.0;     // below this a loudness is silence, not a figure
constexpr double kShortTermFillS = 3.0;   // the BS.1770 short-term window
constexpr double kPartialExponent = 0.2;  // loudness ~ power^0.2 (Stevens, as in Moore-Glasberg)
constexpr double kMaskingCapDb = 30.0;
constexpr double kPowerFloor = 1e-24;
constexpr std::size_t kMinSibilantFrames = 6;
// A frame is sibilant when 5-10 kHz holds a tenth of its power (the share is
// of the whole band to Nyquist, so a high-passed burst at 48 kHz reads about
// 0.2; vowels and plain voiced frames read 0.01-0.03: measured).
constexpr float kSibilantShare = 0.1f;

double db10(double power) { return 10.0 * std::log10(std::max(power, 1e-30)); }

double percentile(std::vector<double>& v, double q) {
    std::sort(v.begin(), v.end());
    return v[static_cast<std::size_t>(q * double(v.size() - 1) + 0.5)];
}

// Corner points of the neutral vocal curve: {Hz, dB}.
struct Corner {
    double hz, db;
};
constexpr Corner kCurve[] = {{100.0, -10.0}, {200.0, -4.0},  {400.0, 0.0},   {800.0, 0.0},
                             {1600.0, -3.0}, {3150.0, -7.0}, {6300.0, -13.0}, {12500.0, -20.0}};

double curve_db(double hz) {
    const std::size_t n = sizeof(kCurve) / sizeof(kCurve[0]);
    if (hz <= kCurve[0].hz) return kCurve[0].db;
    for (std::size_t i = 1; i < n; ++i)
        if (hz <= kCurve[i].hz) {
            const double t = std::log2(hz / kCurve[i - 1].hz) / std::log2(kCurve[i].hz / kCurve[i - 1].hz);
            return kCurve[i - 1].db + t * (kCurve[i].db - kCurve[i - 1].db);
        }
    return kCurve[n - 1].db;
}

}  // namespace

double builtin_seat_curve_db(double hz) { return curve_db(hz); }

SeatTarget builtin_seat_target() {
    SeatTarget t;
    for (int b = 0; b < kThirdBands; ++b) t.third_db[std::size_t(b)] = curve_db(BandAnalyzer::third_centre_hz(b));
    return t;
}

bool reference_seat_target(const std::vector<float>& reference, double rate, SeatTarget& out, std::string& error) {
    BandAnalyzer an;
    BandFrames bf;
    if (!an.prepare(rate)) {
        error = "seat: unsupported sample rate for the reference";
        return false;
    }
    an.analyze(reference, bf);
    if (bf.frames < 4) {
        error = "seat: the reference region is shorter than four analysis frames";
        return false;
    }
    float peak = 0.0f;
    for (float t : bf.total) peak = std::max(peak, t);
    if (!(peak > 1e-20f)) {
        error = "seat: the reference is silent";
        return false;
    }
    std::array<double, kThirdBands> mean{};
    std::size_t used = 0;
    for (std::size_t f = 0; f < bf.frames; ++f) {
        if (bf.total[f] < peak * 1e-3f) continue;
        ++used;
        for (int b = 0; b < kThirdBands; ++b) mean[std::size_t(b)] += bf.third[f * kThirdBands + std::size_t(b)];
    }
    double top = -1e9;
    for (int b = 0; b < kThirdBands; ++b) {
        mean[std::size_t(b)] = db10(mean[std::size_t(b)] / double(used));
        top = std::max(top, mean[std::size_t(b)]);
    }
    for (int b = 0; b < kThirdBands; ++b) out.third_db[std::size_t(b)] = std::max(mean[std::size_t(b)], top - 60.0);
    out.from_reference = true;
    return true;
}

bool SeatMeter::prepare(double rate, const std::vector<float>& raw_vocal, const SeatTarget& target,
                        std::string& error) {
    rate_ = rate;
    target_ = target;
    if (!analyzer_.prepare(rate)) {
        error = "seat: unsupported sample rate";
        return false;
    }
    n_samples_ = raw_vocal.size();
    if (double(n_samples_) < 4.0 * rate) {
        error = "seat: the analysed region is shorter than 4 s";
        return false;
    }
    BandFrames raw;
    analyzer_.analyze(raw_vocal, raw);
    frames_ = raw.frames;
    std::vector<double> rms(frames_, 0.0);
    double top = 0.0;
    for (std::size_t f = 0; f < frames_; ++f) {
        double s = 0.0;
        for (std::uint32_t i = 0; i < kSeatFrame; ++i) s += double(raw_vocal[f * kSeatHop + i]) * double(raw_vocal[f * kSeatHop + i]);
        rms[f] = std::sqrt(s / kSeatFrame);
        top = std::max(top, rms[f]);
    }
    // Voiced: within 30 dB of the loudest frame and above -60 dBFS. Fricatives count: they are part of the vocal.
    const double gate = std::max(1e-3, top * 0.0316);
    voiced_.assign(frames_, 0);
    sibilant_.assign(frames_, 0);
    voiced_count_ = sibilant_count_ = 0;
    double ms = 0.0;
    for (std::size_t f = 0; f < frames_; ++f) {
        if (rms[f] < gate) continue;
        voiced_[f] = 1;
        ++voiced_count_;
        ms += rms[f] * rms[f];
        if (raw.hf[f] >= kSibilantShare * raw.total[f]) {
            sibilant_[f] = 1;
            ++sibilant_count_;
        }
    }
    if (voiced_count_ < 4) {
        error = "seat: no voice found in the analysed region";
        return false;
    }
    voiced_rms_db_ = db10(ms / double(voiced_count_));
    return true;
}

void SeatMeter::loudness(const std::vector<float>& x, std::vector<double>& st, std::vector<double>& mom) {
    meter_.prepare(rate_, 1, nullptr, false);
    const std::size_t blocks = x.size() / kSeatHop;
    st.assign(blocks, dsp::LoudnessMeter::kFloorLufs);
    mom.assign(blocks, dsp::LoudnessMeter::kFloorLufs);
    for (std::size_t j = 0; j < blocks; ++j) {
        const float* ch[1] = {x.data() + j * kSeatHop};
        meter_.process(ch, kSeatHop);
        st[j] = meter_.short_term_lufs();
        mom[j] = meter_.momentary_lufs();
    }
}

// Per band: the long-term level against the target, the mean of the difference
// removed (level is not tone), the floor 60 dB under the loudest band.
void SeatMeter::deviation_of(const std::array<double, kThirdBands>& mean, std::size_t used,
                             std::array<double, kThirdBands>& dev) const {
    double top = -1e9;
    for (int b = 0; b < kThirdBands; ++b) {
        dev[std::size_t(b)] = db10(mean[std::size_t(b)] / double(used));
        top = std::max(top, dev[std::size_t(b)]);
    }
    double m = 0.0;
    for (int b = 0; b < kThirdBands; ++b) {
        dev[std::size_t(b)] = std::max(dev[std::size_t(b)], top - 60.0) - target_.third_db[std::size_t(b)];
        m += dev[std::size_t(b)];
    }
    m /= kThirdBands;
    for (int b = 0; b < kThirdBands; ++b) dev[std::size_t(b)] -= m;
}

bool SeatMeter::tonal_deviation(const std::vector<float>& vocal, std::array<double, kThirdBands>& dev) {
    if (vocal.size() != n_samples_) return false;
    analyzer_.analyze(vocal, vocal_bands_);
    std::array<double, kThirdBands> mean{};
    std::size_t used = 0;
    for (std::size_t i = 0; i < frames_; ++i) {
        if (!voiced_[i]) continue;
        ++used;
        for (int b = 0; b < kThirdBands; ++b) mean[std::size_t(b)] += vocal_bands_.third[i * kThirdBands + std::size_t(b)];
    }
    if (used < 4) return false;
    deviation_of(mean, used, dev);
    return true;
}

bool SeatMeter::measure(const SeatSignals& s, VocalSeatFeatures& out, std::string& error) {
    if (!s.vocal || !s.bed || s.vocal->size() != n_samples_ || s.bed->size() != n_samples_) {
        error = "seat: the vocal and the bed must be the length of the analysed region";
        return false;
    }
    const std::vector<float>& vocal = *s.vocal;
    const std::vector<float>& bed = *s.bed;
    VocalSeatFeatures f;

    // Loudness: frame i is read at the end of block i + 1, where its 4096 samples end.
    loudness(vocal, v_st_, v_mom_);
    loudness(bed, b_st_, b_mom_);
    auto frame_block = [](std::size_t i) { return i + 1; };
    {
        std::vector<double> diff;
        for (int pass = 0; pass < 2 && diff.size() < 5; ++pass) {
            diff.clear();
            for (std::size_t i = 0; i < frames_; ++i) {
                const std::size_t j = frame_block(i);
                if (!voiced_[i] || j >= v_st_.size()) continue;
                if (pass == 0 && double((j + 1) * kSeatHop) / rate_ < kShortTermFillS) continue;
                const double v = pass == 0 ? v_st_[j] : v_mom_[j], b = pass == 0 ? b_st_[j] : b_mom_[j];
                if (v > kFloorLufs && b > kFloorLufs) diff.push_back(v - b);
            }
        }
        if (!diff.empty()) f.vocal_to_bed_lu = {percentile(diff, 0.5), true};
    }
    {
        std::vector<double> m;
        for (std::size_t i = 0; i < frames_; ++i) {
            const std::size_t j = frame_block(i);
            if (voiced_[i] && j < v_mom_.size() && v_mom_[j] > kFloorLufs) m.push_back(v_mom_[j]);
        }
        if (m.size() >= 4) f.level_iqr_lu = {percentile(m, 0.75) - percentile(m, 0.25), true};
    }

    // Crest: peak over RMS of the voiced samples.
    {
        double sq = 0.0, peak = 0.0;
        std::size_t n = 0;
        for (std::size_t i = 0; i < frames_; ++i) {
            if (!voiced_[i]) continue;
            for (std::uint32_t k = 0; k < kSeatHop; ++k) {
                const double v = vocal[i * kSeatHop + k];
                sq += v * v;
                peak = std::max(peak, std::fabs(v));
            }
            n += kSeatHop;
        }
        if (n > 0 && sq > 1e-20 && peak > 0.0) f.crest_db = {db10(peak * peak / (sq / double(n))), true};
    }

    analyzer_.analyze(vocal, vocal_bands_);
    analyzer_.analyze(bed, bed_bands_);

    // Sibilance: the loud end of the 5-10 kHz energy against its typical value on sibilant frames.
    if (sibilant_count_ >= kMinSibilantFrames) {
        std::vector<double> hf;
        for (std::size_t i = 0; i < frames_; ++i)
            if (sibilant_[i]) hf.push_back(std::max<double>(vocal_bands_.hf[i], kPowerFloor));
        const double med = percentile(hf, 0.5);
        const double top = percentile(hf, 0.98);
        f.sibilance_db = {std::max(0.0, db10(top / med)), true};
    }

    // Tonal balance and masking.
    {
        std::array<double, kThirdBands> mean{};
        std::size_t used = 0;
        const int nerb = vocal_bands_.erb_count;
        double loss = 0.0;
        std::size_t cells = 0;
        for (std::size_t i = 0; i < frames_; ++i) {
            if (!voiced_[i]) continue;
            ++used;
            for (int b = 0; b < kThirdBands; ++b) mean[std::size_t(b)] += vocal_bands_.third[i * kThirdBands + std::size_t(b)];
            for (int b = 0; b < nerb; ++b) {
                const double ev = std::max<double>(vocal_bands_.erb[i * std::size_t(nerb) + std::size_t(b)], kPowerFloor);
                const double eb = std::max<double>(bed_bands_.erb[i * std::size_t(nerb) + std::size_t(b)], 0.0);
                const double alone = std::pow(ev, kPartialExponent);
                const double partial = std::pow(ev + eb, kPartialExponent) - std::pow(eb, kPartialExponent);
                loss += std::min(kMaskingCapDb, db10(alone / std::max(partial, 1e-6 * alone)));
                ++cells;
            }
        }
        if (cells > 0) f.masking_loss_db = {loss / double(cells), true};
        if (used >= 4) {
            std::array<double, kThirdBands> dev{};
            deviation_of(mean, used, dev);
            double sq = 0.0;
            for (int b = 0; b < kThirdBands; ++b) sq += dev[std::size_t(b)] * dev[std::size_t(b)];
            f.tonal_rms_db = {std::sqrt(sq / kThirdBands), true};
        }
    }

    // Space and ducking, on the voiced frames' samples.
    auto voiced_energy = [&](const std::vector<float>& x) {
        double e = 0.0;
        for (std::size_t i = 0; i < frames_; ++i) {
            if (!voiced_[i]) continue;
            for (std::uint32_t k = 0; k < kSeatHop; ++k) e += double(x[i * kSeatHop + k]) * double(x[i * kSeatHop + k]);
        }
        return e;
    };
    if (s.returns && s.returns->size() == n_samples_) {
        const double ev = voiced_energy(vocal), er = voiced_energy(*s.returns);
        if (ev > 1e-20 && er > 1e-20) f.direct_to_reverb_db = {db10(ev / er), true};
    }
    if (s.rt60_s >= 0.0) f.reverb_rt60_s = {s.rt60_s, true};
    if (s.bed_unducked && s.bed_unducked->size() == n_samples_) {
        const double before = voiced_energy(*s.bed_unducked), after = voiced_energy(bed);
        if (before > 1e-20 && after > 1e-20) f.ducking_db = {std::max(0.0, db10(before / after)), true};
    }
    out = f;
    return true;
}

}  // namespace sonora::analyze::vocalglue
