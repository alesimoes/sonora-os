// SPDX-License-Identifier: GPL-3.0-or-later
//
// The curve AS Cab's panel draws (ADR-0417 section 5): the chosen cabinet's
// response with both cuts, without Mix and Output. A pure function of the
// parameters, so a loaded file cannot be on it: at Own, as for a cabinet with
// no model, every point is kNoCurveDb, and the panel says so instead of
// drawing a line nobody computed.
//
// Slice K1 completes it: the older six cabinets (cab_voices.cpp's own
// filters) and the cuts (cab_cuts.h).
#include "cab_model.h"
#include "sonora/native/cab.h"
#include "sonora/native/response.h"

namespace sonora::native {

namespace {

class CabResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Frequency; }

    void frequency(const ParamSnapshot& p, double, const float* hz, float* db, std::uint32_t n,
                   int) const noexcept override {
        cab::CabSetup s;
        s.cabinet = choice(p, cab::kCabinet, 0.0f);
        s.speaker = choice(p, cab::kSpeaker, 0.0f);
        s.mic = choice(p, cab::kMic, 0.0f);
        s.position = choice(p, cab::kPosition, 1.0f);
        s.distance_cm = p.get(cab::kDistance, static_cast<float>(cabinets::kDefaultDistanceCm));
        if (s.cabinet >= cabinets::kFirstShape && cab::miked_magnitude_db(s, hz, db, n)) return;
        for (std::uint32_t i = 0; i < n; ++i) db[i] = cab::kNoCurveDb;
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
