// SPDX-License-Identifier: GPL-3.0-or-later
//
// The curve AS Cab's panel draws (ADR-0417 section 5): the chosen cabinet's
// response with both cuts, without Mix and Output. A pure function of the
// parameters, so a loaded file cannot be on it: at Own, as for a cabinet with
// no model, every point is kNoCurveDb, and the panel says so instead of
// drawing a line nobody computed.
//
// A shape is drawn from the magnitude its response is made of; the older six
// from their response itself (cab_voices.h); both with the cuts' own designs
// (cab_cuts.h) at the session's rate. Control threads: the older ones build
// their response to draw it.
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

#include "cab_cuts.h"
#include "cab_model.h"
#include "cab_voices.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/native/cab.h"
#include "sonora/native/response.h"

namespace sonora::native {

namespace {

// The response of one of the older six, at hz. False if it cannot be built.
bool voiced_magnitude_db(const cab::CabSetup& s, const float* hz, float* db, std::uint32_t n) noexcept {
    try {
        // As cab.cpp plays them: three microphones and three places.
        const std::vector<float> h = cab::cabinet_response(s.cabinet, s.mic < 3 ? s.mic : 0,
                                                           s.position < 3 ? s.position : 2);
        for (std::uint32_t i = 0; i < n; ++i) {
            const std::complex<double> step = std::polar(1.0, -2.0 * dsp::kPi * hz[i] / cab::kBuiltinRate);
            std::complex<double> turn = 1.0, sum = 0.0;
            for (const float tap : h) {
                sum += static_cast<double>(tap) * turn;
                turn *= step;
            }
            db[i] = static_cast<float>(20.0 * std::log10(std::max(std::abs(sum), 1e-10)));
        }
        return true;
    } catch (...) {
        return false;  // out of memory: no line rather than a wrong one
    }
}

// Adds the cuts that are in circuit, as cab_cuts.cpp takes them to be.
void add_cuts(double low_hz, double high_hz, double rate, const float* hz, float* db, std::uint32_t n) noexcept {
    const auto add = [&](dsp::Shape shape, double corner) {
        const dsp::BiquadCoeffs c = dsp::design_matched({shape, corner, 0.7071067811865476, 0.0}, rate);
        for (std::uint32_t i = 0; i < n; ++i) {
            const double at = std::min(static_cast<double>(hz[i]), 0.499 * rate);
            db[i] += static_cast<float>(20.0 * std::log10(std::max(std::abs(dsp::response(c, at, rate)), 1e-10)));
        }
    };
    if (low_hz > cab::CabCuts::kLowOffHz * 1.001) add(dsp::Shape::HighPass, low_hz);
    if (high_hz < cab::CabCuts::kHighOffHz * 0.999) add(dsp::Shape::LowPass, high_hz);
}

class CabResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Frequency; }

    void frequency(const ParamSnapshot& p, double sample_rate, const float* hz, float* db, std::uint32_t n,
                   int) const noexcept override {
        cab::CabSetup s;
        s.cabinet = choice(p, cab::kCabinet, 0.0f);
        s.speaker = choice(p, cab::kSpeaker, 0.0f);
        s.mic = choice(p, cab::kMic, 0.0f);
        s.position = choice(p, cab::kPosition, 1.0f);
        s.distance_cm = p.get(cab::kDistance, static_cast<float>(cabinets::kDefaultDistanceCm));
        bool drawn = false;
        if (s.cabinet >= cabinets::kFirstShape) drawn = cab::miked_magnitude_db(s, hz, db, n);
        else if (s.cabinet >= 1) drawn = voiced_magnitude_db(s, hz, db, n);
        if (!drawn) {
            for (std::uint32_t i = 0; i < n; ++i) db[i] = cab::kNoCurveDb;
            return;
        }
        add_cuts(p.get(cab::kLowCut, 20.0f), p.get(cab::kHighCut, 20000.0f), sample_rate > 0.0 ? sample_rate : 48000.0,
                 hz, db, n);
    }

private:
    static std::uint32_t choice(const ParamSnapshot& p, std::uint32_t index, float fallback) noexcept {
        const float v = p.get(index, fallback);
        return v > 0.0f ? static_cast<std::uint32_t>(v + 0.5f) : 0u;
    }
};

const CabResponse kModel;

}  // namespace

const ResponseModel* cab_response() noexcept { return &kModel; }

}  // namespace sonora::native
