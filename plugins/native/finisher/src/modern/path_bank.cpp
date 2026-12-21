// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/modern/path_bank.h"

#include <cmath>

namespace sonora::finisher::modern {

bool PathBank::prepare(const std::vector<PathSet>& table, PathFactory& factory, double sample_rate,
                       std::uint32_t max_frames, std::uint32_t channels, std::uint32_t budget, std::string& error) {
    slots_.clear();
    slots_.resize(table.size());
    const auto ramp = static_cast<std::uint32_t>(std::lround(kActivationMs * 1e-3 * sample_rate));
    for (std::size_t i = 0; i < table.size(); ++i) {
        Slot& s = slots_[i];
        if (!s.runner.prepare(table[i], factory, sample_rate, max_frames, channels, budget, error)) {
            error = "profile " + std::to_string(i) + ": " + error;
            slots_.clear();
            return false;
        }
        for (std::size_t p = 0; p < table[i].paths.size(); ++p) {
            s.level[p] = static_cast<float>(std::pow(10.0, table[i].paths[p].level_db / 20.0));
            s.macro[p] = table[i].paths[p].macro;
        }
        s.active.set_ramp_samples(ramp);
        s.active.reset(0.0);
    }
    return true;
}

void PathBank::set_gains(Slot& s, double activation, const MacroValues& macros) noexcept {
    for (std::size_t p = 0; p < s.runner.path_count(); ++p)
        s.runner.set_gain(p, static_cast<float>(activation) * path_gain(s.level[p], s.macro[p], macros));
}

void PathBank::land(std::size_t profile, bool modern, const MacroValues& macros) noexcept {
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        Slot& s = slots_[i];
        s.want = modern && i == profile ? 1.0 : 0.0;
        s.active.reset(s.want);
        set_gains(s, s.active.current(), macros);
        s.runner.land_gains();
    }
}

void PathBank::reset(std::size_t profile, bool modern, const MacroValues& macros) noexcept {
    for (Slot& s : slots_) s.runner.reset();
    land(profile, modern, macros);
}

void PathBank::process(const float* const* in, float* const* out, std::uint32_t frames, std::size_t profile,
                       bool modern, const MacroValues& macros) noexcept {
    ran_ = false;
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        Slot& s = slots_[i];
        if (s.runner.path_count() == 0) continue;
        // Only on a change: set_target() restarts the ramp.
        const double want = modern && i == profile ? 1.0 : 0.0;
        if (want != s.want) {
            s.want = want;
            s.active.set_target(want);
        }
        set_gains(s, s.active.advance(frames), macros);
        if (s.runner.silent()) continue;
        s.runner.process(in, out, frames);
        ran_ = true;
    }
}

}  // namespace sonora::finisher::modern
