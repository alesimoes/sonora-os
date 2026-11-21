// SPDX-License-Identifier: GPL-3.0-or-later
#include "mb_model.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::mixbalance {

double db_to_power(double db) { return std::pow(10.0, db / 10.0); }

namespace {

constexpr double kTiny = 1e-30;

// Mean ERB energy of `s` over the frames `use` marks.
std::array<double, kMaskingBands> mean_erb(const Spectrogram& s, const std::vector<char>& use) {
    std::array<double, kMaskingBands> m{};
    std::size_t n = 0;
    for (std::size_t t = 0; t < s.frames && t < use.size(); ++t) {
        if (!use[t]) continue;
        ++n;
        for (std::size_t k = 0; k < kMaskingBands; ++k) m[k] += double(s.erb[t * kMaskingBands + k]);
    }
    if (n > 0)
        for (double& v : m) v /= double(n);
    return m;
}

}  // namespace

bool MixModel::build(const std::vector<MixTrackInput>& inputs, const Spectrogram& bus, std::string& error) {
    tracks_.clear();
    for (std::size_t k = 0; k < kMaskingBands; ++k)
        for (std::size_t b = 0; b < kMixBands; ++b) {
            const double lo = masking_band_low_hz(int(k)), hi = masking_band_high_hz(int(k));
            const double overlap = std::min(hi, kMixBandEdgesHz[b + 1]) - std::max(lo, kMixBandEdgesHz[b]);
            split_[k][b] = overlap > 0.0 ? overlap / (hi - lo) : 0.0;
        }
    const BandWindows bw = band_windows(bus);
    bus_win_ = bw.e;
    use_ = gate_windows(bw.total);
    std::vector<double> frame_total(bus.total.begin(), bus.total.end());
    const std::vector<char> frame_use = gate_windows(frame_total);
    bus_lt_ = mean_erb(bus, frame_use);
    floor_db_ = active_floor_db(bus);
    for (const auto& in : inputs) {
        TrackModel t;
        t.id = in.track_id;
        if (!compute_spectrogram(in.audio.samples, in.audio.sample_rate, t.spec) || t.spec.frames != bus.frames) {
            error = "mixbalance: track '" + in.track_id + "' cannot be analysed or differs in length";
            return false;
        }
        t.levels = level_table(t.spec);
        t.lt = mean_erb(t.spec, frame_use);
        t.win = band_windows(t.spec).e;
        tracks_.push_back(std::move(t));
    }
    return true;
}

BusBase MixModel::base(const std::vector<ErbGains>& gains) const {
    BusBase out;
    out.lt = bus_lt_;
    out.win = bus_win_;
    for (std::size_t i = 0; i < tracks_.size() && i < gains.size(); ++i) {
        const TrackModel& t = tracks_[i];
        bool touched = false;
        for (double g : gains[i]) touched = touched || g != 0.0;
        if (!touched) continue;
        std::array<double, kMaskingBands> lin{};
        for (std::size_t k = 0; k < kMaskingBands; ++k) {
            lin[k] = db_to_power(gains[i][k]);
            out.lt[k] += (lin[k] - 1.0) * t.lt[k];
        }
        for (std::size_t b = 0; b < kMixBands; ++b) {
            double num = 0.0, den = 0.0;
            for (std::size_t k = 0; k < kMaskingBands; ++k) {
                num += t.lt[k] * split_[k][b] * lin[k];
                den += t.lt[k] * split_[k][b];
            }
            if (!(den > 0.0)) continue;
            const double delta = num / den - 1.0;
            for (std::size_t w = 0; w < use_.size(); ++w) out.win[w * kMixBands + b] += delta * t.win[w * kMixBands + b];
        }
    }
    for (double& v : out.lt) v = std::max(v, kTiny);
    for (double& v : out.win) v = std::max(v, kTiny);
    return out;
}

std::array<std::array<double, 2>, 4> MixModel::group_level_range(const BusBase& base, const ErbGains& bus_gain_db) const {
    const std::vector<double> e = bus_windows(base, bus_gain_db);
    std::array<std::array<double, 2>, 4> range{};
    for (std::size_t i = 0; i < 4; ++i) {
        std::vector<double> level;
        for (std::size_t w = 0; w < use_.size(); ++w)
            if (use_[w])
                level.push_back(db10((e[w * kMixBands + 2 * i] + e[w * kMixBands + 2 * i + 1]) * kEnergyToMeanSquare) +
                                kDetectorOffsetDb);
        range[i] = {percentile(level, 0.10), percentile(level, 0.95)};
    }
    return range;
}

std::vector<double> MixModel::bus_windows(const BusBase& base, const ErbGains& bus_gain_db) const {
    std::vector<double> e = base.win;
    std::array<double, kMixBands> g8{};
    for (std::size_t b = 0; b < kMixBands; ++b) {
        double num = 0.0, den = 0.0;
        for (std::size_t k = 0; k < kMaskingBands; ++k) {
            num += base.lt[k] * split_[k][b] * db_to_power(bus_gain_db[k]);
            den += base.lt[k] * split_[k][b];
        }
        g8[b] = den > 0.0 ? num / den : 1.0;
    }
    for (std::size_t w = 0; w < use_.size(); ++w)
        for (std::size_t b = 0; b < kMixBands; ++b) e[w * kMixBands + b] *= g8[b];
    return e;
}

Prediction MixModel::predict(const BusBase& base, const ErbGains& bus_gain_db, const MultibandSettings* mb) const {
    std::vector<double> e = bus_windows(base, bus_gain_db);
    Prediction p;
    if (mb && mb->any()) {
        for (std::size_t w = 0; w < use_.size(); ++w)
            for (std::size_t i = 0; i < 4; ++i) {
                double& lo = e[w * kMixBands + 2 * i];
                double& hi = e[w * kMixBands + 2 * i + 1];
                const double level = db10((lo + hi) * kEnergyToMeanSquare) + kDetectorOffsetDb;
                const double gr = comp_gain_reduction_db(level, mb->band[i]);
                if (use_[w]) p.peak_gr_db[i] = std::max(p.peak_gr_db[i], gr);
                const double f = db_to_power(-gr);
                lo *= f;
                hi *= f;
            }
    }
    p.spectrum = spectrum_of(e, use_);
    p.dynamics = dynamics_of(e, use_);
    return p;
}

Prediction MixModel::baseline() const {
    ErbGains zero{};
    return predict(base(std::vector<ErbGains>(tracks_.size())), zero, nullptr);
}

}  // namespace sonora::analyze::mixbalance
