// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Combine to Stereo / Split to Mono (ADR-0279 sections 3 to 5): the planner
// turns two mono tracks into one stereo track, or back, as one Compound the
// engine applies as one undo step. It runs on the command thread; the audio
// thread only ever sees the swapped snapshot.

#include <string>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora::model {

// Why a combine or split changed nothing; the first cause found is the one
// the held notice names (ADR-0279 section 4).
enum class StereoRefusalCause {
    NotImplemented,
    NotTwoMonoAudio,     // combine: not two mono audio tracks, or no partner
    NotStereoAudio,      // split: not a 2-channel audio track
    UnpairedClip,        // a clip has no partner within kStereoFoldTolerance
    InactivePlaylist,    // a non-active playlist holds clips
    NoChannelLayout,     // an insert has no stereo (combine) or mono (split) layout
    ArmedOrFrozen,       // armed, recording or frozen
};

struct StereoRefusal {
    StereoRefusalCause cause = StereoRefusalCause::NotImplemented;
    std::string text;  // what the notice shows
};

// Either `refusal` is set and `compound` is empty, or `compound` holds the
// edit and `dropped` lists what of the other side could not be kept
// ("R fader -3.0 dB", "balance 0.40"), shown in a notice that does not refuse.
struct StereoPlan {
    bool refused = false;
    StereoRefusal refusal;
    Compound compound;
    std::vector<std::string> dropped;
};

class StereoPlanner {
public:
    virtual ~StereoPlanner() = default;
    virtual StereoPlan plan_combine(const Snapshot& session, Id left_track, Id right_track) const = 0;
    virtual StereoPlan plan_split(const Snapshot& session, Id stereo_track) const = 0;
};

// Refuses everything with NotImplemented: the contract's stand-in until the
// real planner lands, and a fake for the command handler's tests.
class FakeStereoPlanner final : public StereoPlanner {
public:
    StereoPlan plan_combine(const Snapshot& session, Id left_track, Id right_track) const override;
    StereoPlan plan_split(const Snapshot& session, Id stereo_track) const override;
};

}  // namespace sonora::model
