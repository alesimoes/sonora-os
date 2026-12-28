// SPDX-License-Identifier: GPL-3.0-or-later
//
// One frame at a time: the signal goes in, the samples that play over it
// come out, and what was seen is left for the meters. Every decision is
// indexed by frame number, so the block size changes nothing.
//
// Timing (native/drumtrigger.h). Aligned: the dry track is late by L, and a
// hit whose anchor is at input frame a plays so that the sample's anchor
// falls at output frame a + L + offset, to a fraction of a sample. Live: no
// latency, the sample starts when the hit is detected.
#pragma once

#include <cstdint>
#include <vector>

#include "align_suggest.h"
#include "detector.h"
#include "history.h"
#include "kit_slot.h"
#include "leakage.h"
#include "sonora/dsp/drum_anchor.h"
#include "sonora/native/drumtrigger.h"
#include "voices.h"

namespace sonora::native::dt {

// The controls as they stand at this frame.
struct Controls {
    drumkit::Drum drum = drumkit::Drum::Kick;
    drumtrigger::KeyMode key_mode = drumtrigger::KeyMode::Off;
    float threshold = 0.063f;  // linear
    float reject = 50.0f;      // %
    float dynamics = 0.6f;     // 0..1
    float ref_db = -10.0f;
    float polarity = 1.0f;
    std::int64_t retrigger = 0;  // frames
    std::int64_t length = 0;     // frames
    double offset = 0.0;         // frames
};

struct HitReport {
    drumtrigger::HitKind kind = drumtrigger::HitKind::None;
    float level_db = -120.0f;
    std::uint32_t count = 0;
    float suggest_ms = 0.0f;
    float suggest_polarity = 0.0f;
    // Output frames around the last refused hit, for listen = Rejected.
    std::int64_t refused_from = -1, refused_to = -1;
};

class Trigger {
public:
    // Not real-time. `latency` 0 is Live.
    void prepare(double rate, std::uint32_t latency);
    void reset() noexcept SONORA_RT;

    // `in` is the track, `key` the key input (the track when none is
    // connected), both mono. Adds the playing samples to out[0] and out[1].
    void tick(float in, float key, const Controls& c, const PlayKit* kit, float out[2]) noexcept SONORA_RT;

    bool uses(const PlayKit* kit) const noexcept SONORA_RT {
        return voices_.uses(kit) || align_.uses(kit) || (hit_.active && hit_.kit == kit);
    }
    const HitReport& report() const noexcept { return report_; }

private:
    struct Pending {
        bool active = false;
        bool decided = false;
        bool anchored = false;
        bool accepted = false;
        std::int64_t fired = 0;
        std::int64_t decide = 0;  // the frame to accept or refuse it
        double anchor = 0.0;      // input frame
        const PlayKit* kit = nullptr;
        const PlaySample* sample = nullptr;
        double start = 0.0;  // where its frame 0 went
    };

    void open_hit(const Controls& c, const PlayKit* kit) noexcept SONORA_RT;
    void find_anchor(const Controls& c, const PlayKit* kit) noexcept SONORA_RT;
    void decide(const Controls& c, const PlayKit* kit) noexcept SONORA_RT;
    void suggest() noexcept SONORA_RT;
    bool leaks(const Controls& c, const PlayDrum& d) noexcept SONORA_RT;
    bool vetoed() const noexcept SONORA_RT;
    const PlaySample& choose(const PlayDrum& d, const Controls& c, float peak, double energy,
                             float& gain) noexcept SONORA_RT;
    float peak_of(const History& h, std::int64_t from, std::int64_t to) const noexcept SONORA_RT;
    void count(drumtrigger::HitKind kind, float level_db) noexcept SONORA_RT;

    double rate_ = 48000.0;
    std::int64_t latency_ = 0, n_ = 0;
    std::int64_t pre_ = 0, post_ = 0, live_wait_ = 0, veto_ = 0, shape_ = 0, recent_ = 0, last_decide_ = 0;
    drumkit::Drum drum_ = drumkit::Drum::Kick;

    Detector detector_;
    dsp::AnchorHighpass highpass_;
    BandSplit split_;
    History in_, key_, src_, high_, band_[kBands];
    std::vector<float> window_;  // the anchor's
    Pending hit_;
    Voices voices_;
    AlignSuggest align_;
    HitReport report_;
    std::uint32_t last_take_[drumkit::kMaxLayers] = {};
};

}  // namespace sonora::native::dt
