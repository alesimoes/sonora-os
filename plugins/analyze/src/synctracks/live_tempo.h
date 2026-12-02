// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks on a live band with no click (ADR-0353 amendment, the owner's
// first real session, 2026-12-01). Reached only when the beat pass found no
// beat in the mix or in any top unit (its confidence under 0.3 everywhere),
// which is where v1 stopped with "no track has a beat to follow"; every run
// in which the beat pass finds a beat is untouched.
//
// Measured on that session (a live drummer near 107 bpm in a triplet feel,
// the kit on separate mics): the beat pass's confidence was 0.12 to 0.31;
// the units' own onsets were clean (kick 489, snare 482 strong onsets);
// each kit mic covers only 30 to 37 % of the beats (the kick takes some, the
// snare others) where 5.4 asks one unit for 50 %, and the on-beat scatter
// is 18 to 38 ms where 5.4 asks 15. So here:
//
// - the tempo comes from the percussive units' own strong onsets (every
//   unit's when none is percussive): a pulse train
//   (100 frames/s, each unit weighted to the same total), its comb
//   autocorrelation at 1, 2 and 4 beats under a log-Gaussian preference
//   centred on 120 bpm, sigma half an octave (the resonance of preferred
//   tempo, van Noorden and Moelants 1999; Moelants 2002), and beats by
//   dynamic programming (Ellis 2007, "Beat tracking by dynamic
//   programming", J. New Music Research 36(1)). Without the preference the
//   triplet feel's 3:2 relatives (80 and 160 bpm) scored higher;
// - the reference is the kit's backbone: every percussive unit (transient
//   share >= 0.6) whose strong onsets near a beat scatter at most 40 ms
//   (1.4826 MAD), together, when they cover half the beats. Their onsets,
//   merged, are the targets; each is marked reference and left as played.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "synctracks/matching.h"
#include "synctracks/song.h"

namespace sonora::analyze::synctracks {

constexpr double kLivePercShare = 0.6;   // drums 0.77..0.98, bass 0.47, guitars <= 0.15 (measured)
// Against beats tracked from a loose drummer the kit mics read 18 to 38 ms
// (measured, by train and mic); onsets at random within +-60 ms of a beat
// read 44.5. The percussive share, not this bound, keeps bass and guitars out.
constexpr double kLiveSpreadMs = 40.0;
constexpr double kLiveCover = 0.5;       // the backbone together: 0.75 of the beats with the kit playing

// A tempo source from the units' own onsets; false when fewer than four
// beats can be tracked (no unit with eight strong onsets).
bool live_tempo_source(const std::vector<UnitFeatures>& units, double rate, std::int64_t frames, TempoSource& out);

struct LiveReference {
    std::size_t reference = 0;             // the backbone unit with the most on-beat onsets per ms of scatter
    std::vector<std::size_t> backbone;     // every qualifying unit, `reference` among them
    double cover = 0.0;
};

// False with `error` when no percussive unit is steady enough or the
// backbone covers under half the beats.
bool live_reference(const std::vector<UnitFeatures>& units, const std::vector<double>& beats, double rate,
                    LiveReference& out, std::string& error);

// The backbone's own onsets merged in time order; within 15 ms of each
// other (one hit heard by two mics) the stronger stands.
std::vector<Target> backbone_targets(const std::vector<UnitFeatures>& units, const std::vector<std::size_t>& backbone,
                                     double rate);

// The kit's beat heads: per beat of the tracked line, the strongest of
// `merged` within 60 ms of it (none where the kit rests).
std::vector<Target> beat_heads(const std::vector<Target>& merged, const std::vector<double>& beats, double rate);

// On-beat scatter of one unit's strong own onsets against smoothed beats,
// in ms (infinity with fewer than eight near a beat); `near` receives how
// many lie within 60 ms of one.
double on_beat_spread_ms(const std::vector<Onset>& onsets, const std::vector<double>& beats, double rate,
                         std::size_t* near = nullptr);

}  // namespace sonora::analyze::synctracks
