// SPDX-License-Identifier: GPL-3.0-or-later
//
// The mix bus compressor's static transfer curve: the same gain computer with the ratio switch
// interpolated as the processor does, make-up and mix (the colour stage is off at its default 0 %) (ADR-0272): a pure function of a copy of the
// parameter values, at the settled detector (response_dynamics.h).
#include <cmath>

#include "sonora/dsp/dynamics.h"
#include "sonora/native/mixbus.h"
#include "sonora/native/response_dynamics.h"

namespace sonora::native {

namespace {

using namespace mixbus;

class MixBusResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Transfer; }

    void transfer(const ParamSnapshot& p, const float* in_db, float* out_db, std::uint32_t n) const noexcept override {
        const double thr = p.get(kThreshold, -12.0f), knee = p.get(kKnee, 3.0f);
        const double ratio = ratio_at(p.get(kRatio, 1.0f)), makeup = p.get(kMakeup, 0.0f);
        const double mix = p.get(kMix, 100.0f) * 0.01;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double x = in_db[i];
            const double red = x - dsp::compressor_curve_db(x, thr, ratio, knee);
            out_db[i] = static_cast<float>(x + mixed_db(makeup - red, mix));
        }
    }

    std::uint32_t nodes(const ParamSnapshot& p, GraphNode* out, std::uint32_t max) const noexcept override {
        return threshold_node(out, max, kThreshold, kRatio, p.get(kThreshold, -12.0f));
    }
};

const MixBusResponse kModel;

}  // namespace

const ResponseModel* mixbus_response() noexcept { return &kModel; }

}  // namespace sonora::native
