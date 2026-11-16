// SPDX-License-Identifier: GPL-3.0-or-later
//
// The limiter's static transfer curve: input gain into a brick wall at the ceiling (ADR-0272): a pure function of a copy of the
// parameter values, at the settled detector (response_dynamics.h).
#include <cmath>

#include "sonora/dsp/dynamics.h"
#include "sonora/native/limiter.h"
#include "sonora/native/response_dynamics.h"

namespace sonora::native {

namespace {

using namespace limiter;

class LimiterResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Transfer; }

    void transfer(const ParamSnapshot& p, const float* in_db, float* out_db, std::uint32_t n) const noexcept override {
        const double drive = p.get(kInput, 0.0f), ceiling = p.get(kCeiling, -1.0f);
        for (std::uint32_t i = 0; i < n; ++i) out_db[i] = static_cast<float>(std::fmin(in_db[i] + drive, ceiling));
    }

    std::uint32_t nodes(const ParamSnapshot& p, GraphNode* out, std::uint32_t max) const noexcept override {
        // The knee of the curve: dragged along the ceiling it sets the
        // input gain, vertically the ceiling.
        if (max == 0) return 0;
        out[0] = GraphNode{};
        out[0].kind = NodeKind::Ceiling;
        out[0].y_param = kCeiling;
        out[0].x_param = kInput;
        out[0].x = p.get(kCeiling, -1.0f) - p.get(kInput, 0.0f);
        out[0].y = p.get(kCeiling, -1.0f);
        return 1;
    }
};

const LimiterResponse kModel;

}  // namespace

const ResponseModel* limiter_response() noexcept { return &kModel; }

}  // namespace sonora::native
