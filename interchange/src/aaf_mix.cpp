// SPDX-License-Identifier: GPL-3.0-or-later
#include "aaf_mix.h"

#include <algorithm>
#include <cmath>

namespace sonora::interchange::aaf_detail {

using model::Frames;

float clamp_db(double db, bool& clamped) {
    const double c = std::min<double>(model::kMaxGainDb, std::max<double>(model::kMinGainDb, db));
    if (c != db) clamped = true;
    return static_cast<float>(c);
}

float amplitude_to_db(double amplitude, bool& clamped) {
    if (!(amplitude > 0.0)) {
        clamped = true;
        return model::kMinGainDb;
    }
    return clamp_db(20.0 * std::log10(amplitude), clamped);
}

float pan_from_aaf(double v) {
    return static_cast<float>(std::min(1.0, std::max(-1.0, v * 2.0 - 1.0)));
}

namespace {

const char* curve_name(AafCurve c) {
    switch (c) {
        case AafCurve::Power: return "power";
        case AafCurve::BSpline: return "spline";
        case AafCurve::Log: return "logarithmic";
        case AafCurve::Constant: return "step";
        default: return "linear";
    }
}

// Finite points in time order.
std::vector<AafPoint> usable_points(const AafEnvelope& env) {
    std::vector<AafPoint> p;
    for (const AafPoint& q : env.points)
        if (std::isfinite(q.t) && std::isfinite(q.value)) p.push_back(q);
    std::stable_sort(p.begin(), p.end(),
                     [](const AafPoint& a, const AafPoint& b) { return a.t < b.t; });
    return p;
}

Frames frame_of(double t, Frames length) {
    const double c = std::min(1.0, std::max(0.0, t));
    return static_cast<Frames>(std::llround(c * static_cast<double>(length)));
}

bool plays_linearly_anyway(AafCurve c) {
    return c == AafCurve::Log || c == AafCurve::BSpline || c == AafCurve::Power;
}

}  // namespace

model::FadeShape fade_shape(AafCurve c, bool crossfade, const std::string& what,
                            ConversionReport& report) {
    switch (c) {
        case AafCurve::Power: return model::FadeShape::EqualPower;
        case AafCurve::BSpline:
            report.approximated.push_back(what + ": spline curve is an S-curve here");
            return model::FadeShape::SCurve;
        case AafCurve::Log:
        case AafCurve::Constant:
            report.approximated.push_back(what + ": " + curve_name(c) + " curve is linear here");
            return model::FadeShape::Linear;
        case AafCurve::Linear: return model::FadeShape::Linear;
        case AafCurve::Unspecified: break;
    }
    // A file that names no curve keeps the model's default for that kind.
    return crossfade ? model::FadeShape::EqualPower : model::FadeShape::Linear;
}

std::vector<model::GainPoint> clip_gain_line(const AafEnvelope& env, Frames source_start,
                                             Frames length, const std::string& what,
                                             ConversionReport& report) {
    std::vector<model::GainPoint> line;
    bool clamped = false, merged = false;
    for (const AafPoint& p : usable_points(env)) {
        model::GainPoint g;
        g.at = source_start + frame_of(p.t, length);
        g.db = amplitude_to_db(p.value, clamped);
        if (!line.empty() && g.at <= line.back().at) {
            merged = true;
            continue;
        }
        line.push_back(g);
    }
    if (line.size() > model::kMaxGainPoints) {
        std::vector<model::GainPoint> thin;
        const double step = static_cast<double>(line.size() - 1) / (model::kMaxGainPoints - 1);
        for (std::size_t i = 0; i < model::kMaxGainPoints; ++i)
            thin.push_back(line[static_cast<std::size_t>(std::llround(i * step))]);
        line = std::move(thin);
        report.approximated.push_back(what + ": clip gain thinned to " +
                                      std::to_string(model::kMaxGainPoints) + " points");
    }
    if (line.size() < 2) return {};
    if (clamped) report.approximated.push_back(what + ": clip gain points clamped to the gain range");
    if (merged) report.approximated.push_back(what + ": clip gain points on one frame merged");
    if (env.curve == AafCurve::Constant || plays_linearly_anyway(env.curve)) {
        report.approximated.push_back(what + ": clip gain curve is " + curve_name(env.curve) +
                                      "; it plays linearly between points here");
    }
    return line;
}

std::shared_ptr<const model::AutomationLane> strip_lane(Lane which, const AafEnvelope& env,
                                                        Frames track_frames,
                                                        const std::string& what,
                                                        ConversionReport& report) {
    model::AutomationLane lane;
    lane.param = which == Lane::Volume ? model::AutomationParam::Volume
                                       : model::AutomationParam::Pan;
    const bool step = env.curve == AafCurve::Constant;
    bool clamped = false;
    auto& pts = lane.points;
    for (const AafPoint& p : usable_points(env)) {
        model::AutomationPoint a;
        a.at = frame_of(p.t, track_frames);
        a.value = which == Lane::Volume ? amplitude_to_db(p.value, clamped)
                                        : pan_from_aaf(p.value);
        // A held value is a step: the old value again at the new frame.
        if (step && !pts.empty() && pts.back().at < a.at) pts.push_back({a.at, pts.back().value});
        // Two points may share a frame, never three.
        if (pts.size() >= 2 && pts[pts.size() - 2].at == a.at && pts.back().at == a.at) {
            pts.back() = a;
            continue;
        }
        pts.push_back(a);
    }
    if (pts.size() < 2) return nullptr;
    if (pts.size() > model::kMaxAutomationPoints) {
        report.dropped.push_back(what + ": " + std::to_string(pts.size()) +
                                 " automation points; a lane holds " +
                                 std::to_string(model::kMaxAutomationPoints));
        return nullptr;
    }
    if (clamped) report.approximated.push_back(what + ": automation points clamped to the gain range");
    if (which == Lane::Volume) {
        report.approximated.push_back(
            what + ": fader automation is interpolated in dB between points, AAF's is in amplitude");
    }
    if (plays_linearly_anyway(env.curve)) {
        report.approximated.push_back(what + ": " + curve_name(env.curve) +
                                      " interpolation plays linearly here");
    }
    return std::make_shared<const model::AutomationLane>(std::move(lane));
}

namespace {

void add_lane(model::TrackEdit& track, std::shared_ptr<const model::AutomationLane> lane) {
    if (!lane) return;
    track.automation.push_back(std::move(lane));
    std::sort(track.automation.begin(), track.automation.end(),
              [](const auto& a, const auto& b) { return model::lane_before(*a, *b); });
}

void apply_fader(const AafSlot& slot, Frames frames, const std::string& label, model::TrackMix& mix,
                 model::TrackEdit& track, ConversionReport& report) {
    bool clamped = false;
    if (slot.gain_db) mix.gain_db = clamp_db(*slot.gain_db, clamped);
    if (slot.gain_envelope) {
        auto lane = strip_lane(Lane::Volume, *slot.gain_envelope, frames, label + " fader", report);
        // The static fader is what plays with automation off: the first value.
        if (lane && !slot.gain_db) mix.gain_db = lane->points.front().value;
        add_lane(track, std::move(lane));
    }
    if (clamped) report.approximated.push_back(label + ": fader clamped to the gain range");
}

void apply_pan(const AafSlot& slot, Frames frames, const std::string& label, model::TrackMix& mix,
               model::TrackEdit& track, ConversionReport& report) {
    if (slot.pan) mix.pan = pan_from_aaf(*slot.pan);
    if (!slot.pan_envelope) return;
    auto lane = strip_lane(Lane::Pan, *slot.pan_envelope, frames, label + " pan", report);
    if (lane && !slot.pan) mix.pan = lane->points.front().value;
    add_lane(track, std::move(lane));
}

}  // namespace

void apply_strip(const AafSlot& slot, Frames track_frames, const std::string& label,
                 model::TrackMix& mix, model::TrackEdit& track, ConversionReport& report) {
    apply_fader(slot, track_frames, label, mix, track, report);
    apply_pan(slot, track_frames, label, mix, track, report);
    mix.mute = slot.mute;
    mix.solo = slot.solo;
}

}  // namespace sonora::interchange::aaf_detail
