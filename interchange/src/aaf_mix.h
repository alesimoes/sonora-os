// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The mix half of the AAF mapper: envelopes, curves, fader and pan. Pure, so
// the mapping is tested on hand-built values without a file.

#include <memory>
#include <string>
#include <vector>

#include "sonora/interchange/aaf_document.h"
#include "sonora/interchange/interchange.h"
#include "sonora/model/model.h"

namespace sonora::interchange::aaf_detail {

// A linear multiplier as dB inside the model's gain range; `clamped` is set
// when the range cut it (silence, or more than the model can hold).
float amplitude_to_db(double amplitude, bool& clamped);
float clamp_db(double db, bool& clamped);
// AAF's pan is 0 left, 1 right; the model's is -1 to +1.
float pan_from_aaf(double v);

// Fades and crossfades: linear and power map across, a spline to the
// S-curve; log and step have no counterpart and become linear, said in
// `report`.
model::FadeShape fade_shape(AafCurve c, bool crossfade, const std::string& what,
                            ConversionReport& report);

// A clip's gain envelope as gain-line points at source frames
// [source_start, source_start + length). Points that round onto one frame,
// and points past kMaxGainPoints, are thinned and said in `report`. Empty
// when fewer than two points are usable.
std::vector<model::GainPoint> clip_gain_line(const AafEnvelope& env, model::Frames source_start,
                                             model::Frames length, const std::string& what,
                                             ConversionReport& report);

enum class Lane { Volume, Pan };
// A track's fader or pan envelope as an automation lane over
// [0, track_frames), or null when it has fewer than two usable points.
std::shared_ptr<const model::AutomationLane> strip_lane(Lane which, const AafEnvelope& env,
                                                        model::Frames track_frames,
                                                        const std::string& what,
                                                        ConversionReport& report);

// The slot's fader, pan, mute and solo onto the track's mix and, when they
// were automated, its lanes. `track_frames` is the track's length, which an
// envelope's 0..1 time runs over.
void apply_strip(const AafSlot& slot, model::Frames track_frames, const std::string& label,
                 model::TrackMix& mix, model::TrackEdit& track, ConversionReport& report);

}  // namespace sonora::interchange::aaf_detail
