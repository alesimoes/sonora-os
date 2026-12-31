// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Reference view's figures from the engine's BalanceSpectra and the
// reference curves (ADR-0419): the mix's average, since the reset or over the
// last 10 s, and its level-matched difference. Qt-free.
#pragma once

#include <deque>
#include <vector>

#include "sonora/api/balance_analysis.h"
#include "sonora/spectral_match/band_curve.h"

namespace sonora::ui {

// The mean powers over some span of the engine's windows.
struct BalanceSpan {
    uint64_t frames = 0;   // windows in it; 0: nothing measured
    spectral_match::Curve master{};
    struct Source {
        api::BalanceSourceKind kind = api::BalanceSourceKind::Bus;
        uint64_t strip_id = 0;
        spectral_match::Curve power{};
    };
    std::vector<Source> sources;
};

class BalanceHistory {
public:
    static constexpr double kRecentSeconds = 10.0;

    void push(const api::BalanceSpectra& spectra);
    void clear();

    bool has_any() const { return !past_.empty(); }
    api::BalanceState state() const { return state_; }
    uint32_t dropped_blocks() const { return dropped_; }

    // Since the reset.
    BalanceSpan average() const;
    // The last 10 s of measured audio, from two messages of one generation
    // (api/balance_analysis.h); all there is while there is less.
    BalanceSpan recent(double sample_rate) const;

private:
    // Cumulative, oldest first, one per `frames` value of one generation.
    std::deque<api::BalanceSpectra> past_;
    api::BalanceState state_ = api::BalanceState::Stopped;
    uint32_t dropped_ = 0;
};

struct BalanceComparison {
    bool has_mix = false;
    bool has_reference = false;
    spectral_match::Curve reference_db{};   // level matched, about 0
    spectral_match::Curve mix_db{};         // on the reference's level
    spectral_match::Difference difference{};  // meaningful with both
};

BalanceComparison compare_balance(const BalanceSpan& mix,
                                  const std::vector<spectral_match::Curve>& references);

}  // namespace sonora::ui
