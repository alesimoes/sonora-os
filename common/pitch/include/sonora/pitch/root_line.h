// SPDX-License-Identifier: GPL-3.0-or-later
//
// The roots a guitar plays, over a whole take (ADR-0413 section 3): from its
// clean (DI) signal, a line of notes that never overlap, for what must follow
// the fundamental of the moment. Chords give their lowest note.
//
// Not a voiced/unvoiced tracker. Whether something sounds is read from the
// level, so a chord or a palm mute, which no periodicity test calls voiced, has
// a note too; the harmonics only say which one, and a Viterbi path over each
// sounding stretch keeps it steady. Offline: allocates.
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace sonora::pitch {

struct RootNote {
    int64_t start = 0, end = 0;  // samples, [start, end)
    double hz = 0.0;             // as played, not rounded to a semitone
    double confidence = 0.0;     // 0..1: how well one harmonic series explains it
};

struct RootLineConfig {
    // D1 to G4: every fundamental of a guitar's low end, drop tunings and a
    // seven-string included.
    double min_hz = 36.0;
    double max_hz = 400.0;
    // Under the take's loud level (its 95th percentile): where a note starts
    // and where it is over.
    double open_db = -36.0;
    double close_db = -46.0;
    double floor_db = -70.0;     // dBFS: never a note under this
    // Repeats of one root closer than this are one note.
    double join_ms = 250.0;
    // A hole between two different roots shorter than this goes to the first.
    double bridge_ms = 120.0;
    double shortest_ms = 50.0;
};

struct RootLineControl {
    const std::atomic<bool>* cancel = nullptr;
    std::atomic<int>* percent = nullptr;  // 0..100
};

// False with `why` set for a rate it cannot use, or when cancelled ("" then).
// A silent or toneless take is an empty line and true.
bool find_root_line(const std::vector<float>& mono, uint32_t rate, const RootLineConfig& config,
                    std::vector<RootNote>& out, std::string& why, const RootLineControl& control = {});

}  // namespace sonora::pitch
