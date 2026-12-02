// SPDX-License-Identifier: GPL-3.0-or-later
//
// The goniometer's figure, with no drawing in it (ADR-0354): each (L, R) pair
// is turned 45 degrees so that the mid (L = R) runs up the vertical and the
// side (L = -R) along the horizontal,
//     x = (R - L) / sqrt 2     y = (L + R) / sqrt 2
// which is how every engineer reads it: a mono signal is a vertical line, a
// left-only one a line leaning to the left, an out-of-phase one a horizontal
// line, and uncorrelated material a cloud.
//
// Persistence is a ring of dots whose brightness decays with the time passed
// (told by the caller, so the decay is the same at any frame rate and a test
// needs no clock). The scale follows the loudest dot of the last seconds, so
// a quiet source fills the screen and a loud one does not leave it.
#pragma once

#include <cstddef>
#include <vector>

#include "loudness/monitor_types.h"

namespace sonora::ui {

struct GonioPoint {
    float x = 0.0f;
    float y = 0.0f;
};

// A dot ready to draw: x and y in -1..1 with y up, brightness 0..1.
struct GonioDot {
    float x = 0.0f;
    float y = 0.0f;
    float level = 0.0f;
};

class GoniometerGeometry {
public:
    static constexpr std::size_t kCapacity = 6144;
    static constexpr float kMinLevel = 0.02f;     // below this a dot is gone
    static constexpr int kDefaultPersistenceMs = 250;   // time constant of the decay
    static constexpr int kScaleReleaseMs = 3000;        // how slowly the scale grows back
    static constexpr float kHeadroom = 0.95f;           // the loudest dot lands here
    static constexpr float kPeakFloor = 0.02f;          // no more than 50 times gain

    // The rotation, pure.
    static GonioPoint rotate(ScopePair p);

    GoniometerGeometry();

    // New pairs, oldest first, each at full brightness. A frame bigger than
    // the ring keeps its newest dots.
    void add(const ScopePair* pairs, std::size_t count);
    // Time has passed: the dots fade, the auto scale relaxes.
    void advance(int dt_ms);
    // The source changed: nothing of the old picture may stay.
    void clear();

    void setPersistenceMs(int ms);
    int persistenceMs() const { return persistence_ms_; }
    void setAutoScale(bool on) { auto_scale_ = on; }
    bool autoScale() const { return auto_scale_; }
    // The gain used while auto scale is off.
    void setFixedScale(float gain);
    // The gain now applied to the dots.
    float scale() const;

    // The dots still bright enough to see, scaled, oldest first.
    void fill(std::vector<GonioDot>& out) const;
    std::size_t visibleCount() const;

private:
    struct Dot {
        float x = 0.0f;
        float y = 0.0f;
        float level = 0.0f;
    };

    std::vector<Dot> dots_;
    std::size_t head_ = 0;   // where the next dot goes
    std::size_t size_ = 0;
    int persistence_ms_ = kDefaultPersistenceMs;
    bool auto_scale_ = true;
    float fixed_scale_ = 1.0f;
    float peak_ = 0.0f;   // the loudest |x| or |y| of the last seconds, unscaled
};

}  // namespace sonora::ui
