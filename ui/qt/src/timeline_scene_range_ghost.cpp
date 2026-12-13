// SPDX-License-Identifier: GPL-3.0-or-later
#include "timeline_scene_range_ghost.h"

#include <algorithm>

#include "model_access.h"
#include "range_targets.h"
#include "theme.h"

namespace sonora::ui {

namespace {

constexpr double kDash = 6.0;       // dash and gap of the outline, px
constexpr double kLine = 1.0;       // outline thickness, px

void add(Scene& out, double x, double y, double w, double h, uint32_t argb) {
    if (w <= 0 || h <= 0) return;
    out.rects.push_back({static_cast<float>(x), static_cast<float>(y), static_cast<float>(w),
                         static_cast<float>(h), argb});
}

void dashed_h(Scene& out, double x0, double x1, double y) {
    for (double x = x0; x < x1; x += 2 * kDash) add(out, x, y, std::min(kDash, x1 - x), kLine, theme::kAccent);
}

void dashed_v(Scene& out, double x, double y0, double y1) {
    for (double y = y0; y < y1; y += 2 * kDash) add(out, x, y, kLine, std::min(kDash, y1 - y), theme::kAccent);
}

}  // namespace

namespace {

void outline(Scene& out, double x0, double x1, double y0, double y1, bool copy) {
    add(out, x0, y0, x1 - x0, y1 - y0, theme::kSelectionFill);
    dashed_h(out, x0, x1, y0);
    dashed_h(out, x0, x1, y1 - kLine);
    dashed_v(out, x0, y0, y1);
    dashed_v(out, x1 - kLine, y0, y1);
    if (!copy) return;
    SceneLabel l;
    l.x = static_cast<float>(x0 + 4);
    l.y = static_cast<float>(y0 + 2);
    l.max_w = static_cast<float>(std::max(0.0, x1 - x0 - 8));
    l.text = "Copy";
    l.argb = theme::kText;
    out.labels.push_back(std::move(l));
}

}  // namespace

void draw_region_ghost(const model::Snapshot& s, const ViewState& v, const Drag& drag, Scene& out) {
    if (drag.kind != Drag::Kind::Move || drag.range || drag.mode != Drag::Mode::None ||
        !drag.moved || drag.row_to < 0) {
        return;
    }
    if (!drag.off_row() && !(drag.copy && drag.start != drag.orig_start)) return;
    if (v.row_hidden(drag.row_to)) return;
    const model::TrackEdit* t = nullptr;
    const model::Region* r = find_region(s, drag.region, &t);
    const model::Playlist* p = t != nullptr ? active_playlist(t) : nullptr;
    if (r == nullptr || p == nullptr) return;
    const model::Frames delta = drag.start - drag.orig_start;
    // The row's own top and height: open lanes below it are not covered.
    const double y0 = v.y_of_track(drag.row_to), y1 = y0 + v.row_h(drag.row_to);
    bool labelled = false;
    // Every piece of the clip's group or loop goes, so every one is outlined.
    for (const model::Region& m : p->regions) {
        if (m.id != r->id && (r->clip_group == 0 || m.clip_group != r->clip_group)) continue;
        const double x0 = std::max(0.0, v.x_of(m.position + delta));
        const double x1 = std::min(v.width, v.x_of(m.end() + delta));
        if (x1 <= x0) continue;
        outline(out, x0, x1, y0, y1, drag.copy && !labelled);
        labelled = labelled || drag.copy;
    }
}

void draw_range_ghost(const model::Snapshot& s, const ViewState& v, const Selection& sel,
                      const Drag& drag, Scene& out) {
    if (drag.kind != Drag::Kind::Move || !drag.range || !drag.moved || !sel.has_range()) return;
    const int rows = drag.row_to < 0 ? 0 : visible_steps(v, drag.track, drag.row_to);
    const model::Frames delta = drag.start - drag.orig_start;
    if (rows == 0 && delta == 0 && !drag.copy) return;
    const int n = static_cast<int>(s.edit->tracks.size());
    const double x0 = std::max(0.0, v.x_of(sel.start + delta));
    const double x1 = std::min(v.width, v.x_of(sel.end + delta));
    if (x1 <= x0) return;
    bool labelled = false;
    for (const int i : range_targets(sel, n)) {
        // Hidden rows are stepped over, as the drop does; none is drawn.
        const int d = visible_row(v, i, rows, n);
        if (d < 0 || v.row_hidden(d)) continue;
        const double y0 = v.y_of_track(d), y1 = v.y_of_track(d + 1);
        add(out, x0, y0, x1 - x0, y1 - y0, theme::kSelectionFill);
        dashed_h(out, x0, x1, y0);
        dashed_h(out, x0, x1, y1 - kLine);
        dashed_v(out, x0, y0, y1);
        dashed_v(out, x1 - kLine, y0, y1);
        if (drag.copy && !labelled) {
            SceneLabel l;
            l.x = static_cast<float>(x0 + 4);
            l.y = static_cast<float>(y0 + 2);
            l.max_w = static_cast<float>(std::max(0.0, x1 - x0 - 8));
            l.text = "Copy";
            l.argb = theme::kText;
            out.labels.push_back(std::move(l));
            labelled = true;
        }
    }
}

}  // namespace sonora::ui
