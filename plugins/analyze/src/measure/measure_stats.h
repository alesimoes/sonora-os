// SPDX-License-Identifier: GPL-3.0-or-later
//
// The time-domain numbers of a report: BS.1770 integrated loudness, LRA and
// true peak through common/dsp's LoudnessMeter (not a second implementation),
// crest, crest400, and whole-signal L/R correlation and side/mid.
#pragma once

#include <string>

#include "measure_signal.h"

namespace sonora::analyze::measure::detail {

struct SignalStats {
    double lufs = -200.0;   // gated; -200 when nothing passes the gate
    double lra_lu = 0.0;
    double true_peak_dbtp = -200.0;
    double crest_db = 0.0;
    // Median, over the louder half of the 400 ms blocks, of each block's
    // peak-to-RMS (research note, section 1). Blocks do not cross sections.
    double crest400_db = 0.0;
    double correlation = 1.0;
    double side_mid_db = 0.0;   // side power minus mid power, dB, +-100
};

// Side/mid in dB from two powers; one place for the floor so the whole
// signal and every band agree on the sign and the limits.
double side_mid_db(double side_power, double mid_power);

// Pearson-style L/R correlation from the sums; 1 for silence.
double correlation_of(double ll, double rr, double lr);

bool compute_stats(const PreparedSignal& signal, SignalStats& out, std::string& error);

}  // namespace sonora::analyze::measure::detail
