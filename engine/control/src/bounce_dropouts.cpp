// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/bounce_dropouts.h"

#include <algorithm>
#include <utility>

namespace sonora {

namespace {
const char* kind_name(api::BounceDropoutKind k) {
    switch (k) {
        case api::BounceDropoutKind::Disk: return "disk";
        case api::BounceDropoutKind::AudioDevice: return "audio device";
        case api::BounceDropoutKind::Plugin: return "plug-in";
        case api::BounceDropoutKind::Tap: return "tap";
        case api::BounceDropoutKind::LateCallback: return "late callback";
    }
    return "audio";
}
}  // namespace

BounceDropoutCollector::BounceDropoutCollector(BounceDropoutSources sources)
    : sources_(std::move(sources)) {}

void BounceDropoutCollector::begin() {
    xruns_seen_ = sources_.xruns ? sources_.xruns() : 0;
    plugin_seen_ = sources_.plugin_late ? sources_.plugin_late() : 0;
    ring_lost_seen_ = 0;
    count_ = 0;
    dropouts_.clear();
    dropouts_.reserve(api::kBounceMaxDropouts);
}

void BounceDropoutCollector::add(uint64_t frame, api::BounceDropoutKind kind, uint64_t times) {
    for (uint64_t i = 0; i < times; ++i) {
        if (count_ != UINT32_MAX) ++count_;
        // Kept in file order: a counter read late may name an earlier frame
        // than a mark the ring already gave.
        const api::BounceDropout d{frame, kind};
        const auto at = std::upper_bound(
            dropouts_.begin(), dropouts_.end(), frame,
            [](uint64_t f, const api::BounceDropout& x) { return f < x.frame; });
        if (dropouts_.size() < api::kBounceMaxDropouts) {
            dropouts_.insert(at, d);
        } else if (at != dropouts_.end()) {
            dropouts_.pop_back();
            dropouts_.insert(at, d);
        }
    }
}

void BounceDropoutCollector::sample(DropoutRing& ring, uint64_t reached) {
    DropoutRing::Mark m;
    while (ring.pop(m)) {
        const uint8_t k = m.kind <= api::kLastBounceDropoutKind ? m.kind : 0;
        add(m.frame, static_cast<api::BounceDropoutKind>(k), 1);
    }
    // A mark the full ring dropped has no position left but is counted.
    const uint64_t lost = ring.lost();
    if (lost > ring_lost_seen_) {
        const uint64_t n = lost - ring_lost_seen_;
        ring_lost_seen_ = lost;
        const uint64_t room = UINT32_MAX - count_;
        count_ += static_cast<uint32_t>(n < room ? n : room);
    }
    if (sources_.xruns) {
        const uint64_t now = sources_.xruns();
        if (now > xruns_seen_) add(reached, api::BounceDropoutKind::AudioDevice, now - xruns_seen_);
        xruns_seen_ = now;
    }
    if (sources_.plugin_late) {
        const uint64_t now = sources_.plugin_late();
        if (now > plugin_seen_) add(reached, api::BounceDropoutKind::Plugin, now - plugin_seen_);
        plugin_seen_ = now;
    }
}

std::string bounce_dropout_log_line(const std::string& relative_path, uint32_t count,
                                    const std::vector<api::BounceDropout>& dropouts) {
    std::string s = "sonora: bounce \"" + relative_path + "\" ended with " +
                    std::to_string(count) + " dropout(s)";
    for (std::size_t i = 0; i < dropouts.size(); ++i) {
        s += i == 0 ? ": " : ", ";
        s += std::to_string(dropouts[i].frame) + " " + kind_name(dropouts[i].kind);
    }
    if (count > dropouts.size()) s += ", ...";
    return s;
}

}  // namespace sonora
