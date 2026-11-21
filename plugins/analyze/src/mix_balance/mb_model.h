// SPDX-License-Identifier: GPL-3.0-or-later
//
// The surrogate the search moves settings on (ADR-0315 §4): every track's
// spectrogram is measured once, and what an eq or a multiband would do to the
// bus is predicted from those caches, so a candidate costs microseconds
// where a render costs seconds. The prediction is the measured bus plus the
// change of each track, with energies adding (the tracks are taken as
// uncorrelated), the eq as a gain per band weighted by where the track's
// energy lies, and the multiband as its static curve per 400 ms window.
// It is an estimate: the searcher renders the candidate it keeps with the
// real processors and corrects the model by what they measure.
// Offline only; allocates.
#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include "mb_eq_model.h"
#include "mb_measure.h"
#include "sonora/analyze/mix_balance_search.h"

namespace sonora::analyze::mixbalance {

// A peak detector reads a band's level above its 400 ms RMS: a sine by 3 dB,
// noise by 6 to 9 (a 200 ms release holds near the recent maximum). The start
// is the middle; the searcher fits it to the gain reduction the real multiband
// applied (MixModel::set_detector_offset).
constexpr double kDetectorOffsetDb = 6.0;

struct TrackModel {
    std::string id;
    Spectrogram spec;
    LevelTable levels;
    std::array<double, kMaskingBands> lt{};  // mean ERB energy over the bus's gated frames
    std::vector<double> win;                 // windows x kMixBands
};

using ErbGains = std::array<double, kMaskingBands>;  // dB at the ERB band centres

// The bus with the tracks' eq in, before the bus strip.
struct BusBase {
    ErbGains lt{};  // linear energy; named as the tracks' is
    std::vector<double> win;
};

struct Prediction {
    MixBandSet spectrum;
    MixBandSet dynamics;
    std::array<double, 4> peak_gr_db{};  // the multiband's deepest reduction per band
};

class MixModel {
public:
    // Fails when the tracks differ in length or one cannot be analysed.
    bool build(const std::vector<MixTrackInput>& tracks, const Spectrogram& bus, std::string& error);

    std::size_t track_count() const { return tracks_.size(); }
    const TrackModel& track(std::size_t i) const { return tracks_[i]; }
    std::size_t windows() const { return use_.size(); }

    // `gains[i]` is track i's eq at the ERB centres (all zero = untouched).
    BusBase base(const std::vector<ErbGains>& gains) const;
    Prediction predict(const BusBase& base, const ErbGains& bus_gain_db, const MultibandSettings* mb) const;

    void set_detector_offset(double db) { detector_offset_db_ = db; }
    double detector_offset() const { return detector_offset_db_; }

    // The bus's own figures as the model reads them with nothing changed.
    Prediction baseline() const;
    const std::vector<char>& gate() const { return use_; }

    // P10 and P95 of each multiband band's detector level (dBFS) over the
    // gated windows: where a threshold is worth searching.
    std::array<std::array<double, 2>, 4> group_level_range(const BusBase& base, const ErbGains& bus_gain_db) const;

private:
    std::vector<double> bus_windows(const BusBase& base, const ErbGains& bus_gain_db) const;
    std::vector<TrackModel> tracks_;
    ErbGains bus_lt_{};
    std::vector<double> bus_win_;
    std::vector<char> use_;
    double detector_offset_db_ = kDetectorOffsetDb;
    std::array<std::array<double, kMixBands>, kMaskingBands> split_{};
};

double db_to_power(double db);

}  // namespace sonora::analyze::mixbalance
