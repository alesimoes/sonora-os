// SPDX-License-Identifier: GPL-3.0-or-later
#include "timeline_scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "missing_hatch.h"
#include "range_targets.h"
#include "sample_scene.h"
#include "sonora/model/comping.h"
#include "theme.h"
#include "timeline_scene_autolane.h"
#include "timeline_scene_draw.h"
#include "timeline_scene_range_ghost.h"

namespace sonora::ui {

using namespace model;

using namespace tl;

namespace {

constexpr double kTwoLaneMinHeight = 40.0;  // a stereo waveform splits from here

// One region at [pos, pos + len) reading its source from `offset`, drawn on
// lane `lane_y`, with the fades `fades` says are heard. `ghost` draws it
// translucent (a drag's origin).
void draw_region(const Region& r, Frames pos, Frames len, Frames offset, const RegionFades& fades,
                 double lane_y, const ViewState& v, uint32_t palette, bool selected, bool ghost,
                 const WaveInput& peaks, Scene& out, const std::string* origin = nullptr,
                 const SampleSource* samples = nullptr) {
    const double x0 = v.x_of(pos), x1 = v.x_of(pos + len);
    if (x1 < 0 || x0 > v.width) return;
    const double cx0 = std::max(0.0, x0), cx1 = std::min(v.width, x1);
    const double y = lane_y + kLaneInset;
    const double h = v.track_height - 2 * kLaneInset;
    const uint8_t alpha = ghost ? 90 : 255;

    const uint32_t body = r.mute       ? theme::region_muted(palette)
                          : selected   ? theme::region_body_selected(palette)
                                       : theme::region_body(palette);
    add(out.rects, cx0, y, cx1 - cx0, h, with_alpha(body, alpha));
    const double band = std::min<double>(theme::kRegionNameBand, h / 3);
    add(out.rects, cx0, y, cx1 - cx0, band, with_alpha(theme::region_name_band(palette), alpha));

    // The overview: one min/max column per pixel, centred in the area under
    // the name band, at the operator's vertical zoom.
    const double wy = y + band + 1, wh = h - band - 2;
    const int first_px = static_cast<int>(std::floor(cx0));
    const int count = static_cast<int>(std::ceil(cx1)) - first_px;
    if (sample_view_on(v, samples) && !ghost && wh > 2) {
        // At sample zoom the samples themselves, not an overview interpolated
        // between 256-frame buckets (ADR-0096 §3).
        // Drawn over the body with the decor, not in the waves: a few
        // columns read from memory, and its "loading" label is a label.
        into_top(out, [&](Scene& top) {
            draw_sample_curve(r, offset, x0, cx0, cx1, lane_y, v,
                              r.mute ? theme::kTextTertiary : theme::region_wave(palette),
                              *samples, top);
        });
    } else if (peaks.waves && count > 0 && wh > 2 && !r.channels.empty()) {
        // A stereo region from Medium height is two lanes, left over right,
        // so a one-sided take shows; shorter, one lane as before.
        const bool two = r.channels.size() >= 2 && wh >= kTwoLaneMinHeight;
        const double lane_h = two ? (wh - 1) / 2 : wh;
        draw_wave_lane(r, 0, offset, x0, cx0, cx1, wy, lane_h, v, palette, alpha, peaks.peaks,
                       out);
        if (two) {
            draw_wave_lane(r, 1, offset, x0, cx0, cx1, wy + lane_h + 1, lane_h, v, palette, alpha,
                           peaks.peaks, out);
        }
    }
    // A trim in the hand can leave fades longer than the region; they are
    // drawn as they would fit.
    const Frames in = std::clamp<Frames>(fades.in, 0, len);
    const Frames fade_out = std::clamp<Frames>(fades.out, 0, len - in);
    if (!r.mute && wh > 2) {
        const uint32_t line = with_alpha(theme::kFadeLine, alpha);
        const uint32_t shade = ghost ? 0u : theme::kFadeShade;
        if (in > 0) {
            draw_fade_curve(x0, v.x_of(pos + in), true, fades.in_shape, cx0, cx1, wy, wh, line,
                            shade, out.top, v.dpr);
        }
        if (fade_out > 0) {
            draw_fade_curve(v.x_of(pos + len - fade_out), x1, false, fades.out_shape, cx0, cx1, wy,
                            wh, line, shade, out.top, v.dpr);
        }
    }
    // The clip gain line: on every clip in the view that shows them, else on
    // a region that has one or a level of its own.
    const bool changed = r.gain_db != 0.0f || !r.gain_line.empty();
    if (!r.mute && !ghost && (v.gain_lines || changed)) {
        draw_gain_line(r, offset, x0, cx0, cx1, wy, wh, v,
                       changed ? theme::kGainLine : with_alpha(theme::kGainLine, 150), out.top);
        if (v.gain_lines) {
            draw_gain_value(r, offset, x0, cx0, cx1, ClipGainArea{wy, wh}, v, out.labels);
        }
    }
    if (r.clip_group != 0) {
        add(out.top, cx0, y + h - 3, cx1 - cx0, 3,
            with_alpha(r.loop != 0 ? theme::kClipLoop : theme::kClipGroup, alpha));
    }
    if (region_is_missing(r, v.missing_sources)) {
        // The label's width as drawn below: about 0.55 em a character.
        const double label_w = static_cast<double>(r.name.size()) * theme::kTextCaption * 0.55;
        into_top(out, [&](Scene& top) { draw_missing_hatch(cx0, cx1, y, h, band, label_w, top); });
    }
    if (selected && !ghost) outline(out.top, cx0, y, cx1 - cx0, h, 1.5, theme::kRegionSelectedOutline);
    if (origin != nullptr && x0 >= 0) add(out.top, x0, y, 3, h, theme::kAccent);
    if (!ghost && x1 - x0 > 24) {
        // A level of its own is part of the name, as Pro Tools' clip name shows it.
        // A piece of the comp says which take lane it was swiped from, and a
        // piece still named for its take says that once.
        const bool named_for_take = origin != nullptr && r.name == *origin;
        std::string label = named_for_take ? std::string() : r.name;
        if (r.loop != 0) label += "  loop " + std::to_string(r.loop);
        if (r.gain_db != 0.0f) {
            char gain[24];
            std::snprintf(gain, sizeof gain, "  %+.1f dB", static_cast<double>(r.gain_db));
            label += gain;
        }
        if (origin != nullptr) label += std::string(label.empty() ? "" : "  ") + "← " + *origin;
        out.labels.push_back({static_cast<float>(cx0 + 4), static_cast<float>(y),
                              static_cast<float>(cx1 - cx0 - 8), label, theme::kText,
                              theme::kTextCaption});
    }
}

// Each crossfade on `p` as the engine plays it: over [cut - before, cut +
// after), the left region falling and the right one rising, in a box that
// marks the span both sound in.
void draw_crossfades(const Playlist& p, double lane_y, const ViewState& v, Scene& out) {
    double wy = 0, wh = 0;
    wave_area(lane_y, v, wy, wh);
    const double y = lane_y + kLaneInset;
    const double h = v.track_height - 2 * kLaneInset;
    for (const Crossfade& x : p.crossfades) {
        Frames cut = -1;
        for (const Region& r : p.regions) {
            if (r.id == x.right) cut = r.position;
        }
        if (cut < 0) continue;
        Frames before = 0, after = 0;
        crossfade_extent(x, before, after);
        const double fx0 = v.x_of(cut - before), fx1 = v.x_of(cut + after);
        if (fx1 < 0 || fx0 > v.width) continue;
        const double cx0 = std::max(0.0, fx0), cx1 = std::min(v.width, fx1);
        add(out.top, cx0, y, cx1 - cx0, h, theme::kCrossfadeFill);
        outline(out.top, cx0, y, cx1 - cx0, h, 1.0, theme::kCrossfadeEdge);
        draw_fade_curve(fx0, fx1, false, x.shape, cx0, cx1, wy, wh, theme::kFadeLine, 0, out.top, v.dpr);
        draw_fade_curve(fx0, fx1, true, x.shape, cx0, cx1, wy, wh, theme::kFadeLine, 0, out.top, v.dpr);
    }
}


// The pieces of the comp that came from a take lane are tinted on that lane,
// so the lanes show what is kept.
constexpr uint32_t kCompInUse = 0x3d3fc1b0;
constexpr uint32_t kLaneSwipe = 0x553fc1b0;

// Track `i`'s take lanes under its row (ADR-0031 §1): each playlist but the
// active one, its regions as the comp's are drawn, a lane at a time. The
// comp's own pieces are matched to their lane with comp_origin (§4), so a
// trim that keeps the audio where it was keeps the tint.
void draw_take_lanes(const TrackEdit& t, int i, const ViewState& v, const Drag& drag,
                     const EditController::LaneSelection& lane_sel, const WaveInput& peaks,
                     Scene& out) {
    const Playlist* main = audio_playlist(t, t.active_playlist);
    const std::vector<Id> lanes = take_lanes_of(t);
    ViewState lv = v;
    lv.track_height = v.comp_lane_height;
    lv.gain_lines = false;   // a take has no grip: its gain is set on the comp
    std::vector<Id> origins;
    if (main != nullptr) {
        for (const Region& m : main->regions) origins.push_back(comp_origin(t, m, t.active_playlist));
    }
    for (std::size_t k = 0; k < lanes.size(); ++k) {
        const Playlist* lane = audio_playlist(t, lanes[k]);
        const double y = v.y_of_complane(i, static_cast<int>(k));
        if (lane == nullptr || y + v.comp_lane_height < 0 || y > v.height) continue;
        add(out.rects, 0, y, v.width, v.comp_lane_height, theme::kSunken);
        add(out.rects, 0, y + v.comp_lane_height - 1, v.width, 1, theme::kBorderSubtle);
        const uint32_t palette =
            theme::region_colour(t.colour);
        for (const Region& r : lane->regions) {
            draw_region(r, r.position, r.length, r.source_offset, region_fades(*lane, r), y, lv,
                        r.colour == model::kTrackColour ? palette : theme::region_colour(r.colour),
                        false, false, peaks, out);
        }
        draw_crossfades(*lane, y, lv, out);
        if (main != nullptr) {
            for (std::size_t m = 0; m < main->regions.size(); ++m) {
                if (origins[m] != lane->id) continue;
                const Region& r = main->regions[m];
                const double x0 = std::max(0.0, v.x_of(r.position));
                const double x1 = std::min(v.width, v.x_of(r.end()));
                add(out.top, x0, y, x1 - x0, v.comp_lane_height, kCompInUse);
                add(out.top, x0, y, x1 - x0, 2, theme::kAccent);
            }
        }
        const bool mine = lane_sel.valid() && lane_sel.track == i && lane_sel.lane == lane->id;
        Frames a = lane_sel.start, b = lane_sel.end;
        bool shown = mine;
        if (drag.kind == Drag::Kind::Swipe && drag.moved && drag.track == i && drag.lane == lane->id) {
            a = drag.start;
            b = drag.end;
            shown = b > a;
        }
        if (shown) {
            const double x0 = std::max(0.0, v.x_of(a)), x1 = std::min(v.width, v.x_of(b));
            add(out.top, x0, y, x1 - x0, v.comp_lane_height, kLaneSwipe);
            outline(out.top, x0, y, x1 - x0, v.comp_lane_height, 1.5, theme::kAccent);
        }
    }
}

}  // namespace

void build_timeline_scene(const Snapshot& s, const ViewState& v, const Selection& sel,
                          const Drag& drag, bool grid_lines, GridValue grid,
                          const PeakSource& peak_source, Scene& out,
                          const EditController::LaneSelection& lane_sel,
                          const SampleSource* samples, bool hide_drag_lane, bool waves) {
    if (waves) out.clear();
    else out.clear_decor();
    const WaveInput peaks{peak_source, waves};
    if (v.width <= 0 || v.height <= 0) return;
    const auto& tracks = s.edit->tracks;

    // Lanes.
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        const double y = v.y_of_track(static_cast<int>(i));
        if (v.y_of_track(static_cast<int>(i) + 1) < 0 || y > v.height) continue;
        const double row_h = v.row_h(static_cast<int>(i));
        if (row_h <= 0) continue;  // hidden (ADR-0106)
        add(out.rects, 0, y, v.width, row_h, i % 2 ? theme::kLaneB : theme::kLaneA);
        add(out.rects, 0, y + row_h - 1, v.width, 1, theme::kBorderSubtle);
        if (!v.autolanes_open(static_cast<int>(i))) continue;
        for (int l = 0; l < kLaneCount; ++l) {
            const double top = v.y_of_autolane(static_cast<int>(i), l);
            add(out.rects, 0, top, v.width, v.autolane_height, theme::kSunken);
            add(out.rects, 0, top + v.autolane_height - 1, v.width, 1, theme::kBorderSubtle);
        }
    }

    // Grid: bar lines always, faintly; the grid value's lines in Grid mode.
    // Both follow the tempo map, as the Bars|Beats ruler above them does.
    {
        static thread_local std::vector<GridLine> lines;
        const double a = v.scroll, b = v.scroll + v.width * v.fpp;
        sonora::ui::grid_lines(a, b, grid, !grid_lines, s.settings, lines);
        // Lines closer than 4 px are noise, not a grid. Where the grid
        // itself is that dense (every gap around a line is under 4 px), none
        // of it is drawn. A single short gap, such as a bar a meter change
        // cut to a sliver, drops only the line that crowds the one before it,
        // as the ruler does with its labels.
        const auto gap = [&](std::size_t i) {
            return (lines[i].frame - lines[i - 1].frame) / v.fpp;
        };
        const bool capped = lines.size() >= 4096;
        double drawn = -HUGE_VAL;
        for (std::size_t i = 0; !capped && i < lines.size(); ++i) {
            const bool tight_before = i > 0 && gap(i) < 4.0;
            const bool tight_after = i + 1 < lines.size() && gap(i + 1) < 4.0;
            const bool in_dense_run =
                (tight_before || i == 0) && (tight_after || i + 1 == lines.size()) &&
                (tight_before || tight_after);
            const double px = (lines[i].frame - v.scroll) / v.fpp;
            if (in_dense_run || px - drawn < 4.0) continue;
            drawn = px;
            const GridLine& l = lines[i];
            const uint32_t c = grid_lines ? (l.bar ? theme::kGridBar : theme::kGridBeat)
                                          : theme::kGridBeat;
            add(out.rects, std::floor((l.frame - v.scroll) / v.fpp), 0, 1, v.height, c);
        }
    }

    // Regions. Each track is drawn with a view whose row is its own height.
    ViewState row_view = v;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (v.row_hidden(static_cast<int>(i))) continue;
        row_view.track_height = v.row_h(static_cast<int>(i));
        const ViewState& v = row_view;
        const double y = v.y_of_track(static_cast<int>(i));
        if (y + v.track_height < 0 || y > v.height) continue;
        const Playlist* p = active_playlist(tracks[i].get());
        if (p == nullptr) continue;
        // Each region's own colour, else its track's (ADR-0023, update of
        // 2026-11-02): stored, so a moved track keeps it.
        const TrackEdit& owner = *tracks[i];
        const auto colour_of = [&](const Region& r) {
            return theme::region_colour(r.colour == model::kTrackColour ? owner.colour
                                                                         : r.colour);
        };
        // A trim in the hand: the playlist as the drop will leave it, so a
        // neighbour the edge runs into is seen to be overwritten before the
        // button comes up.
        if (const Playlist* preview = drag.moved ? drag.preview_of(p->id) : nullptr) {
            for (const Region& r : preview->regions) {
                draw_region(r, r.position, r.length, r.source_offset,
                            region_fades(*preview, r), y, v, colour_of(r), drag.holds(r.id),
                            false, peaks, out);
            }
            draw_crossfades(*preview, y, v, out);
            continue;
        }
        // What the hand holds is drawn over everything else on the lane, each
        // region whole (body, waveform, decor) and one after another, so a
        // moved copy covers its origin's waveform (ADR-0377 §1).
        const WaveInput held{peaks.peaks, true};
        const auto hold = [&](const Region& r, Frames at, Frames len, Frames offset,
                              const RegionFades& f, bool lit, bool ghost) {
            lifted(out, [&](Scene& top) {
                draw_region(r, at, len, offset, f, y, v, colour_of(r), lit, ghost, held, top);
            });
        };
        for (const Region& r : p->regions) {
            // The Pencil leaves its clip where it is; its stroke is drawn over it.
            const bool dragged =
                drag.moved && drag.holds(r.id) && drag.kind != Drag::Kind::Pencil &&
                drag.kind != Drag::Kind::Crossfade && drag.kind != Drag::Kind::ClipGain &&
                drag.mode != Drag::Mode::Separate;
            const bool selected = sel.region == r.id;
            RegionFades fades = region_fades(*p, r);
            if (drag.moved && drag.mode == Drag::Mode::Separate && drag.kind == Drag::Kind::Move &&
                drag.region == r.id) {
                // The Separation grabber's carry: what stays behind on each
                // side, and the piece where it would land.
                const auto part = [&](Frames pos, Frames from, Frames len, RegionFades f, bool lit) {
                    if (len > 0) hold(r, pos, len, r.source_offset + (from - r.position), f, lit, false);
                };
                RegionFades head = fades, tail = fades;
                head.out = 0;
                head.out_crossfade = nullptr;
                tail.in = 0;
                tail.in_crossfade = nullptr;
                part(r.position, r.position, drag.orig_start - r.position, head, false);
                part(drag.orig_end, drag.orig_end, r.end() - drag.orig_end, tail, false);
                part(drag.start, drag.orig_start, drag.orig_end - drag.orig_start, RegionFades{},
                     true);
                continue;
            }
            if (!dragged && sel.has_object(r.id)) {
                // The picked clips, and while their drag runs, where each
                // will land.
                if (drag.mode == Drag::Mode::Object && drag.moved) {
                    hold(r, r.position, r.length, r.source_offset, fades, true, true);
                    // Bound for another track, they are outlined there.
                    if (!drag.off_row()) {
                        hold(r, r.position + (drag.start - drag.orig_start), r.length,
                             r.source_offset, fades, true, false);
                    }
                } else {
                    draw_region(r, r.position, r.length, r.source_offset, fades, y, v,
                                colour_of(r), true, false, peaks, out);
                }
                continue;
            }
            if (!dragged) {
                // With the lanes shown, a piece swiped in says from which.
                std::string tag;
                if (v.lanes_shown(static_cast<int>(i)) > 0) {
                    const Id from = comp_origin(owner, r, owner.active_playlist);
                    if (const Playlist* lane = from != 0 ? audio_playlist(owner, from) : nullptr) {
                        tag = lane->name;
                    }
                }
                draw_region(r, r.position, r.length, r.source_offset, fades, y, v, colour_of(r),
                            selected, false, peaks, out, tag.empty() ? nullptr : &tag, samples);
                if (selected) {
                    // The loop handle: a tab in the bottom-right corner.
                    const double hx = v.x_of(r.end());
                    const double hw = std::min(10.0, (hx - v.x_of(r.position)) / 4);
                    add(out.top, hx - hw - 1, y + v.track_height - kLaneInset - 8, hw, 6,
                        theme::kClipLoop);
                }
                continue;
            }
            switch (drag.kind) {
                case Drag::Kind::Move:
                    hold(r, r.position, r.length, r.source_offset, fades, false, true);
                    // Bound for another track, it is drawn there (draw_region_ghost).
                    if (drag.off_row()) break;
                    hold(r, drag.start, r.length, r.source_offset, fades, true, false);
                    break;
                case Drag::Kind::Loop:
                    hold(r, r.position, r.length, r.source_offset, fades, true, false);
                    for (int k = 1; k <= drag.loops; ++k) {
                        hold(r, drag.end + r.length * (k - 1), r.length, r.source_offset, fades,
                             false, true);
                    }
                    break;
                case Drag::Kind::FadeIn:
                case Drag::Kind::FadeOut:
                    // The fade in the hand, as the drop will set it.
                    (drag.kind == Drag::Kind::FadeIn ? fades.in : fades.out) = drag.fade;
                    hold(r, r.position, r.length, r.source_offset, fades, true, false);
                    break;
                default:
                    hold(r, drag.start, drag.end - drag.start,
                         r.source_offset + (drag.start - r.position), fades, true, false);
                    break;
            }
        }
        draw_crossfades(*p, y, v, out);
    }
    into_top(out, [&](Scene& top) { draw_pencil_preview(s, v, drag, top); });

    // Take lanes, under each track that shows them.
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (v.lanes_shown(static_cast<int>(i)) == 0) continue;
        draw_take_lanes(*tracks[i], static_cast<int>(i), v, drag, lane_sel, peaks, out);
    }

    // Automation lanes, over the grid and under the range.
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (!v.autolanes_open(static_cast<int>(i))) continue;
        const double y = v.y_of_track(static_cast<int>(i));
        if (v.y_of_track(static_cast<int>(i) + 1) < 0 || y > v.height) continue;
        for (int l = 0; l < kLaneCount; ++l) {
            if (hide_drag_lane && lane_drag_active(drag) && drag.track == static_cast<int>(i) &&
                drag.autolane == l) {
                continue;
            }
            draw_autolane(s, *tracks[i], static_cast<int>(i), l, v, sel, drag, out);
        }
    }

    // A time range on the selected tracks, or the one being dragged out.
    Frames ra = sel.start, rb = sel.end;
    int rt = sel.track, rn = sel.tracks;
    // A crossfade drag shows the range it will make, as a range drag does.
    const bool dragged_out =
        (drag.kind == Drag::Kind::Range || drag.kind == Drag::Kind::Crossfade) && drag.moved;
    if (dragged_out) {
        ra = drag.start;
        rb = drag.end;
        rt = std::min(drag.track, drag.track_end);
        rn = std::abs(drag.track_end - drag.track) + 1;
    }
    // A range on an automation lane is drawn on the lane, not across the row.
    const bool on_lane = drag.kind == Drag::Kind::Range && drag.moved ? drag.autolane >= 0
                                                                     : sel.autolane >= 0;
    if (rb > ra && rt >= 0 && sel.region == kNoId && !on_lane) {
        const double x0 = std::max(0.0, v.x_of(ra)), x1 = std::min(v.width, v.x_of(rb));
        const auto band = [&](int first, int count) {
            add(out.top, x0, v.y_of_track(first), x1 - x0,
                v.y_of_track(first + count) - v.y_of_track(first), theme::kSelectionFill);
        };
        // One band over a run: the range is one selection, not one per track.
        // Tracks picked apart get a band each, so what is lit is what is edited.
        const std::vector<int> rows =
            dragged_out ? drag.rows : range_targets(sel, static_cast<int>(tracks.size()));
        const int count = static_cast<int>(rows.size());
        if (count > 1 && rows.back() - rows.front() + 1 != count) {
            for (const int row : rows) band(row, 1);
        } else if (count > 0) {
            band(rows.front(), count);
        } else {
            band(rt, rn);
        }
    }
    // Over every clip, the destination's included (ADR-0368, ADR-0375).
    into_top(out, [&](Scene& top) {
        draw_range_ghost(s, v, sel, drag, top);
        draw_region_ghost(s, v, sel, drag, top);
        draw_gain_drag(s, v, sel, drag, top);
    });
}

void build_timeline_overlay(const ViewState& v, const Selection& sel, const TransportOverlay& t,
                            std::vector<SceneRect>& out, const LiveTake* live) {
    out.clear();
    if (v.width <= 0 || v.height <= 0) return;
    if (live != nullptr) draw_live_take(*live, v, out);
    if (t.rolling) {
        const double x = std::floor(v.x_of(t.playhead));
        if (x >= -1 && x <= v.width) {
            add(out, x - 0.5, 0, 2, v.height, t.recording ? theme::kRecord : theme::kPlayhead);
        }
        return;
    }
    const double x = std::floor(v.x_of(sel.insertion));
    if (x >= 0 && x <= v.width) add(out, x, 0, 1, v.height, theme::kAccent);
}

const SceneRect* rect_at(const Scene& scene, float x, float y) {
    if (const SceneRect* r = rect_at(scene.top, x, y)) return r;
    if (const SceneRect* r = rect_at(scene.waves, x, y)) return r;
    return rect_at(scene.rects, x, y);
}

const SceneRect* rect_at(const std::vector<SceneRect>& rects, float x, float y) {
    for (auto it = rects.rbegin(); it != rects.rend(); ++it) {
        if (x >= it->x && x < it->x + it->w && y >= it->y && y < it->y + it->h) return &*it;
    }
    return nullptr;
}

}  // namespace sonora::ui
