// SPDX-License-Identifier: GPL-3.0-or-later
//
// Markers, as Pro Tools' Memory Locations: add, clear, recall, and the
// marker ruler's hit test. Part of EditController (edit_controller.h).
#include <algorithm>
#include <cmath>
#include <set>

#include "bounce_range_markers.h"
#include "edit_controller.h"
#include "edit_controller_detail.h"
#include "marker_view_store.h"
#include "theme.h"

namespace sonora::ui {

using namespace model;

namespace {

std::string trimmed(const std::string& s) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; };
    std::size_t a = 0, b = s.size();
    while (a < b && space(s[a])) ++a;
    while (b > a && space(s[b - 1])) --b;
    return s.substr(a, b - a);
}

const Marker* find_marker(const MarkerList& list, Id id) {
    for (const Marker& m : list.markers) {
        if (m.id == id) return &m;
    }
    return nullptr;
}

}  // namespace

EditController::MarkerPlace EditController::marker_place(bool rolling, Frames playhead) const {
    if (rolling) return {std::max<Frames>(0, playhead), 0};
    if (sel_.has_range()) return {sel_.start, sel_.end - sel_.start};
    return {sel_.insertion, 0};
}

std::string EditController::next_marker_name() const {
    std::set<std::string> taken;
    for (const Marker& m : markers().markers) taken.insert(m.name);
    for (std::size_t n = 1;; ++n) {
        std::string name = "Marker " + std::to_string(n);
        if (taken.count(name) == 0) return name;
    }
}

bool EditController::add_marker(const std::string& name, MarkerPlace at, std::string& why) {
    std::string n = trimmed(name);
    if (n.empty()) n = next_marker_name();
    AddMarker op;
    op.marker.id = doc_.reserve_id();
    op.marker.position = at.position;
    op.marker.length = at.length;
    op.marker.name = std::move(n);
    return submit(op, why);
}

bool EditController::remove_marker(Id marker, std::string& why) {
    if (find_marker(markers(), marker) == nullptr) {
        why = "that marker is no longer in the session";
        return false;
    }
    const bool picked = selected_marker() == marker;
    if (!submit(RemoveMarker{marker}, why)) return false;
    if (picked) {
        // The range stays no longer: a second Delete would clear its audio.
        release_marker();
        sel_.start = sel_.end = sel_.insertion;
    }
    return true;
}

bool EditController::drag_marker(Id marker, double x, std::string& why) {
    const Marker* m = find_marker(markers(), marker);
    if (m == nullptr) {
        why = "that marker is no longer in the session";
        return false;
    }
    const Frames to = std::max<Frames>(0, snapped(view_.frame_at(x)));
    if (to == m->position) return true;
    const bool picked = selected_marker() == marker;
    if (!submit(MoveMarker{marker, to}, why)) return false;
    if (picked) select_marker_section(*find_marker(markers(), marker));
    return true;
}

void EditController::marker_section(const Marker& m, Frames& start, Frames& end) const {
    std::string unused;
    if (!bounce_marker_bounds(markers().markers, m.id, session_end(), start, end, unused)) {
        start = end = m.position;
    }
}

bool EditController::set_marker_range(Id marker, Frames start, Frames end, std::string& why) {
    const Marker* m = find_marker(markers(), marker);
    if (m == nullptr) {
        why = "that marker is no longer in the session";
        return false;
    }
    if (start < 0 || end < start) {
        why = "a marker's end must come after its start";
        return false;
    }
    if (start == m->position && end - start == m->length) return true;
    const bool picked = selected_marker() == marker;
    if (!submit(SetMarkerRange{marker, start, end - start}, why)) return false;
    if (picked) select_marker_section(*find_marker(markers(), marker));
    return true;
}

bool EditController::drag_marker_edge(Id marker, MarkerGrip grip, double x, std::string& why) {
    if (grip == MarkerGrip::Move) return drag_marker(marker, x, why);
    const Marker* m = find_marker(markers(), marker);
    if (m == nullptr) {
        why = "that marker is no longer in the session";
        return false;
    }
    const Frames to = std::max<Frames>(0, snapped(view_.frame_at(x)));
    Frames start = 0, end = 0;
    marker_section(*m, start, end);
    if (grip == MarkerGrip::Start) start = to;
    else end = to;
    if (end <= start) {
        why = "a marker's end must come after its start";
        return false;
    }
    return set_marker_range(marker, start, end, why);
}

bool EditController::marker_to_selection(Id marker, bool start, bool end, std::string& why) {
    const Marker* m = find_marker(markers(), marker);
    if (m == nullptr) {
        why = "that marker is no longer in the session";
        return false;
    }
    if (end && !sel_.has_range()) {
        why = "select a range in a track first";
        return false;
    }
    const Frames from = start ? (sel_.has_range() ? sel_.start : sel_.insertion) : m->position;
    Frames to = sel_.end;
    // A new start alone keeps the end where it is; a point stays a point.
    if (!end) to = m->length > 0 ? m->position + m->length : from;
    if (end && to <= from) {
        why = "the selection ends before the marker starts";
        return false;
    }
    return set_marker_range(marker, from, to, why);
}

Id EditController::selected_marker() const {
    const PickedMarker& p = picked_marker_;
    const bool same = p.id != kNoId && sel_.region == kNoId && sel_.objects.empty() &&
                      sel_.track == p.track && sel_.start == p.start && sel_.end == p.end;
    return same && find_marker(markers(), p.id) != nullptr ? p.id : kNoId;
}

void EditController::select_marker_section(const Marker& m) {
    Frames start = 0, end = 0;
    marker_section(m, start, end);
    if (sel_.track >= 0 && sel_.track < static_cast<int>(snapshot().edit->tracks.size())) {
        select_range(sel_.track, start, end, sel_.tracks);
    } else if (!snapshot().edit->tracks.empty()) {
        select_range(0, start, end);
    } else {
        sel_.region = kNoId;
        sel_.insertion = sel_.start = start;
        sel_.end = end;
    }
    picked_marker_ = {m.id, sel_.track, sel_.start, sel_.end};
}

bool EditController::recall_marker(Id marker, std::string& why) {
    const Marker* m = find_marker(markers(), marker);
    if (m == nullptr) {
        why = "that marker is no longer in the session";
        return false;
    }
    select_marker_section(*m);
    reveal(m->position);
    if (locate_) locate_(m->position);
    apply_marker_view(marker);
    return true;
}

void EditController::apply_marker_view(Id marker) {
    if (marker_views_ == nullptr) return;
    const MarkerView* v = marker_views_->find(snapshot().settings.session_id, marker);
    if (v == nullptr) return;
    if (v->recall_zoom && v->fpp > 0) {
        const double max_fpp = std::max(edit_detail::kMinFpp, snapshot().settings.sample_rate * 60.0);
        view_.fpp = std::clamp(v->fpp, edit_detail::kMinFpp, max_fpp);
        set_scroll(ViewCause::MarkerRecall, v->start);
        clamp_scroll(ViewCause::MarkerRecall);
        // The stored view may not hold the playhead the transport still names.
        if (nav_.rolling) nav_.follow_hold = ViewNav::kFollowHoldTicks;
    }
    if (v->recall_tracks) {
        if (v->track_height > 0) set_track_height(v->track_height);
        if (hide_tracks_) {
            // A track deleted since the view was stored is skipped, not an error.
            std::vector<std::uint64_t> alive;
            for (const auto& t : snapshot().edit->tracks) {
                if (std::find(v->hidden.begin(), v->hidden.end(), t->id) != v->hidden.end()) {
                    alive.push_back(t->id);
                }
            }
            hide_tracks_(alive);
        }
    }
}

bool EditController::marker_has_view(Id marker) const {
    return marker_views_ != nullptr &&
           marker_views_->find(snapshot().settings.session_id, marker) != nullptr;
}

void EditController::prune_marker_views() {
    if (marker_views_ == nullptr) return;
    std::set<std::uint64_t> live;
    for (const Marker& m : markers().markers) live.insert(m.id);
    marker_views_->prune(snapshot().settings.session_id, live);
}

bool EditController::store_marker_view(Id marker, std::string& why) {
    if (find_marker(markers(), marker) == nullptr) {
        why = "that marker is no longer in the session";
        return false;
    }
    if (marker_views_ == nullptr) {
        why = "marker views are not available";
        return false;
    }
    MarkerView v;
    v.fpp = view_.fpp;
    v.start = view_.scroll;
    v.track_height = view_.track_height;
    const ViewState& rows = view();
    const auto& ts = snapshot().edit->tracks;
    for (std::size_t i = 0; i < ts.size(); ++i) {
        if (rows.row_hidden(static_cast<int>(i))) v.hidden.push_back(ts[i]->id);
    }
    marker_views_->store(snapshot().settings.session_id, marker, std::move(v));
    prune_marker_views();
    return true;
}

bool EditController::clear_marker_view(Id marker, std::string& why) {
    if (marker_views_ == nullptr ||
        !marker_views_->clear(snapshot().settings.session_id, marker)) {
        why = "that marker has no stored view";
        return false;
    }
    prune_marker_views();
    return true;
}

bool EditController::set_marker_view_part(Id marker, bool zoom, bool on, std::string& why) {
    const std::string& sid = snapshot().settings.session_id;
    const bool ok = marker_views_ != nullptr &&
                    (zoom ? marker_views_->setRecallZoom(sid, marker, on)
                          : marker_views_->setRecallTracks(sid, marker, on));
    if (!ok) why = "store the view first: this marker has none";
    return ok;
}

void EditController::locate_to(Frames frame) {
    sel_.region = kNoId;
    sel_.insertion = sel_.start = sel_.end = std::max<Frames>(0, frame);
    reveal(sel_.insertion);
    if (locate_) locate_(sel_.insertion);
}

void EditController::reveal(Frames frame) {
    if (view_.width <= 0) return;
    const double x = view_.x_of(frame);
    if (x < 0 || x > view_.width - 16) {
        set_scroll(ViewCause::Reveal, static_cast<double>(frame) - view_.width * 0.1 * view_.fpp);
        clamp_scroll(ViewCause::Reveal);
        // The transport still reports the old playhead for a tick or two.
        if (nav_.rolling) nav_.follow_hold = ViewNav::kFollowHoldTicks;
    }
}

EditController::MarkerHit EditController::marker_hit(double x, double y, double height) const {
    const double slop = theme::kMarkerHitSlop + 2;
    const bool lower = height > 0 && y >= height * 0.5;
    const Id picked = selected_marker();
    for (const Marker& m : markers().markers) {
        // A point marker has an end to drag only while its section shows.
        if (m.length <= 0 && m.id != picked) continue;
        Frames start = 0, end = 0;
        marker_section(m, start, end);
        if (end <= start) continue;
        // The flags fill the upper half; the edges are taken below them.
        if (lower && std::abs(x - view_.x_of(end)) <= slop) return {m.id, MarkerGrip::End};
        if (lower && m.length > 0 && std::abs(x - view_.x_of(start)) <= slop) {
            return {m.id, MarkerGrip::Start};
        }
    }
    return {marker_at(x), MarkerGrip::Move};
}

Id EditController::marker_at(double x) const {
    Id best = kNoId;
    double best_d = 0;
    for (const Marker& m : markers().markers) {
        const double mx = view_.x_of(m.position);
        if (x < mx - theme::kMarkerHitSlop || x >= mx + theme::kMarkerFlagWidth + theme::kMarkerHitSlop) {
            continue;
        }
        const double d = std::abs(x - mx);
        if (best == kNoId || d < best_d) {
            best = m.id;
            best_d = d;
        }
    }
    if (best != kNoId) return best;
    // Over no flag: the shortest selection marker whose bar is under x.
    Frames shortest = 0;
    for (const Marker& m : markers().markers) {
        if (m.length <= 0) continue;
        if (x < view_.x_of(m.position) || x >= view_.x_of(m.position + m.length)) continue;
        if (best == kNoId || m.length < shortest) {
            best = m.id;
            shortest = m.length;
        }
    }
    return best;
}

}  // namespace sonora::ui
