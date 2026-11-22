// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Bounce window's "x real time" (ADR-0305): an offline bounce that runs
// plug-in inserts may render slower than the disk allows, so the operator is
// told how fast it goes. Display only: the figure is the audio rendered so
// far over the wall time since Bounce was pressed, and it is 0 (not
// shown) rather than a guess until there is a measurement to divide.
#include <algorithm>
#include <chrono>

#include "shell_model.h"

namespace sonora::ui {

namespace {

double steady_seconds() {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
}

}  // namespace

void ShellModel::noteBounceStart(bool real_time, qlonglong start, qlonglong end, qlonglong preroll) {
    bounce_offline_ = !real_time;
    bounce_t0_ = bounce_clock_ ? bounce_clock_() : steady_seconds();
    bounce_speed_ = 0.0;
    const double rate = static_cast<double>(engine_.info().sample_rate);
    const bool known = end > start && start >= 0 && rate > 0.0;
    bounce_seconds_ = known ? static_cast<double>(end - start + std::max<qlonglong>(0, preroll)) / rate
                            : 0.0;
}

void ShellModel::noteBounceProgress(bool running) {
    if (!running || !bounce_offline_ || bounce_seconds_ <= 0.0) {
        bounce_speed_ = 0.0;
        bounce_t0_ = -1.0;
        return;
    }
    const double now = bounce_clock_ ? bounce_clock_() : steady_seconds();
    const double wall = now - bounce_t0_;
    // Measured from the click, so the hosts' start-up counts: the figure is
    // what the operator waits for. A fraction of 0 has nothing to divide.
    bounce_speed_ = wall > 0.0 && bounce_progress_ > 0.0
                        ? static_cast<qreal>(bounce_seconds_ * bounce_progress_ / wall)
                        : 0.0;
}

}  // namespace sonora::ui
