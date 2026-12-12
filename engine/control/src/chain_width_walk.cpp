// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/chain_width_walk.h"

namespace sonora {

WidthWalk walk_chain_width(uint16_t track_channels, const std::vector<const model::Insert*>& active,
                           const std::function<WalkProbe(const model::Insert&, uint16_t)>& probe) {
    WidthWalk walk;
    uint16_t w = track_channels;
    for (const model::Insert* in : active) {
        WalkProbe p = probe(*in, w);
        if (p.state == WalkProbe::State::Pending) {
            walk.complete = false;
            break;
        }
        WalkStep step;
        step.insert = in->id;
        step.channels = w;
        if (p.state == WalkProbe::State::Missing) {
            step.outcome = WalkStep::Outcome::Missing;
            walk.steps.push_back(step);
            continue;
        }
        const api::WidthStep ws = api::width_step(track_channels, w, walk.widening != 0, p.shape);
        if (ws == api::WidthStep::Refuse && p.state == WalkProbe::State::Ok) {
            step.outcome = track_channels == 1 && walk.widening != 0 && api::shape_widens(p.shape)
                               ? WalkStep::Outcome::SecondWiden
                               : WalkStep::Outcome::Mismatch;
            walk.steps.push_back(step);
            continue;
        }
        if (ws == api::WidthStep::Widen) {
            const uint16_t run = api::widening_run_channels(p.shape);
            if (run != w) p = probe(*in, run);
            if (p.state == WalkProbe::State::Pending) {
                walk.complete = false;
                break;
            }
            step.channels = run;
        }
        if (p.state != WalkProbe::State::Ok) {
            step.outcome =
                p.state == WalkProbe::State::Missing ? WalkStep::Outcome::Missing : WalkStep::Outcome::Refused;
            step.reason = p.reason;
            walk.steps.push_back(step);
            continue;
        }
        if (ws == api::WidthStep::Widen) {
            walk.widening = in->id;
            w = 2;
        }
        walk.steps.push_back(step);
    }
    walk.out_channels = w;
    return walk;
}

std::string walk_refusal(const WalkStep& s, const std::string& what) {
    switch (s.outcome) {
        case WalkStep::Outcome::SecondWiden:
            return what + " would make this mono track stereo a second time; one insert per chain widens a "
                          "mono track";
        case WalkStep::Outcome::Mismatch:
            return what + " does not run on " + std::to_string(s.channels) +
                   (s.channels == 1 ? " channel" : " channels") + " where it sits in the chain";
        case WalkStep::Outcome::Refused: return what + " was refused: " + s.reason;
        case WalkStep::Outcome::Missing: return what + " is not installed";
        case WalkStep::Outcome::Run: break;
    }
    return {};
}

}  // namespace sonora
