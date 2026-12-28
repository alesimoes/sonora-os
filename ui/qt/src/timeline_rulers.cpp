// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rulers over the timeline: time, markers, tempo and meter.
#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "timeline_scene_draw.h"

namespace sonora::ui {

using namespace model;
using tl::add;

void build_ruler_scene(TimeFormat fmt, const model::SessionSettings& s, const ViewState& v,
                       double height, Scene& out) {
    out.clear();
    if (v.width <= 0 || height <= 0) return;
    add(out.rects, 0, 0, v.width, height, theme::kPanel);
    add(out.rects, 0, height - 1, v.width, 1, theme::kBorderSubtle);
    static thread_local std::vector<RulerTick> ticks;
    ruler_ticks(fmt, v.scroll, v.fpp, v.width, s, ticks);
    for (const RulerTick& t : ticks) {
        const double x = std::floor(t.x);
        if (t.major) {
            add(out.rects, x, height * 0.35, 1, height * 0.65, theme::kRulerTick);
            out.labels.push_back({static_cast<float>(x + 4), 2.0f, 120.0f, t.label,
                                  theme::kTextSecondary, theme::kTextCaption});
        } else {
            add(out.rects, x, height * 0.7, 1, height * 0.3, theme::kRulerTick);
        }
    }
    // The loop and the punch ranges, so a take that will loop or punch is
    // never armed invisibly. Punch is drawn last, over the loop.
    const auto band = [&](const std::array<model::Frames, 2>& r, uint32_t argb) {
        if (r[1] <= r[0]) return;
        const double x0 = std::max(0.0, std::floor(v.x_of(r[0])));
        const double x1 = std::min(v.width, std::ceil(v.x_of(r[1])));
        if (x1 > x0) add(out.rects, x0, height - 5, std::max(1.0, x1 - x0), 4, argb);
    };
    band(s.transport.loop, theme::kLoopBand);
    band(s.transport.punch, theme::kPunchBand);
}

void build_marker_ruler_scene(const model::MarkerList& markers, const ViewState& v, double height,
                              Scene& out, model::Id picked, model::Frames picked_end) {
    out.clear();
    if (v.width <= 0 || height <= 0) return;
    add(out.rects, 0, 0, v.width, height, theme::kPanel);
    add(out.rects, 0, height - 1, v.width, 1, theme::kBorderSubtle);
    // The picked marker's whole section, under the bars and flags.
    for (const Marker& m : markers.markers) {
        if (m.id != picked || picked_end <= m.position) continue;
        const double x0 = std::max(0.0, std::floor(v.x_of(m.position)));
        const double x1 = std::min(v.width, std::floor(v.x_of(picked_end)));
        if (x1 <= x0) continue;
        add(out.rects, x0, 0, x1 - x0, height - 1, theme::kSelectionFill);
        const double xe = std::floor(v.x_of(picked_end));
        add(out.rects, xe - 2, height * 0.5, 2, height * 0.5 - 1, theme::kAccent);
    }
    // Selection markers' bars first, under every flag.
    for (const Marker& m : markers.markers) {
        if (m.length <= 0) continue;
        const double x0 = std::max(0.0, std::floor(v.x_of(m.position)));
        const double x1 = std::min(v.width, std::floor(v.x_of(m.position + m.length)));
        add(out.rects, x0, height * 0.55, x1 - x0, height * 0.45 - 1, theme::kMarkerRange);
    }
    const double flag_h = std::floor(height * 0.5);
    for (std::size_t i = 0; i < markers.markers.size(); ++i) {
        const Marker& m = markers.markers[i];
        const double x = std::floor(v.x_of(m.position));
        if (x > v.width) break;   // sorted by position: the rest are further right
        const uint32_t flag = m.id == picked ? theme::kAccent : theme::kMarker;
        add(out.rects, x, 1, 1, height - 2, flag);
        add(out.rects, x, 1, theme::kMarkerFlagWidth, flag_h, flag);
        // The name runs to the next marker's flag, so names never overlap.
        const double lx = x + theme::kMarkerFlagWidth + 3;
        double room = 160;
        if (i + 1 < markers.markers.size()) {
            room = std::floor(v.x_of(markers.markers[i + 1].position)) - lx - 4;
        }
        room = std::min(room, v.width - lx);
        if (room >= 12 && lx + room > 0) {
            out.labels.push_back({static_cast<float>(lx), 3.0f, static_cast<float>(room), m.name,
                                  theme::kText, theme::kTextCaption});
        }
    }
}

namespace {

// The tempo track: the map as a stepped line, level by bpm. A ramp is the
// staircase of entries it was written as, so it reads as a slope. Every
// change has a handle on its line and the bpm beside it when there is room.
void build_tempo_track_scene(const model::SessionSettings& s, const ViewState& v, double height,
                             Scene& out) {
    const std::vector<TempoEntry> fallback{TempoEntry{}};
    const std::vector<TempoEntry>& map = s.tempo.empty() ? fallback : s.tempo;
    float lo = map.front().bpm, hi = lo;
    for (const TempoEntry& e : map) {
        lo = std::min(lo, e.bpm);
        hi = std::max(hi, e.bpm);
    }
    // At least 20 bpm tall, so a map with one tempo is a line mid-track and
    // a small change does not fill the track.
    const float span = std::max(hi - lo, 20.0f);
    const float mid = 0.5f * (hi + lo);
    lo = mid - 0.5f * span;
    hi = mid + 0.5f * span;
    // A margin each side for the range labels, so no line runs under them.
    const double top = 14, room_y = height - 28;
    const auto y_of = [&](float bpm) {
        return std::floor(top + (hi - bpm) / span * room_y);
    };
    for (double g : {0.0, 0.5, 1.0}) {
        add(out.rects, 0, std::floor(top + g * room_y), v.width, 1, theme::kBorderSubtle);
    }
    const float pin_x = 6;
    out.labels.push_back({pin_x, 1.0f, 60.0f, format_bpm(hi), theme::kTextSecondary,
                          theme::kTextCaption});
    out.labels.push_back({pin_x, static_cast<float>(height - theme::kTextCaption - 1), 60.0f,
                          format_bpm(lo), theme::kTextSecondary, theme::kTextCaption});

    double last_label_end = -1e9;
    for (std::size_t i = 0; i < map.size(); ++i) {
        const TempoEntry& e = map[i];
        const double x0 = i == 0 ? 0 : std::floor(v.x_of(e.at));
        const double x1 = i + 1 < map.size() ? std::floor(v.x_of(map[i + 1].at)) : v.width;
        if (x1 < 0) continue;
        if (x0 > v.width) break;
        const double y = y_of(e.bpm);
        const double a = std::max(0.0, x0), b = std::min<double>(v.width, std::max(x1, x0 + 1));
        add(out.rects, a, y, std::max(1.0, b - a), 2, theme::kConductor);
        if (i + 1 < map.size() && x1 >= 0 && x1 <= v.width) {
            const double y2 = y_of(map[i + 1].bpm);
            add(out.rects, x1, std::min(y, y2), 1, std::abs(y2 - y) + 2, theme::kConductor);
        }
        if (i > 0 && x0 >= 0) {
            add(out.rects, x0 - 2, y - 2, 6, 6, theme::kConductor);
            const double lx = x0 + 6;
            // A ramp's steps are close: label one only where the last label
            // has ended and the text fits before the next change.
            if (lx > last_label_end + 6 && x1 - lx >= 34) {
                out.labels.push_back({static_cast<float>(lx), static_cast<float>(y + 3), 34.0f,
                                      format_bpm(e.bpm), theme::kText, theme::kTextCaption});
                last_label_end = lx + 34;
            }
        }
    }
}

}  // namespace

void build_conductor_ruler_scene(ConductorRuler kind, const model::SessionSettings& s,
                                 const ViewState& v, double height, Scene& out) {
    out.clear();
    if (v.width <= 0 || height <= 0) return;
    add(out.rects, 0, 0, v.width, height, theme::kPanel);
    add(out.rects, 0, height - 1, v.width, 1, theme::kBorderSubtle);
    if (kind == ConductorRuler::Track) {
        build_tempo_track_scene(s, v, height, out);
        return;
    }

    struct Change {
        Frames at;
        std::string label;
    };
    static thread_local std::vector<Change> changes;
    changes.clear();
    const std::vector<TempoEntry> fallback{TempoEntry{}};
    const std::vector<TempoEntry>& map = s.tempo.empty() ? fallback : s.tempo;
    Frames start = 0;
    for (std::size_t i = 0; i < map.size(); ++i) {
        const TempoEntry& e = map[i];
        if (i > 0 && e.at <= start) continue;
        const Frames at = i == 0 ? 0 : e.at;
        start = at;
        std::string label = kind == ConductorRuler::Tempo ? format_bpm(e.bpm) : format_meter(e);
        if (!changes.empty() && changes.back().label == label) continue;
        changes.push_back({at, std::move(label)});
    }

    const double label_y = std::floor((height - theme::kTextCaption) / 2) - 1;
    for (std::size_t i = 0; i < changes.size(); ++i) {
        const double x = std::floor(v.x_of(changes[i].at));
        if (x > v.width) break;
        const double next = i + 1 < changes.size() ? std::floor(v.x_of(changes[i + 1].at))
                                                   : v.width + 1000;
        if (x < 0) {
            // In force at the left edge: pinned there, dimmer than a change.
            if (next < 60) continue;
            const double room = std::min(next - 4 - 6, v.width - 6);
            out.labels.push_back({6.0f, static_cast<float>(label_y), static_cast<float>(room),
                                  changes[i].label, theme::kTextSecondary, theme::kTextCaption});
            continue;
        }
        add(out.rects, x, 2, 1, height - 3, theme::kConductor);
        add(out.rects, x - 2, height - 6, 5, 4, theme::kConductor);
        const double lx = x + 5;
        const double room = std::min(next - lx - 4, v.width - lx);
        if (room >= 12) {
            out.labels.push_back({static_cast<float>(lx), static_cast<float>(label_y),
                                  static_cast<float>(room), changes[i].label, theme::kText,
                                  theme::kTextCaption});
        }
    }
}

}  // namespace sonora::ui
