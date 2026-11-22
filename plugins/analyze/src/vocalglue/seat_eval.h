// SPDX-License-Identifier: GPL-3.0-or-later
//
// One Seat candidate rendered (ADR-0312 §3): the vocal through its chain, the
// returns of its two sends, the bed with the cuts and the ducking, all through
// the real native processors of the plugin suite, offline, the way a host
// runs them (tonematch's NativeChainRenderer, generalised, not copied).
// What is rendered is what would be applied: the same steps the proposal
// lists, the same sends and cuts.
//
// A send is post-chain: the return is the vocal after its inserts, through the
// aux's one plugin (wet only), at the send's level. The ducking compressor is
// keyed by the vocal (the side-chain input), and sits on the bed. Renderers
// are kept between calls: a search renders hundreds of times and a stage is
// prepared again only when its configuration changes.
// Offline only; allocates.
#pragma once

#include <string>
#include <vector>

#include "chain_renderer.h"
#include "seat_space.h"

namespace sonora::analyze::vocalglue {

// The bed, split so the tracks that may take a cut can be cut one by one:
// bed = rest + the sum of `tracks`.
struct BedSet {
    std::vector<std::string> track_ids;      // busiest first, at most kMaxBedCuts
    std::vector<std::vector<float>> tracks;  // region length each
    std::vector<float> rest;                 // everything else, region length

    std::size_t size() const { return rest.size(); }
    // Frames [from, from + n) of every part.
    BedSet slice(std::size_t from, std::size_t n) const;
    std::vector<float> sum() const;
};

struct SeatRender {
    std::vector<float> vocal;        // through its chain
    std::vector<float> returns;      // the sends' sum, at their levels
    std::vector<float> bed;          // with the cuts and the ducking
    std::vector<float> bed_unducked; // with the cuts only; empty without ducking
    double rt60_s = -1.0;            // of the reverb aux, from its impulse response; < 0 unmeasured
};

class SeatEvaluator {
public:
    SeatEvaluator(const SeatSpace& space, double rate) : space_(space), rate_(rate) {}

    bool render(const SeatPoint& v, const std::vector<float>& vocal, const BedSet& bed, SeatRender& out,
                std::string& error);

private:
    bool through(tonematch::NativeChainRenderer& r, const std::vector<ProposalStep>& steps, std::vector<float>& x,
                 const std::vector<float>* key, std::string& error);
    bool send(tonematch::NativeChainRenderer& r, const ProposalStep& aux, const std::vector<float>& vocal,
              std::vector<float>& sum, std::string& error);
    bool reverb_rt60(const ProposalStep& aux, double& rt60, std::string& error);

    const SeatSpace& space_;
    double rate_;
    tonematch::NativeChainRenderer vocal_, reverb_, delay_, duck_, cut_[kMaxBedCuts];
};

}  // namespace sonora::analyze::vocalglue
