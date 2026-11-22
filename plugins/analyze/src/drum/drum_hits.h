// SPDX-License-Identifier: GPL-3.0-or-later
//
// Hit detection and selection (ADR-0325 §1): the real HitExtractor. Onsets
// from the level rise of the band-limited signal, each classified by where
// its first 50 ms put the energy (kick / snare / hat / crash / bass note),
// a hit is clean when nothing else sounds in its window, and the N cleanest
// are the ones measured (default 8, at least 4). Offline only; allocates.
#pragma once

#include <cstddef>
#include <vector>

#include "sonora/analyze/hit_features.h"

namespace sonora::analyze::drum {

enum class OnsetKind { Kick, Snare, Hat, Crash, Bass, Other };

struct Onset {
    std::size_t sample = 0;
    OnsetKind kind = OnsetKind::Other;
    float peak_db = 0.0f;
};

// Every onset of a 48 kHz mono signal, classified, in time order.
std::vector<Onset> detect_onsets(const std::vector<float>& x);

// The "auto" case detector (plan §1.3 step 2): a mix when at least three in
// ten onsets are not the class itself (hats, crashes, bass notes, the other
// drum). A close-mic kick or snare track is nearly all its own hits.
bool looks_like_mix(const std::vector<float>& x, InstrumentClass cls);

// `mix`: the audio is a (percussive-stem of a) mix, so only hits of the
// class itself are kept. Otherwise it is the instrument's own track: every
// onset that is not a cymbal counts, and a track whose hits mostly sound
// like the other class is refused ("class mismatch").
class ClassHitExtractor final : public HitExtractor {
public:
    ClassHitExtractor(bool mix, int wanted = kDefaultCleanHits) : mix_(mix), wanted_(wanted) {}
    bool extract(const float* mono, std::size_t frames, double region_start_s, InstrumentClass cls, HitMap& out,
                 std::string& error) override;

private:
    bool mix_;
    int wanted_;
};

// The used hits of `m` as sample indices into a signal that starts at
// `region_start_s` of the file.
std::vector<std::size_t> used_onset_samples(const HitMap& m, double region_start_s);

}  // namespace sonora::analyze::drum
