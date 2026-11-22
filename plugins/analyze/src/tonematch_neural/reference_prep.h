// SPDX-License-Identifier: GPL-3.0-or-later
//
// What happens to the reference before the fit (plan ai.tone_match_neural
// §1.2 steps 2-4, ADR-0324 §1): which of the three cases it is, the guitar
// taken out of a mix, and in capture mode the wet and dry files lined up.
// Offline only; allocates.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "sonora/analyze/tone_search.h"
#include "sonora/tonematch/card_tonematch.h"

namespace sonora::analyze::neural {

// ---- case detection ------------------------------------------------------

struct Dominance {
    double harmonic_ratio = 0.0;  // HPSS: harmonic energy / (harmonic + percussive)
    double low_band_ratio = 0.0;  // share of the power under 70 Hz, where no guitar plays
};

// Measured on a 48 kHz mono region.
bool measure_dominance(const MonoBuffer& region, Dominance& out, std::string& error);

// Isolated when the region is mostly sustained tone with nothing below the
// guitar's range; else Mix. A heuristic, so the operator's override exists
// (`--mode`): a drum hit in an otherwise bare stem must not demote it, nor a
// bass line promote a mix.
sonora::tonematch::Mode classify(const Dominance& d);

// ---- isolation (mix mode) ------------------------------------------------

struct Isolation {
    MonoBuffer stem;
    std::string separator_id;       // recorded on the card
    std::string separator_licence;  // SPDX-like; NC propagates to the model
    std::string warning;            // shown to the operator, empty when none
};

// The seam a better separator plugs into (the ONNX stem separator when one
// is installed on the machine; `ai.neural_models` G2's `separate` joins here
// when it lands). Never a silent fallback: the fallback names itself in
// `warning`.
class GuitarIsolator {
public:
    virtual ~GuitarIsolator() = default;
    virtual bool isolate(const MonoBuffer& region, Isolation& out, std::string& error) = 0;
};

// The ONNX stem separator named by SONORA_STEMS_MODEL when it is installed
// and its sidecar manifest gives a licence; else HPSS, which is ours.
std::unique_ptr<GuitarIsolator> make_default_isolator();

// ---- capture alignment ---------------------------------------------------

struct PairAlignment {
    std::size_t wet_begin = 0;
    std::size_t dry_begin = 0;
    std::size_t length = 0;
    double offset_ms = 0.0;    // how much later the dry is than its nominal place
    double confidence = 0.0;   // 0..1, envelope correlation at the best lag
};

constexpr double kMinPairSeconds = 4.0;
constexpr double kMinPairConfidence = 0.2;
constexpr double kMaxAlignSeconds = 1.0;  // search +- this around `nominal`

// wet[i] is taken to line up with dry[i + k] for the best k within
// +-kMaxAlignSeconds of `nominal` (the dry is read with a margin around the
// region). Envelope cross-correlation first, then sample accuracy on the
// signal; the sign of the amp is irrelevant. Both at kAnalysisRate.
bool align_pair(const std::vector<float>& wet, const std::vector<float>& dry, std::size_t nominal, PairAlignment& out,
                std::string& error);

}  // namespace sonora::analyze::neural
