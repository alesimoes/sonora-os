// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Vari-Mu's static transfer curve (ADR-0272): the remote-cutoff cell's
// bias network and three-halves law (varimu_law.h, the constants process()
// runs) at a settled detector, with the input and output gains, the cell's
// own curvature and the mix. The axis is the level of a steady key
// (response_dynamics.h). The output transformer is left out of the graph:
// its flux corner is 200 Hz, so at a mid-band tone it only adds saturation
// at the very top of its range.
#include <cmath>

#include "sonora/dsp/math.h"
#include "sonora/native/response_dynamics.h"
#include "sonora/native/varimu.h"
#include "varimu_law.h"

namespace sonora::native {

namespace {

using namespace varimu;

class VariMuResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Transfer; }

    void transfer(const ParamSnapshot& p, const float* in_db, float* out_db, std::uint32_t n) const noexcept override {
        const double gin = dsp::db_to_gain(p.get(kInput, 0.0f));
        const double thr = dsp::db_to_gain(p.get(kThreshold, -20.0f));
        const double outg = dsp::db_to_gain(p.get(kOutput, 0.0f));
        const double mix = p.get(kMix, 100.0f) * 0.01;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double dry = dsp::db_to_gain(in_db[i]);
            const double a = dry * gin;
            const double wet = varimu_cell_amplitude(a, varimu_cell_gain(a, thr)) * outg;
            out_db[i] = static_cast<float>(in_db[i] + mixed_db(dsp::gain_to_db(wet / dry, -200.0), mix));
        }
    }

    std::uint32_t nodes(const ParamSnapshot& p, GraphNode* out, std::uint32_t max) const noexcept override {
        // The threshold is a level after the input gain, so on the input
        // axis it sits that much lower.
        const std::uint32_t n = threshold_node(out, max, kThreshold, kInput, p.get(kThreshold, -20.0f));
        if (n != 0) out[0].x -= p.get(kInput, 0.0f);
        return n;
    }
};

const VariMuResponse kModel;

}  // namespace

const ResponseModel* varimu_response() noexcept { return &kModel; }

}  // namespace sonora::native
