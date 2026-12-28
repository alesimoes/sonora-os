// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel's six filter sections, from the control values to the analog
// targets: one place, so the audio and the drawn curve cannot differ.
#pragma once

#include "sonora/dsp/biquad.h"
#include "sonora/native/channel.h"

namespace sonora::native::channel {

// Section numbers, and the band numbers of the response curve.
enum : int { kSecHpf = 0, kSecLpf, kSecLf, kSecLmf, kSecHmf, kSecHf, kSections };
constexpr int kBandSections = kSections - kSecLf;

struct BandControl {
    double freq, q, gain_db;
    bool bell;  // the outer bands only; the mids are always bells
};

struct EqControls {
    double hpf_freq, hpf_q, lpf_freq, lpf_q;
    BandControl band[kBandSections];  // LF, LMF, HMF, HF
    int type;                         // kEqTypeA, kEqTypeB
};

// EQ type A: +-15 dB, Q 0.5 to 2.5. Type B: the whole travel, +-18 dB, Q 0.5 to 4.
inline double type_gain(int type, double g) noexcept {
    const double lim = type == kEqTypeA ? 15.0 : 18.0;
    return g > lim ? lim : (g < -lim ? -lim : g);
}
inline double type_q(int type, double q) noexcept {
    const double lim = type == kEqTypeA ? 2.5 : 4.0;
    return q > lim ? lim : q;
}

inline bool hpf_on(double freq) noexcept { return freq >= kHpfOffBelowHz; }
inline bool lpf_on(double freq) noexcept { return freq <= kLpfOffAboveHz; }

inline dsp::FilterSpec section_spec(const EqControls& c, int section) noexcept {
    if (section == kSecHpf) return {dsp::Shape::HighPass, c.hpf_freq, c.hpf_q, 0.0};
    if (section == kSecLpf) return {dsp::Shape::LowPass, c.lpf_freq, c.lpf_q, 0.0};
    const BandControl& b = c.band[section - kSecLf];
    dsp::Shape shape = dsp::Shape::Peak;
    if (section == kSecLf && !b.bell) shape = dsp::Shape::LowShelf;
    if (section == kSecHf && !b.bell) shape = dsp::Shape::HighShelf;
    return {shape, b.freq, type_q(c.type, b.q), type_gain(c.type, b.gain_db)};
}

// dsp::design_matched, but for the high shelves it cannot match (eq_design.cpp).
dsp::BiquadCoeffs design_section(const dsp::FilterSpec& spec, double rate) noexcept SONORA_RT;

// The controls of each band, LF first.
struct BandIds {
    std::uint32_t freq, q, gain, bell;  // bell == kParamCount: always a bell
};
constexpr BandIds kBandIds[kBandSections] = {{kLfFreq, kLfQ, kLfGain, kLfBell},
                                             {kLmfFreq, kLmfQ, kLmfGain, kParamCount},
                                             {kHmfFreq, kHmfQ, kHmfGain, kParamCount},
                                             {kHfFreq, kHfQ, kHfGain, kHfBell}};

}  // namespace sonora::native::channel
