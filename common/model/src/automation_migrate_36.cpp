// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/automation_migrate_36.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace sonora::model {

namespace {

double lerp(const AutomationPoint& a, const AutomationPoint& b, Frames t) {
    const double x = static_cast<double>(t - a.at) / static_cast<double>(b.at - a.at);
    return static_cast<double>(a.value) +
           x * (static_cast<double>(b.value) - static_cast<double>(a.value));
}

// The lane's value just before t and from t on, as the engine plays it
// (held at the ends, linear between points, a step's second from its frame):
// the two differ only at a step.
double value_before(const std::vector<AutomationPoint>& p, Frames t) {
    if (t <= p.front().at) return p.front().value;
    const auto hi = std::lower_bound(p.begin(), p.end(), t,
                                     [](const AutomationPoint& q, Frames f) { return q.at < f; });
    if (hi == p.end()) return p.back().value;
    if (hi->at == t) return hi->value;
    return lerp(*std::prev(hi), *hi, t);
}

double value_from(const std::vector<AutomationPoint>& p, Frames t) {
    if (t < p.front().at) return p.front().value;
    const auto hi = std::upper_bound(p.begin(), p.end(), t,
                                     [](Frames f, const AutomationPoint& q) { return f < q.at; });
    const auto lo = std::prev(hi);
    if (lo->at == t || hi == p.end()) return lo->value;
    return lerp(*lo, *hi, t);
}

bool has_points(const AutomationLane* l) { return l != nullptr && !l->points.empty(); }

// Clamped to the offset range, with a point where a segment crosses a
// bound so that what plays between still follows the unclamped line to it.
std::vector<AutomationPoint> clamp_offsets(const std::vector<AutomationPoint>& in) {
    std::vector<AutomationPoint> out;
    out.reserve(in.size());
    const auto clamp = [](float v) { return std::clamp(v, kMinOffsetDb, kMaxOffsetDb); };
    for (std::size_t i = 0; i < in.size(); ++i) {
        if (i > 0 && in[i].at > in[i - 1].at) {
            const AutomationPoint& a = in[i - 1];
            const AutomationPoint& b = in[i];
            for (const float bound : {kMinOffsetDb, kMaxOffsetDb}) {
                const bool crosses = (a.value - bound) * (b.value - bound) < 0.0f;
                if (!crosses) continue;
                const double x = (static_cast<double>(bound) - a.value) /
                                 (static_cast<double>(b.value) - a.value);
                const auto at = a.at + static_cast<Frames>(std::llround(
                                           x * static_cast<double>(b.at - a.at)));
                if (at > a.at && at < b.at) out.push_back({at, bound});
            }
        }
        out.push_back({in[i].at, clamp(in[i].value)});
    }
    return out;
}

}  // namespace

std::vector<AutomationPoint> volume_offset_points(const AutomationLane* volume,
                                                  const AutomationLane* trim, float fader_db) {
    const bool vol = has_points(volume);
    const bool trm = has_points(trim);
    if (!vol && !trm) return {};
    std::vector<Frames> frames;
    if (vol) {
        for (const AutomationPoint& p : volume->points) frames.push_back(p.at);
    }
    if (trm) {
        for (const AutomationPoint& p : trim->points) frames.push_back(p.at);
    }
    std::sort(frames.begin(), frames.end());
    frames.erase(std::unique(frames.begin(), frames.end()), frames.end());
    const double fader = fader_db;
    const auto sum = [&](bool before, Frames t) {
        const double v = vol ? (before ? value_before(volume->points, t)
                                       : value_from(volume->points, t))
                             : fader;
        const double d = trm ? (before ? value_before(trim->points, t) : value_from(trim->points, t))
                             : 0.0;
        return static_cast<float>(v - fader + d);
    };
    std::vector<AutomationPoint> out;
    out.reserve(frames.size() * 2);
    for (const Frames t : frames) {
        const float a = sum(true, t);
        const float b = sum(false, t);
        out.push_back({t, a});
        if (b != a) out.push_back({t, b});
    }
    return clamp_offsets(out);
}

VolumeOffsetMigration migrate_volume_lanes(AutomationLanes& lanes, float& fader_db,
                                           bool played) {
    VolumeOffsetMigration result;
    const AutomationLane* volume = nullptr;
    const AutomationLane* trim = nullptr;
    for (const auto& l : lanes) {
        if (l->param == AutomationParam::Volume) volume = l.get();
        if (l->param == AutomationParam::VolumeTrim) trim = l.get();
    }
    if (volume == nullptr && trim == nullptr) return result;
    float base = fader_db;
    if (!(fader_db > kMinGainDb)) base = kMinGainDb;
    if (played && has_points(volume) && !(fader_db > kMinGainDb)) {
        // The loudest the lanes played, so every offset is at or below 0.
        const std::vector<AutomationPoint> heard = volume_offset_points(volume, trim, 0.0f);
        float loudest = kMinGainDb;
        for (const AutomationPoint& p : heard) loudest = std::max(loudest, p.value);
        loudest = std::min(loudest, kMaxGainDb);
        if (loudest > kMinGainDb) {
            base = loudest;
            result.base_raised = true;
            result.base_db = base;
        }
    }
    auto merged = std::make_shared<AutomationLane>();
    merged->param = AutomationParam::Volume;
    merged->points = volume_offset_points(volume, trim, base);
    AutomationLanes out;
    out.reserve(lanes.size());
    for (auto& l : lanes) {
        if (l->param == AutomationParam::Volume || l->param == AutomationParam::VolumeTrim) continue;
        out.push_back(std::move(l));
    }
    // Volume sorts first of every parameter (lane_before).
    if (!merged->points.empty()) out.insert(out.begin(), std::move(merged));
    lanes = std::move(out);
    fader_db = base;
    return result;
}

}  // namespace sonora::model
