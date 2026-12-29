// SPDX-License-Identifier: GPL-3.0-or-later
//
// A cabinet computed from its parts (ADR-0417 section 5): a speaker, the box
// it is in, and a microphone at a place in front of it. For the "cabinet"
// choices from cabinets::kFirstShape on; the older six are cab_voices.h's.
//
// The model, in the frequency domain, from published physics:
// 1. The cone's volume velocity: the closed or open box alignment from the
//    speaker's Thiele-Small figures and the box's volume (Small 1972).
// 2. The speaker's own shape above that: its published on-axis curve, read as
//    a few points, less what step 1 already gives. The far, on-axis response
//    of the model is that curve; a test holds it there.
// 3. The near field: the cone as rings of its real depth, each with its delay
//    and distance to the microphone (a Rayleigh sum), the outer rings falling
//    out of step as the cone breaks up. Position and distance come from this
//    geometry, not from a tilt.
// 4. The other speakers of the cabinet, the baffle's edge and, for an open
//    back, the rear wave round the side: sources with a path length.
// 5. The microphone: its published on-axis curve as points, and the proximity
//    effect of its pattern, |1 + 1 / (jkr)| on its gradient share, relative
//    to the distance the curve was published at.
//
// One function gives the magnitude. The response convolved is its minimum
// phase and the curve drawn is its value, so what is seen is what is heard.
//
// Points are read by eye from the maker's data sheet, at most sixteen a curve,
// with the sheet and the reading's error in the research note. The sheet, its
// picture and a dense tracing are never stored.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/cabinets/catalog.h"
#include "sonora/dsp/circuit.h"  // Value, Origin

namespace sonora::native::cab {

struct CurvePoint {
    double hz = 0.0, db = 0.0;  // hz 0 ends the list
    dsp::Origin origin = dsp::Origin::Assumed;
};
constexpr std::uint32_t kMaxCurvePoints = 16;

struct SpeakerModel {
    dsp::Value fs_hz, q_total, vas_litres;
    dsp::Value cone_radius_m, cone_depth_m;
    dsp::Value breakup_hz;  // where the outer rings leave the centre
    CurvePoint on_axis[kMaxCurvePoints];
};

struct BoxModel {
    dsp::Value litres_per_speaker;
    dsp::Value depth_m, width_m, height_m;
    dsp::Value leak_q;           // the box's own losses
    dsp::Value slant_degrees;    // of the upper speakers; the microphone is on one of them
    std::uint32_t miked = 0;     // which of the catalogue's places it stands at
};

struct MicModel {
    dsp::Value gradient;         // 0 pressure, 0.5 cardioid, 1 figure of eight
    dsp::Value curve_metres;     // the distance on_axis was published at
    CurvePoint on_axis[kMaxCurvePoints];
};

// One file each, under speakers/, boxes/ and mics/.
SpeakerModel broad_75();
SpeakerModel warm_25();
SpeakerModel forward_60();
SpeakerModel tight_20();
SpeakerModel bell_15();
SpeakerModel solid_100();
BoxModel slant_4x12();
BoxModel straight_4x12();
BoxModel oversize_4x12();
BoxModel combo_2x12();
BoxModel closed_2x12();
MicModel dynamic_mic();
MicModel ribbon_mic();
MicModel large_dynamic_mic();
MicModel condenser_mic();

// In the catalogue's order.
inline constexpr SpeakerModel (*kSpeakerModels[])() = {broad_75, warm_25, forward_60, tight_20, bell_15, solid_100};
inline constexpr BoxModel (*kBoxModels[])() = {slant_4x12, straight_4x12, oversize_4x12, combo_2x12, closed_2x12};
inline constexpr MicModel (*kMicModels[])() = {dynamic_mic, ribbon_mic, large_dynamic_mic, condenser_mic};
static_assert(sizeof kSpeakerModels / sizeof kSpeakerModels[0] == cabinets::kSpeakerCount, "a speaker without a model");
static_assert(sizeof kBoxModels / sizeof kBoxModels[0] == cabinets::kCabinetCount - cabinets::kFirstShape + 1,
              "a shape without a model");
static_assert(sizeof kMicModels / sizeof kMicModels[0] == cabinets::kMicCount, "a microphone without a model");

// What the response curve reads where there is nothing to draw: below the
// panel's scale, which then hides the line.
constexpr float kNoCurveDb = -200.0f;

// The parameters' values, as choices.
struct CabSetup {
    std::uint32_t cabinet = cabinets::kFirstShape;
    std::uint32_t speaker = 0;  // 0: the cabinet's own
    std::uint32_t mic = 0, position = 1;
    double distance_cm = cabinets::kDefaultDistanceCm;
    // Off: the same place heard by an ideal pressure pickup, flat and with no
    // proximity effect. The speakers and box stay.
    bool mic_on = true;
};

// dB at each of n frequencies; the average power from 100 Hz to 5 kHz is
// 0 dB, as the older cabinets'. False for a setup that is no shape, or whose
// parts are not written yet. Not real-time; allocates nothing.
bool miked_magnitude_db(const CabSetup& s, const float* hz, float* db, std::uint32_t n) noexcept;

// The minimum-phase response of that magnitude: mono, at kBuiltinRate (cab.h),
// 60 ms. Empty where miked_magnitude_db() is false. Not real-time.
std::vector<float> miked_response(const CabSetup& s);

}  // namespace sonora::native::cab
