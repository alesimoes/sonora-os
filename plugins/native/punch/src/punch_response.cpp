// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Punch's static curve: the ratio's gain computer (curves.h) behind the
// input gain, with output and mix, at the settled detector
// (response_dynamics.h). The colour stage is not in it.
#include "curves.h"
#include "sonora/dsp/dynamics.h"
#include "sonora/native/response_dynamics.h"

namespace sonora::native {

namespace {

using namespace punch;

class PunchResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Transfer; }

    void transfer(const ParamSnapshot& p, const float* in_db, float* out_db, std::uint32_t n) const noexcept override {
        const Curve& c = curve_of(static_cast<int>(std::lround(p.get(kRatio, 3.0f))));
        const double input = p.get(kInput, 0.0f), output = p.get(kOutput, 0.0f);
        const double mix = p.get(kMix, 100.0f) * 0.01;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double x = in_db[i] + input;
            const double red = x - dsp::compressor_curve_db(x, c.threshold_db, c.ratio, c.knee_db);
            out_db[i] = static_cast<float>(in_db[i] + mixed_db(input + output - red, mix));
        }
    }
};

const PunchResponse kModel;

}  // namespace

const ResponseModel* punch_response() noexcept { return &kModel; }

}  // namespace sonora::native
