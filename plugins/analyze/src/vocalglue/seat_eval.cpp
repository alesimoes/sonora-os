// SPDX-License-Identifier: GPL-3.0-or-later
#include "seat_eval.h"

#include <algorithm>
#include <cmath>

#include "sonora/analyze/reverb_measure.h"

namespace sonora::analyze::vocalglue {
namespace {

constexpr double kImpulseSeconds = 2.5;  // a decay of at most 1.2 s (T20 needs its first 0.5 s), its pre-delay and a floor to fit against

std::vector<float> slice_of(const std::vector<float>& x, std::size_t from, std::size_t n) {
    return std::vector<float>(x.begin() + static_cast<std::ptrdiff_t>(from), x.begin() + static_cast<std::ptrdiff_t>(from + n));
}

ProposalStep as_track_step(ProposalStep s) {
    s.target = StepTarget::Track;
    s.target_id.clear();
    s.send_db.reset();
    return s;
}

}  // namespace

BedSet BedSet::slice(std::size_t from, std::size_t n) const {
    BedSet out;
    out.track_ids = track_ids;
    for (const auto& t : tracks) out.tracks.push_back(slice_of(t, from, n));
    out.rest = slice_of(rest, from, n);
    return out;
}

std::vector<float> BedSet::sum() const {
    std::vector<float> s = rest;
    for (const auto& t : tracks)
        for (std::size_t i = 0; i < s.size(); ++i) s[i] += t[i];
    return s;
}

bool SeatEvaluator::through(tonematch::NativeChainRenderer& r, const std::vector<ProposalStep>& steps,
                            std::vector<float>& x, const std::vector<float>* key, std::string& error) {
    ChainProposal chain;
    chain.steps = steps;
    std::vector<std::vector<float>> ch(1);
    ch[0].swap(x);
    std::vector<std::vector<float>> kch;
    if (key) kch.push_back(*key);
    const bool ok = r.render_planar(chain, ch, rate_, error, nullptr, key ? &kch : nullptr);
    x.swap(ch[0]);
    return ok;
}

bool SeatEvaluator::send(tonematch::NativeChainRenderer& r, const ProposalStep& aux, const std::vector<float>& vocal,
                         std::vector<float>& sum, std::string& error) {
    std::vector<float> x = vocal;
    if (!through(r, {as_track_step(aux)}, x, nullptr, error)) return false;
    const float g = static_cast<float>(std::pow(10.0, aux.send_db.value_or(-60.0) / 20.0));
    if (sum.size() != x.size()) sum.assign(x.size(), 0.0f);
    for (std::size_t i = 0; i < x.size(); ++i) sum[i] += g * x[i];
    return true;
}

// The reverb's own decay, as the plan measures it: a unit impulse through the
// aux, Schroeder integration, a T20 fit (reverb_measure.h). Unmeasurable (the
// fit needs 25 dB above the floor) leaves the field unjudged.
bool SeatEvaluator::reverb_rt60(const ProposalStep& aux, double& rt60, std::string& error) {
    std::vector<float> ir(static_cast<std::size_t>(kImpulseSeconds * rate_), 0.0f);
    ir[0] = 1.0f;
    if (!through(reverb_, {as_track_step(aux)}, ir, nullptr, error)) return false;
    ReverbMeasurement m;
    std::string why;
    rt60 = measure_reverb(ir.data(), ir.size(), 1, rate_, m, why) ? m.rt60_s : -1.0;
    return true;
}

bool SeatEvaluator::render(const SeatPoint& v, const std::vector<float>& vocal, const BedSet& bed, SeatRender& out,
                           std::string& error) {
    out = SeatRender{};
    const ChainProposal chain = space_.chain(v);
    std::vector<ProposalStep> own;
    for (const auto& s : chain.steps)
        if (s.target == StepTarget::Track) own.push_back(s);
    out.vocal = vocal;
    if (!through(vocal_, own, out.vocal, nullptr, error)) return false;

    const ProposalStep rev = space_.reverb_step(v), dly = space_.delay_step(v);
    if (!send(reverb_, rev, out.vocal, out.returns, error) || !send(delay_, dly, out.vocal, out.returns, error) ||
        !reverb_rt60(rev, out.rt60_s, error))
        return false;

    // The bed: the tracks that take a cut through their `eq`, the rest as it is.
    out.bed = bed.rest;
    for (std::size_t i = 0; i < bed.tracks.size(); ++i) {
        std::vector<float> t = bed.tracks[i];
        if (i < space_.options().cut_tracks && v[std::size_t(kDimCutGain1) + i] <= -0.25 &&
            !through(cut_[i], {space_.cut_step(v, i)}, t, nullptr, error))
            return false;
        for (std::size_t k = 0; k < t.size(); ++k) out.bed[k] += t[k];
    }
    if (space_.options().ducking) {
        out.bed_unducked = out.bed;
        if (!through(duck_, {as_track_step(space_.duck_step(v))}, out.bed, &out.vocal, error)) return false;
    }
    return true;
}

}  // namespace sonora::analyze::vocalglue
