// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/macros.h"

#include <algorithm>
#include <cmath>

namespace sonora::finisher::modern {

float path_gain(float level_linear, Macro macro, const MacroValues& macros) noexcept {
    if (!std::isfinite(level_linear) || level_linear <= 0.0f) return 0.0f;
    if (macro == Macro::None) return level_linear;
    const float pct = macros[static_cast<std::size_t>(macro) - 1];
    if (!std::isfinite(pct) || pct <= 0.0f) return 0.0f;
    return level_linear * std::min(pct, kMacroMaxPercent) * 0.01f;
}

float path_gain(const PathSpec& path, const MacroValues& macros) noexcept {
    const auto level = static_cast<float>(std::pow(10.0, path.level_db / 20.0));
    return path_gain(level, path.macro, macros);
}

}  // namespace sonora::finisher::modern
