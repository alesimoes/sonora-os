// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/fake_guitar_layer.h"

#include <initializer_list>

namespace sonora::api::testing {

namespace {

LayerNote note(std::int64_t start_ms, std::int64_t end_ms, std::initializer_list<int> semitones,
               LayerArticulation art, double confidence) {
    LayerNote n;
    n.start = start_ms * 48;
    n.end = end_ms * 48;
    for (const int s : semitones) n.voices.push_back({layer_semitone_hz(s), s});
    n.articulation = art;
    n.confidence = confidence;
    return n;
}

}  // namespace

LayerAnalysis fake_layer_analysis() {
    LayerAnalysis a;
    a.source_name = "Gtr Bus";
    a.source_strip = 12;
    a.sample_rate = 48000.0;
    a.length = 96000;
    // E2, then E2-B2-E3 as a power chord, two palm-muted E2 chugs, G3 slightly
    // flat as detected, and a low-confidence E-G#-B chord.
    a.notes.push_back(note(0, 300, {-29}, LayerArticulation::Open, 0.92));
    a.notes.push_back(note(300, 700, {-29, -22, -17}, LayerArticulation::Open, 0.81));
    a.notes.push_back(note(700, 850, {-29}, LayerArticulation::PalmMute, 0.77));
    a.notes.push_back(note(850, 1000, {-29}, LayerArticulation::PalmMute, 0.74));
    LayerNote g = note(1000, 1400, {-14}, LayerArticulation::Open, 0.88);
    g.voices[0].hz *= 0.995;
    a.notes.push_back(g);
    a.notes.push_back(note(1400, 2000, {-17, -13, -10}, LayerArticulation::Open, kLayerPolyConfidenceCap));
    apply_layer_threshold(a);
    a.messages.push_back("1 chord of 3 or more voices muted: low confidence");
    return a;
}

LayerAnalysis fake_rendered_layer() {
    LayerAnalysis a = fake_layer_analysis();
    a.render.track_name = "Gtr Bus Layer";
    a.render.audio_file = "Audio Files/Gtr Bus Layer.wav";
    a.render.sidecar = "Audio Files/Gtr Bus Layer.guitarlayer.json";
    return a;
}

}  // namespace sonora::api::testing
