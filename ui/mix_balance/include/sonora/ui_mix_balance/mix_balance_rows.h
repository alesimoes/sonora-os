// SPDX-License-Identifier: GPL-3.0-or-later
//
// The analyzer's report as the rows of the window's balance block (spec 2.4,
// 2.5, 2.7, 2.8): eight bus bands, four metrics, masking pairs, limit chips.
// Pure functions over the report, so each row is tested without a window.
// The verdict scale is the analyzer's own (verdict_for): WITHIN <= tolerance,
// CLOSE <= 2 x, BEYOND more. A figure the report does not carry is shown as
// "-", never as a zero.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "sonora/analyze/mix_balance_report.h"
#include "sonora/ui_mix_balance/mix_balance_view.h"

namespace sonora::ui_mix_balance {

using NameOf = std::function<std::string(const std::string& track_id)>;
// The genre table's band levels for the report's `target` word; false when
// the table is not at hand (reference mode, or no table file): the target
// column then reads "-" and the band rows carry no verdict of their own.
using TargetLookup = std::function<bool(const std::string& target, analyze::MixBandArray& spectrum_db)>;

std::string band_label(std::size_t band);
// A masking (ERB) band's range: "205-310 Hz".
std::string erb_label(int band);
std::string verdict_chip(Tone t, double residual);

bool bus_eq_at_limit(const analyze::MixBalanceProposal& p, const analyze::MixLimits& lim);

// `tilt removed`: the mean of the eight bands is taken out of both sides.
std::vector<BandRowView> build_band_rows(const analyze::MixBalanceReport& r, const TargetLookup& target,
                                         const analyze::MixLimits& lim, const analyze::MixTolerances& tol);

std::vector<MetricRowView> build_metric_rows(const analyze::MixBalanceReport& r, const NameOf& name,
                                             const analyze::MixTolerances& tol, const analyze::MixLimits& lim);

// Sorted by the worst contested cell first; `total` counts every pair listed
// before the cut to `max_rows` (0: no cut).
std::vector<PairRowView> build_pair_rows(const analyze::MixBalanceReport& r, const NameOf& name,
                                         const std::string& leader, std::size_t max_rows, std::size_t& total);

std::vector<LimitChipView> build_limit_chips(const analyze::MixBalanceProposal& p, const analyze::MixLimits& lim);

// Worst band beyond tolerance by the table: its index, residual and the
// change the band asked for; false when none or no target.
struct BandMiss {
    std::size_t band = 0;
    double residual = 0.0;
    double needed = 0.0;
};
bool worst_band_miss(const analyze::MixBalanceReport& r, const TargetLookup& target, const analyze::MixTolerances& tol,
                     BandMiss& out);

}  // namespace sonora::ui_mix_balance
