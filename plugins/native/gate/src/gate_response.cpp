// SPDX-License-Identifier: GPL-3.0-or-later
//
// The gate's and the expander's static transfer curve (Giannoulis et al.'s expander law, or a closed and an
// open gate either side of the opening threshold; hysteresis is not drawn) (ADR-0272): a pure function of a copy of the
// parameter values, at the settled detector (response_dynamics.h).
#include <cmath>

#include "sonora/dsp/dynamics.h"
#include "sonora/native/gate.h"
#include "sonora/native/response_dynamics.h"

namespace sonora::native {

namespace {

using namespace gate;

class GateResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Transfer; }

    void transfer(const ParamSnapshot& p, const float* in_db, float* out_db, std::uint32_t n) const noexcept override {
        const bool expander = p.get(kMode, 0.0f) >= 0.5f;
        const double thr = p.get(kThreshold, -40.0f), range = p.get(kRange, -80.0f);
        const double ratio = std::fmax(1.0, p.get(kRatio, 2.0f)), knee = p.get(kKnee, 6.0f);
        for (std::uint32_t i = 0; i < n; ++i) {
            const double x = in_db[i];
            double atten = expander ? x - dsp::expander_curve_db(x, thr, ratio, knee) : (x >= thr ? 0.0 : -range);
            if (atten > -range) atten = -range;
            out_db[i] = static_cast<float>(x - atten);
        }
    }

    std::uint32_t nodes(const ParamSnapshot& p, GraphNode* out, std::uint32_t max) const noexcept override {
        const bool expander = p.get(kMode, 0.0f) >= 0.5f;
        return threshold_node(out, max, kThreshold, expander ? kRatio : kRange, p.get(kThreshold, -40.0f));
    }
};

const GateResponse kModel;

}  // namespace

const ResponseModel* gate_response() noexcept { return &kModel; }

}  // namespace sonora::native
