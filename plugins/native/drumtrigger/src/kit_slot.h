// SPDX-License-Identifier: GPL-3.0-or-later
//
// A kit made ready for the audio thread, and its hand-over. Everything that
// allocates (resampling to the session rate and the tune, the shapes the
// leakage test compares with) happens on the control thread; the audio
// thread only takes a pointer.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include "leakage.h"
#include "sonora/drumkit/kit.h"
#include "sonora/rt.h"

namespace sonora::native::dt {

struct PlaySample {
    std::vector<float> ch[2];    // planar; both filled (a mono sample twice)
    std::vector<float> mono;     // for the align suggestion and the shape
    std::size_t frames = 0;
    double anchor = 0.0;         // frames at the session rate
    float level_db = 0.0f;       // its own peak
    float gain_db = 0.0f;
    std::uint32_t layer = 0;
    std::uint32_t round_robin = 0;
    SampleShape shape;
};

struct PlayDrum {
    std::vector<PlaySample> samples;  // ordered by layer, then round robin
    std::uint32_t layers = 0;
    std::uint32_t first[drumkit::kMaxLayers] = {};  // index of each layer's first
    std::uint32_t count[drumkit::kMaxLayers] = {};
    float level_db[drumkit::kMaxLayers] = {};
    float top_db = 0.0f;
    double max_anchor = 0.0;

    bool empty() const noexcept { return samples.empty(); }
};

struct PlayKit {
    PlayDrum drum[drumkit::kDrumCount];  // by drumkit::drum_index()
    // Set by the audio thread when it will never read this kit again.
    std::atomic<bool> released{false};
};

// Not real-time. `tune` in semitones. An empty kit gives an empty PlayKit.
std::unique_ptr<PlayKit> make_play_kit(const drumkit::DrumKit& kit, double rate, double tune);

class KitSlot {
public:
    // Control threads, one at a time (the owner's mutex).
    void publish(std::unique_ptr<PlayKit> kit);
    // Control threads, only while process() is not running (prepare).
    void install(std::unique_ptr<PlayKit> kit);

    // Audio thread, once a block. `old_in_use` says whether anything still
    // reads the kit that was replaced last; a newer one waits until not.
    const PlayKit* current() const noexcept SONORA_RT { return current_; }
    const PlayKit* draining() const noexcept SONORA_RT { return draining_; }
    void update(bool old_in_use) noexcept SONORA_RT {
        if (draining_ != nullptr) {
            if (old_in_use) return;
            draining_->released.store(true, std::memory_order_release);
            draining_ = nullptr;
        }
        PlayKit* next = pending_.exchange(nullptr, std::memory_order_acquire);
        if (next != nullptr) {
            draining_ = current_;
            current_ = next;
        }
    }

private:
    void collect();

    std::vector<std::unique_ptr<PlayKit>> owned_;  // control side
    std::atomic<PlayKit*> pending_{nullptr};
    PlayKit* current_ = nullptr;   // audio side
    PlayKit* draining_ = nullptr;  // audio side
};

}  // namespace sonora::native::dt
