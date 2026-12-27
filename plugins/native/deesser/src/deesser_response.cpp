// SPDX-License-Identifier: GPL-3.0-or-later
//
// The de-esser's static transfer curve at the detector's centre frequency: the level of a tone at
// the band's centre against the level out, where the bell (or the wide gain) cuts by the compressor law, limited
// to the range (ADR-0272). With relative detection the axis is the detector's: how far the band sits under
// the whole signal, in dB, and the handle is the sensitivity (ADR-0390): a pure function of a copy of the
// parameter values, at the settled detector (response_dynamics.h).
#include <cmath>

#include "sonora/dsp/dynamics.h"
#include "sonora/native/deesser.h"
#include "sonora/native/response_dynamics.h"

namespace sonora::native {

namespace {

using namespace deesser;

class DeesserResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Transfer; }

    void transfer(const ParamSnapshot& p, const float* in_db, float* out_db, std::uint32_t n) const noexcept override {
        const double thr = trigger(p), knee = p.get(kKnee, 6.0f);
        const double ratio = std::fmax(1.0, p.get(kRatio, 4.0f)), range = p.get(kRange, 12.0f);
        const double trim = p.get(kOutput, 0.0f);
        for (std::uint32_t i = 0; i < n; ++i) {
            const double x = in_db[i];
            double cut = x - dsp::compressor_curve_db(x, thr, ratio, knee);
            if (cut > range) cut = range;
            out_db[i] = static_cast<float>(x - cut + trim);
        }
    }

    std::uint32_t nodes(const ParamSnapshot& p, GraphNode* out, std::uint32_t max) const noexcept override {
        return threshold_node(out, max, relative(p) ? kSensitivity : kThreshold, kRatio,
                              static_cast<float>(trigger(p)));
    }

private:
    static bool relative(const ParamSnapshot& p) noexcept { return p.get(kDetect, 0.0f) >= 0.5f; }
    static double trigger(const ParamSnapshot& p) noexcept {
        return relative(p) ? p.get(kSensitivity, -12.0f) : p.get(kThreshold, -30.0f);
    }
};

const DeesserResponse kModel;

}  // namespace

const ResponseModel* deesser_response() noexcept { return &kModel; }

}  // namespace sonora::native
