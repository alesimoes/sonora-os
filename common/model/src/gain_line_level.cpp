// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/gain_line_level.h"

#include <cmath>

namespace sonora::model {

double gain_line_db_at(const std::vector<GainPoint>& line, Frames src) {
    if (line.empty()) return 0.0;
    if (src <= line.front().at) return line.front().db;
    if (src >= line.back().at) return line.back().db;
    std::size_t hi = 1;
    while (line[hi].at <= src) ++hi;
    const GainPoint& a = line[hi - 1];
    const GainPoint& b = line[hi];
    const double ga = std::pow(10.0, a.db / 20.0), gb = std::pow(10.0, b.db / 20.0);
    const double x = static_cast<double>(src - a.at) / static_cast<double>(b.at - a.at);
    return 20.0 * std::log10(ga + x * (gb - ga));
}

}  // namespace sonora::model
