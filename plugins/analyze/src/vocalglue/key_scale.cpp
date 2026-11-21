// SPDX-License-Identifier: GPL-3.0-or-later
#include "key_scale.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "key/classical_key_detector.h"
#include "key/key_profiles.h"
#include "note_segmenter.h"
#include "sonora/analyze/mix_analysis.h"

namespace sonora::analyze::vocalglue {

namespace {

// The seven pitch classes of a key as a bit set.
unsigned pitch_set(const KeyEstimate& k) {
    unsigned s = 0;
    for (int step : scale_steps(k.mode)) s |= 1u << ((k.tonic + step) % 12);
    return s;
}

KeyEstimate from_ranking(const key::KeyRanking& r) {
    KeyEstimate k;
    k.tonic = r.tonic;
    k.mode = r.minor ? ScaleMode::Minor : ScaleMode::Major;
    k.confidence = r.confidence;
    return k;
}

}  // namespace

KeyVote vote_from_notes(const NoteSegmentation& notes) {
    std::array<double, 12> chroma{};
    const double tuning = lead_tuning_semitones(notes);
    double total = 0.0;
    for (const VocalNote& n : notes.notes) {
        if (!n.voiced) continue;
        const int pc = ((static_cast<int>(std::floor(n.midi - tuning + 0.5)) % 12) + 12) % 12;
        const double w = double(n.end - n.start);
        chroma[static_cast<std::size_t>(pc)] += w;
        total += w;
    }
    KeyVote v;
    if (total <= 0.0) return v;
    v.key = from_ranking(key::rank_keys(chroma));
    v.valid = true;
    return v;
}

bool vote_from_mix(const MonoBuffer& mix, const std::atomic<bool>* cancel, KeyVote& out, std::string& error) {
    out = KeyVote{};
    if (mix.samples.empty()) return true;
    const std::vector<std::vector<float>> planar{mix.samples};
    MemorySource source(planar, mix.sample_rate);
    RunOptions run;
    run.cancel = cancel;
    ClassicalKeyDetector detector;
    KeyResult r;
    std::string why;
    if (!detector.detect(source, run, r, why)) {
        if (why == "cancelled") {
            error = why;
            return false;
        }
        return true;  // silent or too short to hear a key: no vote, not a failure
    }
    out.key.tonic = r.tonic;
    out.key.mode = r.mode == KeyMode::minor ? ScaleMode::Minor : ScaleMode::Major;
    out.key.confidence = r.confidence;
    out.valid = true;
    return true;
}

bool same_pitch_set(const KeyEstimate& a, const KeyEstimate& b) { return pitch_set(a) == pitch_set(b); }

bool combine_votes(const KeyVote& mix, const KeyVote& singer, KeyEstimate& out, std::string& error) {
    if (!mix.valid && !singer.valid) {
        error = "harmony: no key could be heard in the mix or in the vocal";
        return false;
    }
    if (!singer.valid) {
        out = mix.key;
        return true;
    }
    if (!mix.valid) {
        out = singer.key;
        return true;
    }
    if (same_pitch_set(mix.key, singer.key)) {
        out = mix.key;
        out.confidence = 1.0 - (1.0 - mix.key.confidence) * (1.0 - singer.key.confidence);
        return true;
    }
    const bool mix_wins = mix.key.confidence >= singer.key.confidence;
    out = mix_wins ? mix.key : singer.key;
    out.confidence = 0.5 * std::fabs(mix.key.confidence - singer.key.confidence);
    return true;
}

}  // namespace sonora::analyze::vocalglue
