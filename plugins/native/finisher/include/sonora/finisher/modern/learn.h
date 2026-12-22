// SPDX-License-Identifier: GPL-3.0-or-later
//
// Learn, the Modern engine's adapter (ADR-0356 section 13; plan
// finisher.role_rack A.1, C3 and S3). It reads a layer-1 measurement of the
// strip (a role profile report, reduced by plugins/analyze to LearnInput so
// this neutral module needs no report type) and answers with a small
// parameter set for the six `learn_*` bias slots of the Track Finisher:
// a bounded, broad tilt of the profile's target per tone band.
//
// Where it runs: a control or worker thread, never process(). The result is
// plain data; apply() writes it through a ParamPort, which in a host is the
// processor's lock-free set_param, so the audio thread only ever sees
// ordinary visible parameters (automation and undo read the same ones) and
// the caller groups the returned changes into one undo step.
//
// Limits, all from the plan: a bias is at most +-6 dB (the corrector's own
// range) and spread over a whole tone band, so no move is narrower than
// Q 1.5; Learn never adds a notch; a `recording` taste entry is re-measured
// and only suggested; a `generic` one is reported as applied (it always is).
// A band that the profile itself removes (>= half of it, in log frequency, under
// the hpf, over the lpf or in a cut band, or the profile's filters attenuate its
// centre by more than 12 dB) is treated as cut_here: never boosted.
// resolve() is a pure function of its inputs, and the bias is absolute (it
// replaces, never adds to, the slots), so running it twice gives the same
// parameters and the second apply() changes nothing.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/finisher/modern/profile_schema2.h"
#include "sonora/finisher/config.h"
#include "sonora/rt.h"

namespace sonora::finisher::modern {

inline constexpr std::size_t kLearnBands = 6;      // sub, bass, lowmid, mid, pres, air
inline constexpr double kLearnMaxDb = 6.0;         // bias limit, either way
inline constexpr double kLearnMaxQ = 1.5;          // no learned move is narrower
inline constexpr const char* kInsideProfileCut = "band inside profile cut";
inline constexpr double kLearnWindowOct = 1.0 / 6.0;  // "found" window of a taste entry

struct LearnTone {
    double lo_hz = 0.0;
    double hi_hz = 0.0;
    double delta_db = 0.0;   // what the band needs to reach the role's target
    bool cut_here = false;   // the raw band is empty: it may be cut, never boosted
};

struct LearnLevel {
    double hz = 0.0;
    double level_db = 0.0;
};

struct LearnInput {
    std::array<LearnTone, kLearnBands> tone{};
    double tolerance_db = 1.5;       // within it a band counts as at target
    std::vector<LearnLevel> spectrum;  // 1/6-octave levels, for re-measuring taste
};

// One entry of "what Learn moved": a broad bell-equivalent of a tone band.
struct LearnMove {
    std::size_t band = 0;
    double hz = 0.0;
    double gain_db = 0.0;
    double q = 0.0;
};

struct TasteVerdict {
    std::size_t index = 0;
    TasteOrigin origin = TasteOrigin::Generic;
    bool applied = false;     // generic: always on in the taste bank
    bool suggested = false;   // recording: offered to the user, never written by Learn
    bool found = false;       // recording: a resonance within 1/6 octave, half the depth
    double excess_db = 0.0;   // what the re-measure saw (signed, see learn.cpp)
};

struct LearnResult {
    std::array<float, kLearnBands> bias_db{};
    std::vector<LearnMove> moves;
    std::vector<TasteVerdict> taste;
    // A boost the measurement asked for was dropped because the band lies inside
    // the profile's own high-pass, low-pass or cut: it would fight the profile
    // and waste rail ("band inside profile cut").
    std::array<bool, kLearnBands> inside_profile_cut{};
    // Every band within tolerance: nothing to write, nothing to undo.
    bool at_target = true;
};

// Control thread. False with a reason on a non-finite or malformed input.
bool resolve(const ModernTonal& profile, const LearnInput& input, LearnResult& out, std::string& error);

// The 24 corrector band centres: the six biases interpolated in log
// frequency between the tone bands' geometric centres, held at the ends.
// Audio-thread safe (fixed size, no allocation).
void bias_to_bands(const std::array<float, kLearnBands>& bias_db,
                   const std::array<double, 24>& centres_hz, std::array<double, 24>& out_db) noexcept SONORA_RT;

// What apply() writes through: the processor's parameter path.
class ParamPort {
public:
    virtual ~ParamPort() = default;
    virtual float get(std::uint32_t index) const noexcept = 0;
    virtual bool set(std::uint32_t index, float value) noexcept = 0;
};

struct ParamChange {
    std::uint32_t index = 0;
    float before = 0.0f;
    float after = 0.0f;
};

// Refuses (false, reason, nothing written) on the Master, which has no
// slots, and on any instance whose engine is not Modern: Classic is frozen.
// `changes` lists only the values that moved, in index order: the caller's
// one undo step. An at-target result writes nothing.
bool apply(Variant variant, ParamPort& port, const LearnResult& result, std::vector<ParamChange>& changes,
           std::string& error);

}  // namespace sonora::finisher::modern
