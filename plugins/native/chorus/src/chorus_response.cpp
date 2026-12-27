// SPDX-License-Identifier: GPL-3.0-or-later
//
// The chorus's modulation as the editor draws it (ADR-0272, slice D): one
// period of the first voice's delay swing, -1 .. +1 times depth / the depth
// parameter's top (kDepthMaxMs), the right channel offset by the stereo
// spread. A pure function of a copy of the parameter values.
#include "sonora/native/chorus.h"

#include <algorithm>
#include <cmath>

#include "sonora/native/response_shape.h"

namespace sonora::native {

namespace {

using namespace chorus;

class ChorusResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Shape; }

    void shape(const ParamSnapshot& p, int channel, float* y, std::uint32_t n) const noexcept override {
        const auto lfo = p.get(kShape, 0.0f) >= 0.5f ? dsp::LfoShape::Triangle : dsp::LfoShape::Sine;
        const double depth = p.get(kDepth, 2.5f) / kDepthMaxMs;
        // What 100 % spread is depends on the voicing (chorus.h).
        const int voices = std::max(1, static_cast<int>(std::lround(p.get(kVoices, 2.0f))));
        const int voicing = p.get(kVoicing, 0.0f) >= 0.5f ? kWide : kClassic;
        const double offset = channel == 1 ? right_offset(voicing, voices, p.get(kSpread, 50.0f)) : 0.0;
        lfo_period(lfo, depth, offset, y, n);
    }
};

const ChorusResponse kModel;

}  // namespace

const ResponseModel* chorus_response() noexcept { return &kModel; }

}  // namespace sonora::native
