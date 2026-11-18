// SPDX-License-Identifier: GPL-3.0-or-later
//
// The phaser's and flanger's sweep as the editor draws it (ADR-0272, slice
// D): one period of the LFO, -1 .. +1 times the depth (100 % is two octaves
// either way of the centre, phaser.cpp), the right channel offset by the
// stereo spread. A pure function of a copy of the parameter values.
#include "sonora/native/phaser.h"
#include "sonora/native/response_shape.h"

namespace sonora::native {

namespace {

using namespace phaser;

class PhaserResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Shape; }

    void shape(const ParamSnapshot& p, int channel, float* y, std::uint32_t n) const noexcept override {
        const auto lfo = p.get(kShape, 0.0f) >= 0.5f ? dsp::LfoShape::Triangle : dsp::LfoShape::Sine;
        const double offset = channel == 1 ? p.get(kSpread, 50.0f) * 0.005 : 0.0;
        lfo_period(lfo, p.get(kDepth, 60.0f) * 0.01, offset, y, n);
    }
};

const PhaserResponse kModel;

}  // namespace

const ResponseModel* phaser_response() noexcept { return &kModel; }

}  // namespace sonora::native
