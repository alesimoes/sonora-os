// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tremolo's and auto-pan's modulation as the editor draws it (ADR-0272,
// slice D): one period of the LFO, -1 .. +1 times the depth. In tremolo mode
// the right channel is offset by the stereo spread; in auto-pan the one
// pan position moves both channels, so it has no second curve (the right
// channel repeats the left). A pure function of a copy of the parameter values.
#include "sonora/native/tremolo.h"
#include "tremolo_lfo.h"

namespace sonora::native {

namespace {

using namespace tremolo;

class TremoloResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Shape; }

    void shape(const ParamSnapshot& p, int channel, float* y, std::uint32_t n) const noexcept override {
        const bool pan = p.get(kMode, 0.0f) >= 0.5f;
        const int lfo = static_cast<int>(p.get(kShape, 0.0f));
        const double depth = p.get(kDepth, 50.0f) * 0.01;
        const double offset = !pan && channel == 1 ? p.get(kSpread, 0.0f) * 0.005 : 0.0;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double phase = n > 1 ? double(i) / double(n - 1) : 0.0;
            y[i] = static_cast<float>(depth * tremolo_lfo::lfo_at(lfo, phase + offset));
        }
    }
};

const TremoloResponse kModel;

}  // namespace

const ResponseModel* tremolo_response() noexcept { return &kModel; }

}  // namespace sonora::native
