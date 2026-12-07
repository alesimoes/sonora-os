// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pink noise filtered to a given contour, and the regression the profile
// tests read slopes with. Shared by the profile validation, distinction and
// slope tests; synthetic and seeded.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "fin_signals.h"
#include "sonora/finisher/profile.h"
#include "sonora/tonaltrim/bands.h"
#include "sonora/tonaltrim/fir_applier.h"

namespace fin_test {

// Pink noise (Mid) with a Side `side_db` under it, filtered by a 512-tap
// linear-phase FIR (Tonal Trim's applier, used here only as a filter) to
// `db` per band: the contour comes from the caller's numbers, not from a
// profile's data points when the caller builds them independently.
inline Stereo contour_noise(double seconds, const fin::BandArray& db, double side_db = -12.0) {
    constexpr std::uint32_t kHop = 128, kTaps = 512, kConv = 1024;
    Stereo x = pink_ms(seconds, side_db);
    sonora::tonaltrim::FirApplier fir;
    if (!fir.prepare(kFs, kTaps, kConv, kHop)) return x;
    fir.set_gains(0, db);
    fir.commit();
    for (std::vector<float>* ch : {&x.l, &x.r}) {
        std::vector<double> history(kConv, 0.0), out(kHop);
        for (std::size_t at = 0; at + kHop <= ch->size(); at += kHop) {
            std::copy(history.begin() + kHop, history.end(), history.begin());
            for (std::uint32_t i = 0; i < kHop; ++i) history[kConv - kHop + i] = (*ch)[at + i];
            fir.apply(0, history.data(), out.data());
            for (std::uint32_t i = 0; i < kHop; ++i) (*ch)[at + i] = static_cast<float>(out[i]);
        }
    }
    return x;
}

// Least-squares slope (dB per octave) of `curve` over the band centres in
// [lo, hi].
inline double regression(const fin::BandArray& curve, double lo, double hi) {
    const fin::BandArray hz = sonora::tonaltrim::band_centres();
    double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    int n = 0;
    for (std::uint32_t b = 0; b < fin::kBands; ++b) {
        if (hz[b] < lo || hz[b] > hi) continue;
        const double x = std::log2(hz[b]);
        sx += x;
        sy += curve[b];
        sxx += x * x;
        sxy += x * curve[b];
        ++n;
    }
    return n < 2 ? 0.0 : (n * sxy - sx * sy) / (n * sxx - sx * sx);
}

}  // namespace fin_test
