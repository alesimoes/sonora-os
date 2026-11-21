// SPDX-License-Identifier: GPL-3.0-or-later
//
// The signal list of the training-data generator (ADR-0321 §2, plan
// ai.neural_models S2b): a fixed, seeded set of test signals made here from
// arithmetic alone (sweeps, noise, level ramps, sines, a plucked-string
// model). No third-party audio and nothing recorded, so the data's
// provenance on a model card is "generated" with licence "own".
//
// Every signal is a pure function of its spec and the rate: the same spec
// gives the same samples, run after run. (Across compilers a last bit may
// differ; the card records the sha256 of the files the reference build
// rendered.)
//
// Neutral module (ADR-0008 §1): standard C++17, no platform header.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sonora::json {
class Value;
}

namespace sonora::neural_render {

// One entry of a set. Fields a kind does not read are ignored.
//   sweep       exponential sine sweep f1 -> f2 (Farina, AES 108, 2000)
//   noise       pink noise (Kellet's filter), `seconds` long, its level a
//               random walk of 4 s steps in [dbfs_min, dbfs_max]
//   level_ramp  a sine at f1 whose level ramps dbfs -> dbfs_to
//   sine        a sine at f1 at dbfs
//   pluck       `notes` plucked strings (Karplus-Strong, Jaffe-Smith
//               tuning allpass), random pitch in [midi_min, midi_max] and
//               peak level in [dbfs_min, dbfs_max], `seconds` per note
struct SignalSpec {
    std::string kind;
    double seconds = 1.0;
    double f1 = 1000.0;
    double f2 = 20000.0;
    double dbfs = -12.0;
    double dbfs_to = -12.0;
    double dbfs_min = -30.0;
    double dbfs_max = -3.0;
    int midi_min = 40;
    int midi_max = 76;
    int notes = 1;
    int count = 1;  // the entry repeats `count` times, seed + i
    std::uint32_t seed = 1;
};

struct SetSpec {
    std::string name;
    std::vector<SignalSpec> signals;
};

// Fails with one sentence naming the field. `v` is one object of a set's
// "signals" array.
bool parse_signal(const json::Value& v, SignalSpec* out, std::string* error);

// One signal, mono, as the spec says (count is not applied here).
std::vector<float> synthesize(const SignalSpec& spec, double rate);

// The whole set: each signal (repeated by its count), `gap_seconds` of
// silence before the first, between them and after the last.
std::vector<float> build_set(const SetSpec& set, double rate, double gap_seconds);

}  // namespace sonora::neural_render
