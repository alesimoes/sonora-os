// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Guitar Layer's test fixture (plan §7): a distorted guitar part with KNOWN
// notes, built at test time, nothing recorded or committed. Each string is a
// common/pluck string (bright and long for open notes, dark and short for
// palm mutes), detuned a few cents at random, through a 6 kHz cabinet-like
// low-pass and the native AS Saturator at 18 dB drive, hard curve. The part:
// single notes E2 to E5, power chords (root, fifth, octave) on the low
// strings, palm-muted chugs, and three-voice chords. Deterministic: the same
// rate and seed give the same samples.
#pragma once

#include <cstdint>
#include <vector>

#include "gl_audio.h"
#include "gl_detect.h"
#include "sonora/api/guitar_layer.h"

namespace sonora::analyze::guitar_layer::test {

enum class Kind { Single, Power, Poly };

struct TruthNote {
    std::int64_t start = 0, end = 0;   // frames
    std::vector<int> semitones;        // root first
    bool palm = false;
    Kind kind = Kind::Single;
};

struct Fixture {
    Mono audio;
    std::vector<TruthNote> truth;
};

// `rounds`: how many times the part plays (each round reseeds the detune and
// the bursts).
Fixture make_fixture(double rate, int rounds, std::uint64_t seed = 1);

// The truth as a reviewed document: every note sounding, exact pitches.
api::LayerAnalysis truth_document(const Fixture& f);

struct Score {
    int truth = 0, detected = 0, hit = 0;
    double recall() const { return truth ? double(hit) / truth : 1.0; }
    double precision() const { return detected ? double(hit) / detected : 1.0; }
};

struct Report {
    Score single, power, poly;
    int palm_right = 0, palm_judged = 0;
    std::vector<double> onset_error_ms;   // matched notes
    double median_onset_ms() const;
    double p95_onset_ms() const;
};

// A detected sounding note matches a truth note when its root has the same
// semitone and its start is within 30 ms. A detected note is charged to the
// category of the truth onset nearest it.
// Every detected note with what decided it, against the nearest truth note,
// and every truth onset nothing was detected at: a failing gate says which
// feature went wrong.
void print_notes(const std::vector<TruthNote>& truth, const DetectResult& r, double rate);

Report score(const std::vector<TruthNote>& truth, const std::vector<api::LayerNote>& detected, double rate);

}  // namespace sonora::analyze::guitar_layer::test
