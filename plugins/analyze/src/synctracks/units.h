// SPDX-License-Identifier: GPL-3.0-or-later
//
// What moves together (ADR-0353 Decision 1): an active group with the Edit
// attribute, and the two sides of a stereo pair (model::stereo_names_pair),
// are each one unit. A lone track is its own. Members of a unit get the
// same cuts and offsets, so drum mics and pairs keep their phase. MIDI
// and instrument tracks are not units.
#pragma once

#include <string>
#include <vector>

#include "bed_render.h"
#include "sonora/model/model.h"
#include "synctracks/sync_pipeline.h"

namespace sonora::analyze::synctracks {

// Units of the audio tracks of `s`, in track order. `only` empty means
// every audio track; otherwise only those ids, each pulling in its unit's
// other members.
std::vector<UnitSpec> session_units(const model::Snapshot& s, const std::vector<std::uint64_t>& only);

// The session's first tempo entry, which is the tempo the operator set.
double session_bpm(const model::Snapshot& s);
// False for the untouched default (no entry, or 120 bpm), which settles no octave.
bool session_bpm_set(const model::Snapshot& s);
int session_beats_per_bar(const model::Snapshot& s);

// Renders units from a loaded session through the Vocal Glue bed renderer:
// each member's active playlist with its gains and fades, one buffer per
// member (a track renders as one mono member), every unit over [0, frames).
class SessionUnitRenderer final : public UnitRenderer {
public:
    explicit SessionUnitRenderer(const vocalglue::SessionBedRenderer& bed);
    double rate() const override { return bed_.sample_rate(); }
    std::int64_t frames() const { return frames_; }
    bool render(const UnitSpec& unit, std::vector<std::vector<float>>& members, std::string& error) override;

private:
    const vocalglue::SessionBedRenderer& bed_;
    std::int64_t frames_ = 0;
};

}  // namespace sonora::analyze::synctracks
