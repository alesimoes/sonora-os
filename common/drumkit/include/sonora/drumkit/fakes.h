// SPDX-License-Identifier: GPL-3.0-or-later
//
// A synthetic kit and hit document, so the plugin, the window and the tests
// can be written without the extractor and without anybody's recording.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "sonora/drumkit/hit_doc.h"
#include "sonora/drumkit/kit.h"

namespace sonora::drumkit {

// The body's pitch; the snare is noise.
inline double fake_body_hz(Drum drum) {
    switch (drum) {
        case Drum::HighTom: return 180.0;
        case Drum::MidTom: return 130.0;
        case Drum::FloorTom: return 85.0;
        default: return 55.0;
    }
}

// A click and a decaying body (kick, toms) or decaying noise (snare); the anchor is
// a round number near the click, not a measured one.
inline Sample fake_sample(Drum drum, std::uint32_t layer = 0, std::uint32_t round_robin = 0,
                          std::uint32_t channels = 1, std::size_t frames = 9600) {
    Sample s;
    s.drum = drum;
    s.layer = layer;
    s.round_robin = round_robin;
    s.anchor_frame = 24.0f;
    const double level = 0.25 * (layer + 1) / 1.25;
    s.audio.resize(frames * channels);
    std::uint32_t noise = 0x9E3779B9u ^ (round_robin * 2654435761u + layer + 1u);
    double peak = 0.0;
    for (std::size_t i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / kKitRate;
        noise = noise * 1664525u + 1013904223u;
        const double n = static_cast<double>(noise >> 8) / 8388608.0 - 1.0;
        const double attack = std::min(1.0, static_cast<double>(i) / 24.0);
        const double body = drum == Drum::Snare
                                ? 0.6 * n * std::exp(-t / 0.04)
                                : std::sin(6.283185307179586 * fake_body_hz(drum) * t) * std::exp(-t / 0.05);
        const double click = 0.5 * std::sin(6.283185307179586 * 2000.0 * t) * std::exp(-t / 0.001);
        const float v = static_cast<float>(level * attack * (body + click));
        peak = std::max(peak, std::fabs(static_cast<double>(v)));
        for (std::uint32_t c = 0; c < channels; ++c) s.audio[i * channels + c] = v;
    }
    s.level_db = static_cast<float>(20.0 * std::log10(peak));
    return s;
}

// One hit per drum: the normal kit.
inline DrumKit fake_kit(std::uint32_t channels = 1) {
    DrumKit k;
    k.name = "Test kit";
    k.source_note = "Synthetic";
    k.channels = channels;
    k.samples = {fake_sample(Drum::Kick, 0, 0, channels), fake_sample(Drum::Snare, 0, 0, channels)};
    return k;
}

// One hit of every drum.
inline DrumKit fake_full_kit() {
    DrumKit k = fake_kit();
    k.name = "Test kit, full";
    k.samples.clear();
    for (const Drum d : kAllDrums) k.samples.push_back(fake_sample(d));
    return k;
}

// Kick in two layers, snare in three round robins.
inline DrumKit fake_layered_kit() {
    DrumKit k = fake_kit();
    k.name = "Test kit, layered";
    k.samples = {fake_sample(Drum::Kick, 0), fake_sample(Drum::Kick, 1), fake_sample(Drum::Snare, 0, 0),
                 fake_sample(Drum::Snare, 0, 1), fake_sample(Drum::Snare, 0, 2)};
    return k;
}

inline Hit fake_hit(std::uint32_t id, Drum drum, float score, HitState state) {
    Hit h;
    h.id = id;
    h.drum = drum;
    h.onset_frame = static_cast<std::int64_t>(id) * 24000;
    h.clean_frames = 14880;
    h.score = score;
    h.verdict = score >= 75.0f ? Verdict::Good : score >= 50.0f ? Verdict::Usable : Verdict::Poor;
    h.measures = {310.0f, -48.0f, -30.0f, -36.0f, 0, 0.9f};
    if (h.verdict == Verdict::Usable) h.reasons = {{ReasonCode::OtherInstruments, -9.0f}};
    if (h.verdict == Verdict::Poor) h.reasons = {{ReasonCode::NextHit, 68.0f}, {ReasonCode::CymbalTail, -8.0f}};
    h.peak_db = -6.0f;
    h.state = state;
    return h;
}

// Good, usable and poor hits of both drums, a kick composite, and the
// default choice: one hit each.
inline HitDoc fake_hit_doc() {
    HitDoc d;
    d.source = {"/tmp/test-song.wav", SourceKind::Drums, 48000, 0, 48000 * 60};
    d.hits = {fake_hit(1, Drum::Kick, 91.0f, HitState::Suggested), fake_hit(2, Drum::Snare, 78.0f, HitState::Suggested),
              fake_hit(3, Drum::Kick, 84.0f, HitState::Suggested), fake_hit(4, Drum::Snare, 62.0f, HitState::None),
              fake_hit(5, Drum::Kick, 31.0f, HitState::Rejected)};
    d.composites = {{Drum::Kick, {1, 3}}};
    d.kick = default_choice(d, Drum::Kick);
    d.snare = default_choice(d, Drum::Snare);
    return d;
}

}  // namespace sonora::drumkit
