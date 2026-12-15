// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Guitar Layer's note detection (ADR-0381 §1.2): onsets, then per note the
// voicing (gl_pitch), the pYIN contour of common/pitch on the signal low-
// passed under 1.5 kHz for a single note's exact pitch, the end and the palm
// mute (gl_articulation), and a confidence: the product of the salience
// margin, the pitch's stability over the note and the onset's strength.
// A note under the threshold is kept, muted; a stretch with no pitch above
// the spectrum's own level gives no note. Nothing is invented.
// Offline; allocates; never on an audio thread.
#pragma once

#include <atomic>
#include <string>
#include <vector>

#include "gl_audio.h"
#include "sonora/api/guitar_layer.h"

namespace sonora::analyze::guitar_layer {

struct DetectOptions {
    double confidence_threshold = api::kDefaultLayerConfidenceThreshold;
    const std::atomic<bool>* cancel = nullptr;
    bool use_pyin = true;
};

// What decided each note, for the quality gate's report: notes[i]'s are
// features[i].
struct NoteFeatures {
    double drop_db = 0.0;      // level drop over the first 80 ms, scaled to it
    double high_db = -200.0;   // share above 2 kHz in the first 80 ms
    double margin = 0.0, stability = 0.0, strength = 0.0;
    bool power_chord = false;
    int peeled = 0;
};

struct DetectResult {
    std::vector<api::LayerNote> notes;
    std::vector<NoteFeatures> features;
    std::vector<std::string> messages;
};

// False with `error` on a failure; `cancelled` set (and true returned false)
// when the cancel flag was raised.
bool detect_notes(const Mono& in, const DetectOptions& o, DetectResult& out, bool& cancelled, std::string& error);

}  // namespace sonora::analyze::guitar_layer
