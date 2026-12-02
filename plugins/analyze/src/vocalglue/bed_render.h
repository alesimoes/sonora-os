// SPDX-License-Identifier: GPL-3.0-or-later
//
// The bed render (ADR-0312 §4, plan §1 panel A step 1): the vocal track and
// the sum of every other track over the analysed region, offline, from the
// session file and the audio files beside it. No tap on a running engine.
//
// What is rendered: each audio track's active playlist (regions with their
// clip gain, gain line and fades), the track's fader, mutes skipped, the
// channels folded to mono by their mean. What is not, said on the report's
// stderr and in the plan: pans, VCAs, automation, crossfades, and the
// inserts a track already holds (the pass hears the dry tracks), and a source
// at another rate than the session's (refused, not resampled).
//
// The bed is returned split for the search: the (at most three) tracks with
// the most energy in the vocal's presence band, which may take a cut, and
// the rest summed. Offline only; allocates.
#pragma once

#include <string>
#include <vector>

#include "seat_eval.h"
#include "sonora/analyze/vocal_glue.h"
#include "sonora/model/model.h"

namespace sonora::analyze::vocalglue {

class SessionBedRenderer final : public BedRenderer {
public:
    // The session file, or the folder holding one (a single non-backup
    // "*.sonora"). False, with `error`, when it does not open.
    bool load(const std::string& session, std::string& error);

    // A track by id (decimal) or by exact name; audio tracks only.
    bool find_track(const std::string& id_or_name, model::Id& id, std::string& error) const;
    std::string track_name(model::Id id) const;
    // Whether an aux bus exists by id (decimal) or exact name; its id.
    bool find_bus(const std::string& id_or_name, model::Id& id) const;
    const model::Snapshot& snapshot() const { return snapshot_; }
    double sample_rate() const { return double(snapshot_.settings.sample_rate); }

    // One track's mono render over [from_s, to_s) (to_s <= 0: to the end of its last region).
    // `pre_fader`: the regions as recorded, the track's fader left out (a
    // timing analysis must not depend on the mix: a duplicate parked at
    // -140 dB rendered as silence and read as "too few clear notes").
    bool render_track(model::Id track, double from_s, double to_s, std::vector<float>& out, std::string& error,
                      bool pre_fader = false) const;

    // The contract's seam: the vocal and the bed summed.
    bool render(const BedRenderRequest& request, MonoBuffer& vocal, MonoBuffer& bed, std::string& error) override;
    // The same with the bed split (BedSet) for the search's cuts.
    bool render_split(const BedRenderRequest& request, MonoBuffer& vocal, BedSet& bed, std::string& error) const;

    // What this render leaves out, one line each, for the operator.
    std::vector<std::string> left_out() const;

private:
    const model::TrackEdit* track_of(model::Id id) const;
    bool read_region(const model::Region& r, const model::TrackEdit& t, std::int64_t from, std::int64_t to,
                     std::vector<float>& out, std::string& error) const;

    model::Snapshot snapshot_;
    std::string folder_;
};

}  // namespace sonora::analyze::vocalglue
