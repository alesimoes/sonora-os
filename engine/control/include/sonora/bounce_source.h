// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a Bounce Mix renders, the engine's half of ADR-0263: the words
// source= and each= of mix.bounce (api/bounce_source.h) mapped onto the
// solo-copy stems of mix.stems (stems.h). Pure functions of a snapshot; never
// the audio thread.
//
// Real time cannot honour a source: RealTimeBounce taps the live session and
// reads the snapshot only for the range and the file name, so the solo flags
// of a stem_snapshot() never reach what it records. The server refuses a
// sourced real-time bounce by name; Main stays the only real-time source.
#pragma once

#include <string>

#include "sonora/api/bounce.h"
#include "sonora/model/model.h"
#include "sonora/stems.h"

namespace sonora {

// True when `track` goes out on `output`: its own output is it, or its output
// is a bus whose output is it, and so on (a bus feeding a bus counts as
// "going out on" the second). Sends are not followed: a send is a copy of the
// track, not where it goes out.
bool feeds_output(const model::Snapshot& snapshot, const model::TrackEdit& track,
                  model::Id output);

// The stems `opts.source` and `opts.each` ask for. Main: no stems, true (the
// whole mix, no solo). Without each, exactly one stem holds every track the
// source names; with each, one stem per output or per track, in the order
// named. `plan.folder` is the folder of an each export. False, `error` naming
// the id, when an output is not the master or a bus, a track is not an audio
// track or is muted, or nothing unmuted goes out on an output.
bool bounce_source_plan(const model::Snapshot& snapshot, const api::BounceOptions& opts,
                        StemsPlan& out, std::string& error);

// The snapshot a single-file source renders: the one stem's solo copy, or
// `snapshot` itself for Main.
model::Snapshot bounce_source_snapshot(const model::Snapshot& snapshot, const StemsPlan& plan);

// tap=prefader (ADR-0315): `track` alone through its own inserts and nothing
// after them. Its solo copy, with the track's fader, pan, mute, volume, trim,
// mute and send lanes, sends and VCA membership gone and its output on the
// Master; every other strip's inserts, the buses' and the Master's removed,
// with the Master fader at 0 dB. Plugin lanes of its inserts stay: they are
// the chain. Whatever else the document holds is as it was.
model::Snapshot bounce_prefader_snapshot(const model::Snapshot& snapshot, model::Id track);

// before= (ADR-0389): the main mix as it enters `insert` of the Master:
// without that insert, the ones after it, their automation and the fader.
model::Snapshot bounce_before_snapshot(const model::Snapshot& snapshot, model::Id insert);

// What mix.bounce renders for `opts`: the pre-fader copy with tap=prefader,
// the Master cut short with before=, else bounce_source_snapshot(). `plan` is bounce_source_plan()'s.
model::Snapshot bounce_render_snapshot(const model::Snapshot& snapshot, const api::BounceOptions& opts,
                                       const StemsPlan& plan);

}  // namespace sonora
