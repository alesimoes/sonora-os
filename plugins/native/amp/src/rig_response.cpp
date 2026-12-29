// SPDX-License-Identifier: GPL-3.0-or-later
//
// The curve AS Amp's panel draws (ADR-0417 sections 5 and 9): the response of
// the cabinet the head plays through, resolved as the player resolves it
// (cabinets::rig(), cab_setup()); with "head_on" off, of every voice's. It is the cabinet's alone, not the head's:
// the microphone's side of the rig, as AS Cab draws it. For a voice that is no
// head (and the head on), with "cab" off, or with a part not written, every point is kNoCurveDb
// and nothing is drawn.
#include <cstdint>

#include "amp_impl.h"
#include "cab_curve.h"
#include "cab_model.h"
#include "heads/head_rig.h"
#include "sonora/cabinets/rig.h"
#include "sonora/native/ui_hints.h"

namespace sonora::native::amp {

namespace {

const CurveDecl kCurves[] = {{"response", "Frequency response", "Hz", "dB", 128, true, 20.0f, 20000.0f, -36.0f, 12.0f}};
const UiHints kUiHints = {nullptr, 0, nullptr, 0, kCurves, 1};

std::uint32_t choice(const ParamSnapshot& p, std::uint32_t index, float fallback) noexcept {
    const float v = p.get(index, fallback);
    return v > 0.0f ? static_cast<std::uint32_t>(v + 0.5f) : 0u;
}

bool cabinet_curve(const ParamSnapshot& p, const float* hz, float* db, std::uint32_t n) noexcept {
    const std::uint32_t voice = choice(p, kVoice, 0.0f);
    // With the head off every voice plays the cabinet (head_off.cpp).
    const bool head_off = choice(p, kHeadOn, 1.0f) == 0;
    if ((cabinets::partner(voice) == nullptr && !head_off) || choice(p, kCab, 1.0f) == 0) return false;
    const std::uint32_t box = choice(p, kCabBox, 0.0f);
    // The own response is a file: nothing anyone computed.
    if (box == kBoxOwn) return false;
    if (box > kBoxOwn) {
        cab::CabSetup s;
        s.cabinet = box - kBoxOwn;
        s.mic = older_mic(choice(p, kCabMic, 0.0f));
        s.position = choice(p, kCabPosition, 1.0f);
        return cab::voiced_magnitude_db(s, hz, db, n);
    }
    const cabinets::Rig r =
        cabinets::rig(voice, {choice(p, kCabShape, 0.0f), choice(p, kCabSpeaker, 0.0f), choice(p, kCabMic, 0.0f)});
    const double distance = p.get(kCabDistance, static_cast<float>(cabinets::kDefaultDistanceCm));
    const bool mic_on = choice(p, kCabMicOn, 1.0f) != 0;
    return cab::miked_magnitude_db(cab_setup(r, choice(p, kCabPosition, 1.0f), distance, mic_on), hz, db, n);
}

class RigResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Frequency; }

    void frequency(const ParamSnapshot& p, double sample_rate, const float* hz, float* db, std::uint32_t n,
                   int) const noexcept override {
        if (cabinet_curve(p, hz, db, n)) {
            cab::add_cuts(p.get(kCabLowCut, 20.0f), p.get(kCabHighCut, 20000.0f),
                          sample_rate > 0.0 ? sample_rate : 48000.0, hz, db, n);
            return;
        }
        for (std::uint32_t i = 0; i < n; ++i) db[i] = cab::kNoCurveDb;
    }
};

const RigResponse kModel;

}  // namespace

const ResponseModel* rig_response() noexcept { return &kModel; }
const UiHints* rig_ui_hints() noexcept { return &kUiHints; }

}  // namespace sonora::native::amp
