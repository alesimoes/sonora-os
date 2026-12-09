// SPDX-License-Identifier: GPL-3.0-or-later
// The Automation Dip planner (ADR-0363 section 1). Pure: it reads a snapshot
// and returns a Compound of EditAutomation members, never applies anything.
#include "sonora/model/automation_dip.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <set>

namespace sonora::model {

namespace {

struct Ramps {
    Frames in = 0;
    Frames out = 0;
};

// Both ramps shrink by the same factor when together they outrun the range,
// so the peak sits where the ramps meet and no ramp is dropped.
Ramps fit_ramps(const DipRequest& r) {
    const Frames len = r.to - r.from;
    Ramps ramps{r.ramp_in, r.ramp_out};
    const double sum = static_cast<double>(r.ramp_in) + static_cast<double>(r.ramp_out);
    if (sum > static_cast<double>(len)) {
        const double k = static_cast<double>(len) / sum;
        ramps.in = static_cast<Frames>(std::floor(static_cast<double>(r.ramp_in) * k));
        ramps.out = static_cast<Frames>(std::floor(static_cast<double>(r.ramp_out) * k));
    }
    return ramps;
}

// 0 outside the ramps' reach, 1 on the plateau, linear on the ramps. At a
// frame with a zero-length ramp the envelope steps, so `after` picks a side.
double envelope(const DipRequest& r, const Ramps& ramps, Frames t, bool after) {
    double e = 1.0;
    if (t == r.from && ramps.in == 0) return after ? 1.0 : 0.0;
    if (t == r.to && ramps.out == 0) return after ? 0.0 : 1.0;
    if (ramps.in > 0 && t < r.from + ramps.in) {
        e = std::min(e, static_cast<double>(t - r.from) / static_cast<double>(ramps.in));
    }
    if (ramps.out > 0 && t > r.to - ramps.out) {
        e = std::min(e, static_cast<double>(r.to - t) / static_cast<double>(ramps.out));
    }
    return std::clamp(e, 0.0, 1.0);
}

// The lane as it plays: linear between points, held outside them, a step
// where two points share a frame (hence a value from each side).
class Curve {
public:
    Curve(const AutomationLane* lane, float seed) : lane_(lane), seed_(seed) {}

    double before(Frames t) const { return at(t, false); }
    double after(Frames t) const { return at(t, true); }

private:
    double at(Frames t, bool after) const {
        if (lane_ == nullptr || lane_->points.empty()) return seed_;
        const auto& p = lane_->points;
        const auto cmp = [](const AutomationPoint& a, Frames f) { return a.at < f; };
        const auto first = std::lower_bound(p.begin(), p.end(), t, cmp);
        const auto past = std::upper_bound(
            p.begin(), p.end(), t, [](Frames f, const AutomationPoint& a) { return f < a.at; });
        if (!after && first != p.end() && first->at == t) return first->value;
        if (after && past != p.begin() && (past - 1)->at == t) return (past - 1)->value;
        const auto next = after ? past : first;
        if (next == p.begin()) return p.front().value;
        if (next == p.end()) return p.back().value;
        const AutomationPoint& a = *(next - 1);
        const AutomationPoint& b = *next;
        const double f = static_cast<double>(t - a.at) / static_cast<double>(b.at - a.at);
        return static_cast<double>(a.value) + f * (static_cast<double>(b.value) - a.value);
    }

    const AutomationLane* lane_;
    float seed_;
};

struct Limits {
    float lo;
    float hi;
};

Limits limits_of(AutomationParam param) {
    return param == AutomationParam::VolumeTrim ? Limits{kMinTrimDb, kMaxTrimDb}
                                                : Limits{kMinGainDb, kMaxGainDb};
}

struct TrackPlan {
    EditAutomation edit;
    bool clamped = false;
    std::size_t points_after = 0;
};

class TrackPlanner {
public:
    TrackPlanner(const DipRequest& request, const Ramps& ramps)
        : request_(request), ramps_(ramps), limits_(limits_of(request.param)) {}

    TrackPlan plan(const TrackEdit& track, const TrackMix* mix) const {
        const AutomationLane* lane = track.lane(request_.param);
        const float seed =
            (request_.param == AutomationParam::Volume && mix != nullptr) ? mix->gain_db : 0.0f;
        const Curve curve(lane, seed);

        TrackPlan out;
        out.edit.track = track.id;
        out.edit.param = request_.param;
        out.edit.from = request_.from;
        // Half-open range: one past `to`, so a point lands on `to` itself.
        out.edit.to = request_.to + 1;
        for (const Frames t : key_frames(lane)) emit(curve, t, out);

        std::size_t kept = 0;
        if (lane != nullptr) {
            for (const AutomationPoint& p : lane->points) {
                if (p.at < out.edit.from || p.at >= out.edit.to) ++kept;
            }
        }
        out.points_after = kept + out.edit.points.size();
        return out;
    }

private:
    std::set<Frames> key_frames(const AutomationLane* lane) const {
        std::set<Frames> frames{request_.from, request_.to};
        if (ramps_.in > 0) frames.insert(request_.from + ramps_.in);
        if (ramps_.out > 0) frames.insert(request_.to - ramps_.out);
        if (lane != nullptr) {
            for (const AutomationPoint& p : lane->points) {
                if (p.at >= request_.from && p.at <= request_.to) frames.insert(p.at);
            }
        }
        return frames;
    }

    float limited(double v, TrackPlan& out) const {
        const double c = std::clamp(v, static_cast<double>(limits_.lo),
                                    static_cast<double>(limits_.hi));
        if (c != v) out.clamped = true;
        return static_cast<float>(c);
    }

    void emit(const Curve& curve, Frames t, TrackPlan& out) const {
        const float b = limited(
            curve.before(t) + envelope(request_, ramps_, t, false) * request_.db, out);
        const float a = limited(
            curve.after(t) + envelope(request_, ramps_, t, true) * request_.db, out);
        out.edit.points.push_back({t, b});
        if (a != b) out.edit.points.push_back({t, a});
    }

    const DipRequest& request_;
    Ramps ramps_;
    Limits limits_;
};

const TrackEdit* find_track(const Snapshot& s, Id id) {
    if (!s.edit) return nullptr;
    for (const auto& t : s.edit->tracks) {
        if (t->id == id) return t.get();
    }
    return nullptr;
}

}  // namespace

std::string dip_request_refusal(const DipRequest& request) {
    if (request.tracks.empty()) return "Automation Dip needs at least one track";
    if (request.from < 0 || request.from >= request.to) {
        return "Automation Dip needs a range that ends after it starts";
    }
    if (!std::isfinite(request.db) || std::fabs(request.db) > kMaxDipDb) {
        return "Automation Dip takes at most 48 dB either way";
    }
    if (request.ramp_in < 0 || request.ramp_out < 0) {
        return "Automation Dip ramps cannot be negative";
    }
    if (request.param != AutomationParam::Volume && request.param != AutomationParam::VolumeTrim) {
        return "Automation Dip writes the Volume or the Volume Trim lane only";
    }
    return {};
}

DipPlan plan_automation_dip(const Snapshot& session, const DipRequest& request) {
    DipPlan plan;
    plan.refusal = dip_request_refusal(request);
    if (!plan.refusal.empty()) return plan;
    if (request.to >= kMaxInteger) {
        plan.refusal = "Automation Dip range ends too far into the session";
        return plan;
    }
    if (request.tracks.size() > kMaxCompoundMembers) {
        plan.refusal = "Automation Dip reaches " + std::to_string(request.tracks.size()) +
                       " tracks; one step holds at most " +
                       std::to_string(kMaxCompoundMembers);
        return plan;
    }

    const TrackPlanner planner(request, fit_ramps(request));
    std::set<Id> seen;
    for (const Id id : request.tracks) {
        if (!seen.insert(id).second) continue;
        const TrackEdit* track = find_track(session, id);
        if (track == nullptr) {
            plan.refusal = "Automation Dip: track " + std::to_string(id) + " does not exist";
            plan.compound.ops.clear();
            plan.clamped.clear();
            plan.off_mode.clear();
            return plan;
        }
        if (track->kind == TrackKind::Midi) {
            plan.refusal = "Automation Dip: track \"" + track->name +
                           "\" is a MIDI track; it has no volume lane";
            plan.compound.ops.clear();
            plan.clamped.clear();
            plan.off_mode.clear();
            return plan;
        }
        const TrackMix* mix = session.mix.find(id);
        TrackPlan one = planner.plan(*track, mix);
        if (one.points_after > kMaxAutomationPoints) {
            plan.refusal = "Automation Dip: track \"" + track->name + "\" would hold " +
                           std::to_string(one.points_after) + " automation points; the limit is " +
                           std::to_string(kMaxAutomationPoints);
            plan.compound.ops.clear();
            plan.clamped.clear();
            plan.off_mode.clear();
            return plan;
        }
        if (one.clamped) plan.clamped.push_back(id);
        if (mix != nullptr && mix->automation == AutomationMode::Off) plan.off_mode.push_back(id);
        plan.compound.ops.emplace_back(std::move(one.edit));
    }
    plan.compound.label = "Automation Dip";
    return plan;
}

}  // namespace sonora::model
