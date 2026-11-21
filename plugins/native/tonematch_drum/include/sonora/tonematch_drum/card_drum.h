// SPDX-License-Identifier: GPL-3.0-or-later
//
// The card's `tonematch_drum` block (ADR-0325 §4), beside ADR-0323's
// `tonematch` block in a drum Timbre model's `<sha256>.card.json`:
//
//   "tonematch_drum": {
//     "class": "kick" | "snare",
//     "hits_used": 12,                       // clean hits averaged, >= 4
//     "separators": [{"id": "htdemucs", "licence": "unclear"},
//                    {"id": "hpss", "licence": "own"}],   // empty in capture
//     "voice_sha256": "...",                 // optional, the .voice.json
//     "blend": 0.0                           // 0..1; > 0 needs voice_sha256
//   }
//
// A drum isolation can chain two separators (drums stem, then piece), so the
// list replaces ADR-0323's single separator for this class; NC propagates
// from any of them to the `tonematch` block's licence_label.
// Control-thread code: allocates, never on an audio thread, never throws.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "sonora/json/json.h"
#include "sonora/tonematch/card_tonematch.h"
#include "sonora/tonematch_drum/drum_class.h"

namespace sonora::tonematch_drum {

// Fewer clean hits than this is "too few clean hits": no fit, exit 1.
constexpr int kMinCleanHits = 4;
constexpr int kDefaultCleanHits = 8;

struct Separator {
    std::string id;
    std::string licence;
};

struct DrumBlock {
    DrumClass cls = DrumClass::Kick;
    int hits_used = 0;
    std::vector<Separator> separators;
    std::string voice_sha256;
    float blend = 0.0f;
};

std::vector<std::string> read_drum_block(const json::Value& v, DrumBlock& out);
// Policy against its `tonematch` block: hits >= kMinCleanHits, blend range,
// blend needs a voice, separators only outside capture and required in mix,
// NC from any separator makes the label personal_non_commercial.
std::vector<std::string> validate_drum_block(const DrumBlock& d, const tonematch::TonematchBlock& t);
json::Value drum_block_value(const DrumBlock& d);
bool operator==(const DrumBlock& a, const DrumBlock& b);

}  // namespace sonora::tonematch_drum
