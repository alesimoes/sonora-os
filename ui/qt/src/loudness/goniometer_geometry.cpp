// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/goniometer_geometry.h"

#include <algorithm>
#include <cmath>

namespace sonora::ui {

namespace {
constexpr float kInvSqrt2 = 0.70710678118654752f;
}

GonioPoint GoniometerGeometry::rotate(ScopePair p) {
    return {(p.right - p.left) * kInvSqrt2, (p.left + p.right) * kInvSqrt2};
}

GoniometerGeometry::GoniometerGeometry() : dots_(kCapacity) {}

void GoniometerGeometry::add(const ScopePair* pairs, std::size_t count) {
    if (pairs == nullptr) return;
    if (count > kCapacity) {
        pairs += count - kCapacity;
        count = kCapacity;
    }
    for (std::size_t i = 0; i < count; ++i) {
        const GonioPoint p = rotate(pairs[i]);
        // A non-finite pair would put a NaN in the picture and in the scale.
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) continue;
        dots_[head_] = Dot{p.x, p.y, 1.0f};
        head_ = (head_ + 1) % kCapacity;
        size_ = std::min(size_ + 1, kCapacity);
        peak_ = std::max({peak_, std::fabs(p.x), std::fabs(p.y)});
    }
}

void GoniometerGeometry::advance(int dt_ms) {
    if (dt_ms <= 0) return;
    const float fade = std::exp(-static_cast<float>(dt_ms) / static_cast<float>(persistence_ms_));
    for (Dot& d : dots_) d.level *= fade;
    peak_ *= std::exp(-static_cast<float>(dt_ms) / static_cast<float>(kScaleReleaseMs));
}

void GoniometerGeometry::clear() {
    for (Dot& d : dots_) d.level = 0.0f;
    head_ = 0;
    size_ = 0;
    peak_ = 0.0f;
}

void GoniometerGeometry::setPersistenceMs(int ms) { persistence_ms_ = std::max(ms, 1); }

void GoniometerGeometry::setFixedScale(float gain) {
    fixed_scale_ = std::isfinite(gain) && gain > 0.0f ? gain : 1.0f;
}

float GoniometerGeometry::scale() const {
    if (!auto_scale_) return fixed_scale_;
    return kHeadroom / std::max(peak_, kPeakFloor);
}

void GoniometerGeometry::fill(std::vector<GonioDot>& out) const {
    out.clear();
    out.reserve(size_);
    const float gain = scale();
    // Oldest first: the ring's oldest dot sits at head_ once it is full.
    const std::size_t first = size_ == kCapacity ? head_ : 0;
    for (std::size_t i = 0; i < size_; ++i) {
        const Dot& d = dots_[(first + i) % kCapacity];
        if (d.level < kMinLevel) continue;
        out.push_back({std::clamp(d.x * gain, -1.0f, 1.0f), std::clamp(d.y * gain, -1.0f, 1.0f), d.level});
    }
}

std::size_t GoniometerGeometry::visibleCount() const {
    // Slots never written hold level 0, so the whole ring can be counted.
    return static_cast<std::size_t>(
        std::count_if(dots_.begin(), dots_.end(), [](const Dot& d) { return d.level >= kMinLevel; }));
}

}  // namespace sonora::ui
