// SPDX-License-Identifier: GPL-3.0-or-later
//
// The clip gain line's value, and the line in the hand (ADR-0387 section 6).
#include <algorithm>
#include <cstdio>

#include "clip_gain_geometry.h"
#include "model_access.h"
#include "range_targets.h"
#include "timeline_scene_draw.h"

namespace sonora::ui::tl {

using namespace model;

namespace {

std::string db_label(double db) {
    char text[24];
    std::snprintf(text, sizeof text, "%+.1f dB", db);
    return text;
}

}  // namespace

void draw_gain_value(const Region& r, Frames offset, double x0, double cx0, double cx1,
                     const ClipGainArea& area, const ViewState& v, std::vector<SceneLabel>& out) {
    constexpr double kMinWidth = 64.0;
    if (!area.grips() || cx1 - cx0 < kMinWidth) return;
    const double db = clip_db_at(r, offset + static_cast<Frames>((cx0 - x0) * v.fpp));
    const double line = area.y_of(db);
    const double above = line - theme::kTextCaption - 3;
    out.push_back({static_cast<float>(cx0 + 4), static_cast<float>(above >= area.top ? above : line + 2),
                   static_cast<float>(cx1 - cx0 - 8), db_label(db), theme::kGainLine,
                   theme::kTextCaption});
}

void draw_gain_drag(const Snapshot& s, const ViewState& v, const Selection& sel, const Drag& drag,
                    Scene& out) {
    if (drag.kind != Drag::Kind::ClipGain || !drag.moved) return;
    const int n = static_cast<int>(s.edit->tracks.size());
    const std::vector<int> rows = drag.range ? range_targets(sel, n) : std::vector<int>{};
    const bool picks = sel.has_object(drag.region);
    for (int i = 0; i < n; ++i) {
        if (v.row_hidden(i)) continue;
        if (drag.range && std::find(rows.begin(), rows.end(), i) == rows.end()) continue;
        const Playlist* p = active_playlist(s.edit->tracks[static_cast<std::size_t>(i)].get());
        if (p == nullptr) continue;
        const ClipGainArea area = clip_gain_area(v.y_of_track(i), v.row_h(i));
        for (const Region& r : p->regions) {
            if (!drag.range && r.id != drag.region && !(picks && sel.has_object(r.id))) continue;
            const Frames a = drag.range ? std::max(sel.start, r.position) : r.position;
            const Frames b = drag.range ? std::min(sel.end, r.end()) : r.end();
            const double cx0 = std::max(0.0, v.x_of(a)), cx1 = std::min(v.width, v.x_of(b));
            if (cx1 <= cx0) continue;
            Region to = r;
            to.gain_db += drag.gain_db;
            draw_gain_line(to, r.source_offset, v.x_of(r.position), cx0, cx1, area.top, area.height,
                           v, theme::kAccent, out.rects);
            if (r.id != drag.region) continue;
            const Frames src = r.source_offset + (drag.press_frame - r.position);
            const double db = clip_db_at(to, src);
            constexpr double kW = 58.0, kH = 16.0;
            const double x = std::clamp(drag.press_x + 10, 0.0, std::max(0.0, v.width - kW));
            const double y = std::max(0.0, area.y_of(db) - kH - 4);
            add(out.rects, x, y, kW, kH, theme::kRaised);
            outline(out.rects, x, y, kW, kH, 1.0, theme::kAccent);
            out.labels.push_back({static_cast<float>(x + 5), static_cast<float>(y + 2),
                                  static_cast<float>(kW - 8), db_label(db), theme::kText,
                                  theme::kTextCaption});
        }
    }
}

}  // namespace sonora::ui::tl
