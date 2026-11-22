// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words and the saturation memory of the trim panel (ADR-0345): a band
// held at the Range for a moment does not warn, one held for the window does,
// the first frames never warn, and a history reset leaves nothing behind.
#include <string>
#include <vector>

#include "trim_rig.h"
#include "trim_text.h"

using namespace sonora::ui;

namespace {

int texts() {
    CHECK(trim_db_text(1.24) == "+1.2 dB");
    CHECK(trim_db_text(-0.4) == "-0.4 dB");
    CHECK(trim_db_text(0.0) == "0.0 dB");
    CHECK(trim_db_text(-0.04) == "0.0 dB");   // never "-0.0"
    CHECK(trim_rms_text(0.84) == "trim 0.8 dB");
    CHECK(trim_ab_text(0.0).empty());
    CHECK(trim_ab_text(-1.2) == "A/B -1.2 dB");
    CHECK(trim_warning_text(5, 24, false) == "held at the Range: 5 of 24 bands");
    CHECK(trim_warning_text(5, 24, true).find("Raise Range") != std::string::npos);
    return 0;
}

std::vector<float> pinned(int n, float range) {
    std::vector<float> v(24, 0.5f);
    for (int i = 0; i < n; ++i) v[static_cast<std::size_t>(i)] = (i % 2 == 0 ? range : -range);
    return v;
}

int window_rules() {
    TrimSatHistory h;
    for (std::size_t i = 0; i + 1 < kTrimHistoryFrames; ++i) h.push(pinned(6, 3.0f), 3.0);
    CHECK(!h.warning());                      // not a full window yet
    h.push(pinned(6, 3.0f), 3.0);
    CHECK(h.sustained() == 6 && h.warning());
    CHECK(h.bar_sustained(0) && h.bar_sustained(5) && !h.bar_sustained(6));
    // The margin: 0.05 dB under the Range is still held; 0.2 is not.
    h.reset();
    for (std::size_t i = 0; i < kTrimHistoryFrames; ++i) h.push(pinned(4, 2.96f), 3.0);
    CHECK(h.sustained() == 4);
    h.reset();
    for (std::size_t i = 0; i < kTrimHistoryFrames; ++i) h.push(pinned(4, 2.8f), 3.0);
    CHECK(h.sustained() == 0 && !h.warning());
    return 0;
}

int brief_touch_does_not_warn() {
    TrimSatHistory h;
    for (std::size_t i = 0; i < kTrimHistoryFrames; ++i)
        h.push(i < 10 ? pinned(8, 3.0f) : pinned(0, 3.0f), 3.0);   // held a third of the window
    CHECK(h.sustained() == 0 && !h.warning());
    return 0;
}

int fewer_than_the_threshold() {
    TrimSatHistory h;
    for (std::size_t i = 0; i < kTrimHistoryFrames; ++i) h.push(pinned(kTrimWarnBands - 1, 3.0f), 3.0);
    CHECK(h.sustained() == kTrimWarnBands - 1 && !h.warning());
    return 0;
}

int no_range_pins_nothing() {
    TrimSatHistory h;
    for (std::size_t i = 0; i < kTrimHistoryFrames; ++i) h.push(pinned(10, 3.0f), 0.0);
    CHECK(h.sustained() == 0);
    return 0;
}

int reset_clears() {
    TrimSatHistory h;
    for (std::size_t i = 0; i < kTrimHistoryFrames; ++i) h.push(pinned(10, 3.0f), 3.0);
    CHECK(h.warning());
    h.reset();
    CHECK(h.frames() == 0 && !h.warning());
    return 0;
}

}  // namespace

int main() {
    if (int r = texts()) return r;
    if (int r = window_rules()) return r;
    if (int r = brief_touch_does_not_warn()) return r;
    if (int r = fewer_than_the_threshold()) return r;
    if (int r = no_range_pins_nothing()) return r;
    if (int r = reset_clears()) return r;
    return 0;
}
