// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip's built-in high-pass and low-pass (ADR-0371, protocol 123).
// The values are the model's TrackMix::filters, carried in SetMix like the
// fader: saved with the session, not an undo step (ADR-0009 §3). An
// interface sets them by applying a SetMix whose `filters` changed, clamped
// with clamp_track_filters(); the commands track.hpf.toggle and
// track.lpf.toggle (Interface domain) flip one in or out the same way.
// Both default out, which the engine plays bit for bit as no filter.
#pragma once

#include "sonora/model/model.h"
#include "sonora/model/track_filters.h"

namespace sonora::api {

using model::TrackFilter;
using model::TrackFilters;
using model::clamp_track_filters;

// `mix` with one filter flipped: what the toggle commands apply.
inline model::TrackMix with_filter_toggled(model::TrackMix mix, bool high_pass) {
    TrackFilter& f = high_pass ? mix.filters.hp : mix.filters.lp;
    f.enabled = !f.enabled;
    return mix;
}

// `mix` with `filters` clamped into range: what a knob drag applies.
inline model::TrackMix with_filters(model::TrackMix mix, const TrackFilters& filters) {
    mix.filters = clamp_track_filters(filters);
    return mix;
}

}  // namespace sonora::api
