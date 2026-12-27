// SPDX-License-Identifier: GPL-3.0-or-later
#include "half_speed_play.h"

#include "sonora/api/varispeed.h"

namespace sonora::ui {

namespace {

constexpr double kHalf = 0.5;

// "1.25" whatever the locale: the ratio is a whole number of millionths.
std::string ratio_text(double ratio) {
    const auto micro = static_cast<long long>(ratio * 1e6 + 0.5);
    std::string frac = std::to_string(micro % 1000000);
    frac.insert(0, 6 - frac.size(), '0');
    return std::to_string(micro / 1000000) + "." + frac;
}

}  // namespace

bool HalfSpeedPlay::press(TransportMode now, std::string& why) {
    if (!send_ || !speed_) {
        why = "no engine to play at half speed";
        return false;
    }
    if (now != TransportMode::Stopped) {
        send_("transport.toggle_play", {});
        return true;
    }
    if (!active_) before_ = speed_();
    send_(api::kVarispeedCommand, ratio_text(kHalf));
    if (speed_() != kHalf) {
        why = "this engine cannot change the playback speed; nothing was played";
        return false;
    }
    active_ = true;
    rolled_ = false;
    waiting_ = 0;
    send_("transport.play", {});
    return true;
}

void HalfSpeedPlay::on_transport(TransportMode now) {
    if (!active_) return;
    if (now != TransportMode::Stopped) {
        rolled_ = true;
        return;
    }
    if (rolled_ || ++waiting_ > kStartTicks) finish();
}

void HalfSpeedPlay::finish() {
    active_ = false;
    // A speed the operator typed meanwhile is theirs and stays.
    if (speed_() == kHalf && before_ != kHalf) send_(api::kVarispeedCommand, ratio_text(before_));
}

}  // namespace sonora::ui
