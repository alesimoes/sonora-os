// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>
#include <utility>

#include "sonora/ui_master_assistant/master_format.h"

namespace sonora::ui_master {

using namespace sonora::analyze;

std::vector<std::string> fix_reasons(const MasterDiagnosis& before) {
    std::vector<std::string> out;
    // The worst band first: the spec's block shows the first reason, the rest
    // are listed under it.
    std::vector<int> bands;
    for (int i = 0; i < kThirdOctaveBands; ++i) {
        const auto k = static_cast<std::size_t>(i);
        if (before.band_valid[k] && std::fabs(before.deviation_db[k]) > kFixInMixBandDb) bands.push_back(i);
    }
    for (std::size_t a = 0; a < bands.size(); ++a)
        for (std::size_t b = a + 1; b < bands.size(); ++b)
            if (std::fabs(before.deviation_db[static_cast<std::size_t>(bands[b])]) >
                std::fabs(before.deviation_db[static_cast<std::size_t>(bands[a])]))
                std::swap(bands[a], bands[b]);
    for (int i : bands) {
        const auto k = static_cast<std::size_t>(i);
        const int hz = static_cast<int>(kThirdOctaveHz[k]);
        const double dev = before.deviation_db[k];
        out.push_back((hz >= 1000 ? fmt("%g kHz", hz / 1000.0) : fmt("%d Hz", hz)) +
                      fmt(" is %.1f dB too %s", std::fabs(dev), dev >= 0.0 ? "much" : "little"));
    }
    if (before.low_side_db > 0.0) out.push_back("the low end carries more side energy than mid");
    if (before.correlation < 0.0) out.push_back("stereo correlation is negative");
    return out;
}

}  // namespace sonora::ui_master
