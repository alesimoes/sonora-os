// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/automation_writer.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>

#include "sonora/playback_plan.h"

namespace sonora {

namespace {

using model::AutomationLane;
using model::AutomationParam;
using model::AutomationPoint;
using model::Frames;

// A span of the pass: a value held, or a line from `value` at `origin` to
// `to` at `origin + len` (a release's return, or merged writes). A line cut
// by a later write keeps its slope.
struct Painted {
    Frames end = 0;
    bool ret = false;
    float value = 0.0f;
    float to = 0.0f;
    Frames origin = 0;
    Frames len = 1;
    bool add = false;
    float at(Frames t) const {
        if (!ret) return value;
        // value + (to - value) in float can miss `to` by an ulp, and the
        // next span, which starts on `to`, would then begin with a step.
        if (t - origin == len) return to;
        const double x = static_cast<double>(t - origin) / static_cast<double>(len);
        return value + static_cast<float>(x * static_cast<double>(to - value));
    }
};
using Paint = std::map<Frames, Painted>;

// [a, p.end) takes p, over whatever was painted there.
void paint(Paint& m, Frames a, const Painted& p) {
    const Frames b = p.end;
    auto it = m.lower_bound(a);
    if (it != m.begin()) {
        const auto before = std::prev(it);
        if (before->second.end > a) {
            const Painted tail = before->second;
            before->second.end = a;
            if (tail.end > b) m.emplace(b, tail);
        }
    }
    it = m.lower_bound(a);
    while (it != m.end() && it->first < b) {
        if (it->second.end > b) {
            const Painted tail = it->second;
            m.erase(it);
            m.emplace(b, tail);
            break;
        }
        it = m.erase(it);
    }
    m[a] = p;
}

// The lane's value at t as the engine plays it (playback_plan.h's
// auto_lane_value): linear, held at the ends, a step's second from its frame.
float lane_value(const std::vector<AutomationPoint>& p, Frames t) {
    if (t < p.front().at) return p.front().value;
    if (t >= p.back().at) return p.back().value;
    const auto hi = std::upper_bound(p.begin(), p.end(), t,
                                     [](Frames f, const AutomationPoint& q) { return f < q.at; });
    const AutomationPoint& b = *hi;
    const AutomationPoint& a = *std::prev(hi);
    const double x = static_cast<double>(t - a.at) / static_cast<double>(b.at - a.at);
    const double va = a.value;
    return static_cast<float>(va + x * (static_cast<double>(b.value) - va));
}

struct Original {
    const AutomationLane* lane = nullptr;
    float fixed = 0.0f;
    float at(Frames t) const { return lane ? lane_value(lane->points, t) : fixed; }
};

// What span p writes at t: its value, or in Trim its dB on the old lane's
// (ADR-0373 §7), kept in the offset range a volume lane holds.
float written(const Painted& p, const Original& o, Frames t) {
    if (!p.add) return p.at(t);
    return std::clamp(o.at(t) + p.at(t), model::kMinOffsetDb, model::kMaxOffsetDb);
}

void put(std::vector<AutomationPoint>& out, Frames at, float value) {
    // A step to the same value is no step.
    if (!out.empty() && out.back().at == at && out.back().value == value) return;
    out.push_back({at, value});
}

struct LaneWrites {
    model::Id track = 0;
    AutomationParam param = AutomationParam::Volume;
    Paint paint;
};

// About what a fader or a pan knob can be set to by hand.
float tolerance_of(AutomationParam p) { return p == AutomationParam::Pan ? 0.005f : 0.1f; }

// The lane's edit, its runs thinned at `tolerance`.
model::EditAutomation lane_edit(const LaneWrites& l, const Original& o, float tolerance) {
    model::EditAutomation e;
    e.track = l.track;
    e.param = l.param;
    e.from = l.paint.begin()->first;
    std::vector<AutomationPoint> run;
    Frames run_end = 0;
    float last = 0.0f;
    const auto close_run = [&]() {
        put(run, run_end, last);
        put(run, run_end, o.at(run_end));
        thin_automation(run, tolerance);
        e.points.insert(e.points.end(), run.begin(), run.end());
        run.clear();
    };
    bool first = true;
    bool sloped = false;
    for (const auto& [start, p] : l.paint) {
        // A line cut short by a later turn ends where it was cut, not
        // on the next span's value.
        if (!first && start == run_end && sloped) put(run, run_end, last);
        if (!first && start != run_end) {
            close_run();
            // The gap keeps the points it had.
            if (o.lane) {
                for (const AutomationPoint& q : o.lane->points) {
                    if (q.at > run_end && q.at < start) e.points.push_back(q);
                }
            }
        }
        if (first || start != run_end) put(run, start, o.at(start));
        first = false;
        put(run, start, written(p, o, start));
        // Trim keeps the shape under it: the old points, raised or lowered.
        if (p.add && o.lane) {
            for (const AutomationPoint& q : o.lane->points) {
                if (q.at > start && q.at < p.end) {
                    put(run, q.at,
                        std::clamp(q.value + p.at(q.at), model::kMinOffsetDb, model::kMaxOffsetDb));
                }
            }
        }
        run_end = p.end;
        last = written(p, o, p.end);
        sloped = p.ret || p.add;
    }
    close_run();
    e.to = run_end + 1;
    return e;
}

// The points the lane holds once `e` is applied, as the model counts them.
std::size_t points_after(const Original& o, const model::EditAutomation& e) {
    std::size_t n = e.points.size();
    if (o.lane) {
        for (const AutomationPoint& q : o.lane->points) n += q.at < e.from || q.at >= e.to ? 1 : 0;
    }
    return n;
}

}  // namespace

void PassWrites::add(const PassWrite& w) {
    Lane* lane = nullptr;
    for (Lane& l : lanes_) {
        if (l.track == w.track && l.param == w.param && l.add == w.add) lane = &l;
    }
    if (lane == nullptr) {
        lanes_.push_back({w.track, w.param, w.add});
        lane = &lanes_.back();
    }
    const auto start_run = [&]() {
        lane->anchor = kNone;
        lane->last = w.frames > 0 ? writes_.size() : kNone;
        writes_.push_back(w);
    };
    if (w.frames == 0 || lane->last == kNone) return start_run();
    PassWrite& prev = writes_[lane->last];
    if (w.frame != prev.frame + static_cast<Frames>(prev.frames)) return start_run();
    if (lane->anchor != kNone) {
        PassWrite& a = writes_[lane->anchor];
        const double tol = 0.5 * static_cast<double>(tolerance_of(w.param));
        const double dt = static_cast<double>(prev.frame - a.frame);
        const double lo = std::max(lane->lo, (prev.value - tol - a.value) / dt);
        const double hi = std::min(lane->hi, (prev.value + tol - a.value) / dt);
        const double slope = (static_cast<double>(w.value) - a.value) /
                             static_cast<double>(w.frame - a.frame);
        const uint64_t frames = static_cast<uint64_t>(a.frames) + prev.frames;
        if (slope >= lo && slope <= hi && frames <= UINT32_MAX) {
            // prev's point lies on the line from a to w: a takes its frames
            // and prev's entry becomes w.
            a.frames = static_cast<uint32_t>(frames);
            a.to = w.value;
            a.line = true;
            lane->lo = lo;
            lane->hi = hi;
            prev = w;
            return;
        }
    }
    lane->anchor = lane->last;
    lane->lo = -std::numeric_limits<double>::infinity();
    lane->hi = std::numeric_limits<double>::infinity();
    lane->last = writes_.size();
    writes_.push_back(w);
}

void PassWrites::clear() {
    writes_.clear();
    lanes_.clear();
}

void thin_automation(std::vector<AutomationPoint>& points, float tolerance) {
    const std::size_t n = points.size();
    if (n <= 2) return;
    // Bounds the work per kept point on a long, smooth ride.
    constexpr std::size_t kMaxRun = 512;
    std::vector<AutomationPoint> kept;
    kept.reserve(n);
    kept.push_back(points[0]);
    std::size_t anchor = 0;
    for (std::size_t i = 1; i + 1 < n; ++i) {
        const bool step = points[i].at == points[i - 1].at || points[i].at == points[i + 1].at;
        bool keep = step || i - anchor >= kMaxRun;
        const AutomationPoint& a = points[anchor];
        const AutomationPoint& b = points[i + 1];
        for (std::size_t j = anchor + 1; !keep && j <= i; ++j) {
            const double x = static_cast<double>(points[j].at - a.at) /
                             static_cast<double>(b.at - a.at);
            const float line = a.value + static_cast<float>(x * static_cast<double>(b.value - a.value));
            keep = std::fabs(points[j].value - line) > tolerance;
        }
        if (keep) {
            kept.push_back(points[i]);
            anchor = i;
        }
    }
    kept.push_back(points[n - 1]);
    points.swap(kept);
}

bool live_pass_write(const AutomationWrite& w, model::Id track, PassWrite& p) {
    const bool add = w.param == kWriteVolumeAdd;
    if ((w.param >= kAutoParams && !add) || !std::isfinite(w.value)) return false;
    p = PassWrite{};
    p.track = track;
    p.param = w.param == kAutoPan ? AutomationParam::Pan : AutomationParam::Volume;
    p.add = add;
    p.frame = static_cast<Frames>(w.frame);
    p.frames = w.frames;
    // The volume's offset in dB on the ring, as its lane holds it (ADR-0373).
    p.value = w.param == kAutoPan ? std::clamp(w.value, -1.0f, 1.0f)
                                  : std::clamp(w.value, model::kMinOffsetDb, model::kMaxOffsetDb);
    return true;
}

std::vector<model::EditAutomation> automation_pass_edits(const model::Snapshot& doc,
                                                         const std::vector<PassWrite>& writes,
                                                         Frames return_frames,
                                                         std::vector<DroppedLane>* dropped) {
    std::vector<LaneWrites> lanes;
    const auto original_of = [&](model::Id id, AutomationParam param, bool& found) {
        Original o;
        found = false;
        for (const auto& t : doc.edit->tracks) {
            if (t->id != id) continue;
            if (t->kind == model::TrackKind::Midi) return o;
            found = true;
            o.lane = t->lane(param);
            const model::TrackMix* mix = doc.mix.find(id);
            // A track with no volume lane plays no offset (ADR-0373).
            if (mix && param == AutomationParam::Pan) o.fixed = mix->pan;
            return o;
        }
        // An aux return or the Master (ADR-0027 §10), by strip key.
        o.lane = strip_lane(doc, id, param, found);
        return o;
    };
    for (const PassWrite& w : writes) {
        LaneWrites* lane = nullptr;
        for (LaneWrites& l : lanes) {
            if (l.track == w.track && l.param == w.param) lane = &l;
        }
        if (lane == nullptr) {
            lanes.push_back({w.track, w.param, {}});
            lane = &lanes.back();
        }
        Painted p;
        p.value = w.value;
        p.add = w.add;
        if (w.frames > 0) {
            p.end = w.frame + static_cast<Frames>(w.frames);
            if (w.line) {
                p.ret = true;
                p.origin = w.frame;
                p.len = static_cast<Frames>(w.frames);
                p.to = w.to;
            }
        } else {
            if (return_frames <= 0) continue;
            bool found = false;
            const Original o = original_of(w.track, w.param, found);
            p.ret = true;
            p.end = w.frame + return_frames;
            p.origin = w.frame;
            p.len = return_frames;
            p.to = o.at(p.end);
        }
        paint(lane->paint, w.frame, p);
    }

    std::vector<model::EditAutomation> edits;
    for (const LaneWrites& l : lanes) {
        bool found = false;
        const Original o = original_of(l.track, l.param, found);
        if (!found || l.paint.empty()) continue;
        // Twice the tolerance per try, up to 16 times it: a 1.6 dB fader
        // or a 0.08 pan error is the most a pass is thinned by to fit.
        constexpr int kWidenings = 4;
        float tolerance = tolerance_of(l.param);
        model::EditAutomation e = lane_edit(l, o, tolerance);
        std::size_t held = points_after(o, e);
        for (int i = 0; i < kWidenings && held > model::kMaxAutomationPoints; ++i) {
            tolerance *= 2.0f;
            e = lane_edit(l, o, tolerance);
            held = points_after(o, e);
        }
        if (held > model::kMaxAutomationPoints) {
            if (dropped != nullptr) dropped->push_back({l.track, l.param, held});
            continue;
        }
        edits.push_back(std::move(e));
    }
    return edits;
}

}  // namespace sonora
