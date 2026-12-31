// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the EQ's processor (eq.cpp) and its analytic response
// (eq_response.cpp) must agree on: which parameters make a band, and the
// section a band's settings design.
#pragma once

#include <cstdint>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/native/eq.h"
#include "sonora/native/ui_hints.h"
#include "sonora/plugin/telemetry.h"

namespace sonora::native::eqdsp {

const UiHints* ui_hints() noexcept;

// Bands, as the response model numbers them: 0 high-pass, 1 low-pass, then
// the ones with a gain.
constexpr int kBands = 8;
constexpr int kFirstGainBand = 2;

// Meter slots: the levels, then per gain band how far it has moved and, after
// those, the level its threshold is compared with. Append-only.
constexpr std::uint32_t kMeterIn = 0, kMeterOut = 1, kDynMeterSlot = 2;
constexpr std::uint32_t kLevelMeterSlot = kDynMeterSlot + eq::kGainBands;
static_assert(kLevelMeterSlot + eq::kGainBands <= plugin::kMaxTelemetryMeters);

struct GainBand {
    std::uint32_t on, freq, gain, q;
    int type;  // the shape it is by default
};
inline constexpr GainBand kGainBandParams[eq::kGainBands] = {
    {eq::kLowShelfOn, eq::kLowShelfFreq, eq::kLowShelfGain, eq::kLowShelfQ, eq::kTypeLowShelf},
    {eq::kHighShelfOn, eq::kHighShelfFreq, eq::kHighShelfGain, eq::kHighShelfQ, eq::kTypeHighShelf},
    {eq::bell(0, 0), eq::bell(0, 1), eq::bell(0, 2), eq::bell(0, 3), eq::kTypeBell},
    {eq::bell(1, 0), eq::bell(1, 1), eq::bell(1, 2), eq::bell(1, 3), eq::kTypeBell},
    {eq::bell(2, 0), eq::bell(2, 1), eq::bell(2, 2), eq::bell(2, 3), eq::kTypeBell},
    {eq::bell(3, 0), eq::bell(3, 1), eq::bell(3, 2), eq::bell(3, 3), eq::kTypeBell},
};

inline dsp::FilterSpec band_spec(int type, double freq_hz, double q, double gain_db) noexcept {
    switch (type) {
        // A bell's Q goes to 18, where a shelf is a resonance and no shelf:
        // a shelf keeps to the range of the shelves' own Q controls.
        case eq::kTypeLowShelf: return {dsp::Shape::LowShelf, freq_hz, dsp::clamp(q, 0.5, 1.5), gain_db};
        case eq::kTypeHighShelf: return {dsp::Shape::HighShelf, freq_hz, dsp::clamp(q, 0.5, 1.5), gain_db};
        case eq::kTypeNotch: return {dsp::Shape::Notch, freq_hz, q, 0.0};
        default: return {dsp::Shape::Peak, freq_hz, q, gain_db};
    }
}

}  // namespace sonora::native::eqdsp
