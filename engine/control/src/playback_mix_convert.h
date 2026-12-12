// SPDX-License-Identifier: GPL-3.0-or-later
//
// The model-to-engine conversions the playback controller's mix code shares
// between its translation units. Internal to engine/control.
#pragma once

#include <algorithm>
#include <cmath>

#include "sonora/dsp/track_filter_bank.h"
#include "sonora/model/operations.h"
#include "sonora/plan_builder.h"
#include "sonora/session.h"

namespace sonora::playback_mix {

inline Track::Monitor monitor_of(model::MonitorMode m) {
    switch (m) {
        case model::MonitorMode::Input:
            return Track::Monitor::Input;
        case model::MonitorMode::Off:
            return Track::Monitor::Off;
        case model::MonitorMode::Auto:
            break;
    }
    return Track::Monitor::Auto;
}

// The same seven modes in the same order (ADR-0027 §1, §8).
inline Track::Automation automation_of(model::AutomationMode m) {
    static_assert(static_cast<int>(model::AutomationMode::WriteTrim) ==
                      static_cast<int>(Track::Automation::WriteTrim),
                  "the model's automation modes and the engine's differ");
    return static_cast<Track::Automation>(static_cast<uint8_t>(m));
}

inline float pan_of(float pan) {
    if (std::isnan(pan)) return 0.0f;
    return std::clamp(pan, -1.0f, 1.0f);
}

inline float vca_factor(const model::Snapshot& snapshot, model::Id track) {
    float db = 0.0f;
    for (const model::Vca& v : snapshot.edit->vcas) {
        if (std::find(v.members.begin(), v.members.end(), track) == v.members.end()) continue;
        const model::VcaMix* m = snapshot.mix.find_vca(v.id);
        if (m == nullptr) continue;
        // A muted VCA mutes what it holds; its dB add otherwise (ADR-0048 §3).
        if (m->mute) return 0.0f;
        db += m->gain_db;
    }
    return gain_of_db(db);
}

// The strip filters as the audio thread reads them (ADR-0371): one word.
inline uint64_t filters_word(const model::TrackFilters& f) {
    dsp::TrackFilterParams p;
    p.hp_on = f.hp.enabled;
    p.hp_steep = f.hp.slope_db == model::kFilterSlopeSteep;
    p.hp_hz = f.hp.freq_hz;
    p.lp_on = f.lp.enabled;
    p.lp_steep = f.lp.slope_db == model::kFilterSlopeSteep;
    p.lp_hz = f.lp.freq_hz;
    return dsp::pack_track_filters(p);
}

}  // namespace sonora::playback_mix
