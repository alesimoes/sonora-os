// SPDX-License-Identifier: GPL-3.0-or-later
//
// The compressor's static transfer curve: the gain computer of Giannoulis et al. (JAES 2012, eq. 4)
// with its make-up and mix (ADR-0272): a pure function of a copy of the
// parameter values, at the settled detector (response_dynamics.h). Auto
// make-up is not in it: it is measured on the programme (compressor.cpp), so no
// one gain can be drawn for it.
#include <cmath>

#include "sonora/dsp/dynamics.h"
#include "sonora/native/compressor.h"
#include "sonora/native/response_dynamics.h"

namespace sonora::native {

namespace {

using namespace compressor;

class CompressorResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Transfer; }

    void transfer(const ParamSnapshot& p, const float* in_db, float* out_db, std::uint32_t n) const noexcept override {
        const double thr = p.get(kThreshold, -20.0f), knee = p.get(kKnee, 6.0f);
        const double ratio = std::fmax(1.0, p.get(kRatio, 4.0f));
        const double makeup = p.get(kMakeup, 0.0f), mix = p.get(kMix, 100.0f) * 0.01;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double x = in_db[i];
            const double red = x - dsp::compressor_curve_db(x, thr, ratio, knee);
            out_db[i] = static_cast<float>(x + mixed_db(makeup - red, mix));
        }
    }

    std::uint32_t nodes(const ParamSnapshot& p, GraphNode* out, std::uint32_t max) const noexcept override {
        return threshold_node(out, max, kThreshold, kRatio, p.get(kThreshold, -20.0f));
    }
};

const CompressorResponse kModel;

}  // namespace

const ResponseModel* compressor_response() noexcept { return &kModel; }

}  // namespace sonora::native
