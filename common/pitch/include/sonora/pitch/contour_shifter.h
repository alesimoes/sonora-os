// SPDX-License-Identifier: GPL-3.0-or-later
//
// The editor's render seam (ADR-0360 section 4): one pitch-synchronous pass
// over the whole region along per-frame curves. The real one is LP-PSOLA,
// TD-PSOLA's marks and windows on the linear-prediction residual
// (PsolaContourShifter, src/psola_render.cpp); FakeContourShifter
// applies only the gain curve and records the call. Offline only: never
// called from `process`.
//
// Invariants every implementation keeps, each a test: where ratio, formant
// ratio and gain are 1 for longer than two periods the output equals the
// input sample for sample; the output has the input's length; unvoiced
// stretches are copied through.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/pitch/marks.h"
#include "sonora/pitch/shifter.h"

namespace sonora::pitch {

// Frame i is centred on sample i * hop, as Contour's, so a region of `length`
// samples has length / hop + 1 frames. Between frames a curve is linear.
struct RenderCurves {
    uint32_t rate = 0;
    std::size_t hop = 0;
    std::vector<float> pitch_ratio;    // target over source frequency
    std::vector<float> formant_ratio;  // envelope stretch, 1 = kept
    std::vector<float> gain;           // linear, ramped by the renderer between frames

    std::size_t frames() const { return pitch_ratio.size(); }
};

// +-700 cents a frame is rendered (ADR-0360 section 4); beyond it, refused.
inline constexpr double kRenderMaxCents = 700.0;
inline constexpr float kRenderMaxGain = 16.0f;

inline RenderCurves unit_curves(uint32_t rate, std::size_t hop, std::size_t length) {
    RenderCurves c;
    c.rate = rate;
    c.hop = hop;
    const std::size_t n = hop == 0 ? 0 : length / hop + 1;
    c.pitch_ratio.assign(n, 1.0f);
    c.formant_ratio.assign(n, 1.0f);
    c.gain.assign(n, 1.0f);
    return c;
}

// The shape and range checks every shifter applies before it renders.
inline bool validate_render_curves(const RenderCurves& c, std::size_t length, std::string& why) {
    if (c.hop == 0 || c.rate == 0) {
        why = "tune: the render curves have no frame rate";
        return false;
    }
    const std::size_t n = length / c.hop + 1;
    if (c.pitch_ratio.size() != n || c.formant_ratio.size() != n || c.gain.size() != n) {
        why = "tune: the render curves do not cover the audio";
        return false;
    }
    const double lo = std::exp2(-kRenderMaxCents / 1200.0) - 1e-6;
    const double hi = std::exp2(kRenderMaxCents / 1200.0) + 1e-6;
    for (std::size_t i = 0; i < n; ++i) {
        // Written so a NaN fails them too.
        if (!(c.pitch_ratio[i] >= lo && c.pitch_ratio[i] <= hi) ||
            !(c.formant_ratio[i] >= lo && c.formant_ratio[i] <= hi)) {
            why = "tune: a shift beyond 700 cents cannot be rendered; move the note closer";
            return false;
        }
        if (!(c.gain[i] >= 0.0f && c.gain[i] <= kRenderMaxGain)) {
            why = "tune: the gain curve is out of range";
            return false;
        }
    }
    return true;
}

class ContourShifter {
public:
    virtual ~ContourShifter() = default;
    // Renders every channel of `input` along `curves`, using `marks` found on
    // the mono mix. `output` has the input's channels and length. False with
    // `why` leaves `output` untouched.
    virtual bool render(const Planar& input, uint32_t rate, const PitchMarks& marks,
                        const RenderCurves& curves, Planar& output, std::string& why) = 0;
};

// Multiplies by the gain curve (linear between frames) and leaves the pitch
// alone, so unit curves give the input back exactly. Records every call.
class FakeContourShifter : public ContourShifter {
public:
    struct Call {
        std::size_t channels = 0;
        std::size_t frames = 0;
        uint32_t rate = 0;
        std::size_t marks = 0;
        RenderCurves curves;
    };

    bool render(const Planar& input, uint32_t rate, const PitchMarks& marks,
                const RenderCurves& curves, Planar& output, std::string& why) override;

    const std::vector<Call>& calls() const { return calls_; }
    // When set, the next calls refuse with this reason.
    void refuse_with(const std::string& why) { refusal_ = why; }

private:
    std::vector<Call> calls_;
    std::string refusal_;
};

// LP-PSOLA (Moulines and Charpentier 1990, section 4), offline: synthesis
// marks along the target period, each taking the grain of the nearest
// analysis mark (two-period window scaled to the local period) cut from the
// linear-prediction residual and filtered back by the same all-pole model,
// so the envelope stays put; the formant ratio reads that model on a
// stretched frequency axis; the gain is ramped. ADR-0360 section 4.
class PsolaContourShifter : public ContourShifter {
public:
    bool render(const Planar& input, uint32_t rate, const PitchMarks& marks,
                const RenderCurves& curves, Planar& output, std::string& why) override;
};

}  // namespace sonora::pitch
