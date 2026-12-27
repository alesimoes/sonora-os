// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/late_plugins.h"

#include <algorithm>
#include <cstddef>

namespace sonora {

void LatePluginWatch::sample(bool rolling, const std::vector<LateChain>& chains) {
    // The turn that sees the stop still counts what came in since the last.
    const bool count = rolling || rolling_;
    for (const LateChain& c : chains) {
        const auto [it, first] = seen_.emplace(c.strip, c.blocks);
        if (first) continue;
        const uint64_t late = c.blocks < it->second ? c.blocks : c.blocks - it->second;
        it->second = c.blocks;
        if (!count || late == 0) continue;
        total_ += late;
        roll_[c.strip] += late;
    }
    rolling_ = rolling;
}

std::vector<LateChain> LatePluginWatch::take_roll() {
    std::vector<LateChain> out;
    if (rolling_ || roll_.empty()) return out;
    for (const auto& [strip, blocks] : roll_) out.push_back({strip, blocks});
    std::stable_sort(out.begin(), out.end(),
                     [](const LateChain& a, const LateChain& b) { return a.blocks > b.blocks; });
    roll_.clear();
    return out;
}

void LatePluginWatch::forget() {
    seen_.clear();
    roll_.clear();
}

std::string late_plugins_notice(const std::vector<std::pair<std::string, uint64_t>>& strips) {
    if (strips.empty()) return {};
    constexpr std::size_t kNamed = 4;
    std::string s = "Plug-ins answered late while the session played: ";
    for (std::size_t i = 0; i < strips.size() && i < kNamed; ++i) {
        s += (i == 0 ? "\"" : ", \"") + strips[i].first + "\" " + std::to_string(strips[i].second) +
             (strips[i].second == 1 ? " block" : " blocks");
    }
    if (strips.size() > kNamed) {
        const std::size_t more = strips.size() - kNamed;
        s += " and " + std::to_string(more) + (more == 1 ? " more strip" : " more strips");
    }
    return s + ". Each is a gap in that strip, and what follows can play out of step with the"
               " other tracks for a moment. A larger buffer avoids it; so does freezing the track";
}

}  // namespace sonora
