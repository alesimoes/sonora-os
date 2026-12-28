// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit window's behaviour, without the window: edit modes, tools, zoom
// and scroll, selection, and turning a key or a mouse gesture into an
// operation on the TimelineDocument. No Qt, so every one of those can be
// tested by calling it, which is what test_edit does.
//
// The workflow is Pro Tools' (ADR-0004: reproduced deliberately, never its
// code): F1-F4 edit modes, the Smart Tool's zones, separate at the insertion
// point, trim to the insertion point, Grid snapping the region start.
//
// What is interface state and what is model state (ADR-0007 §5): the view
// (zoom, scroll, waveform scale), the tool, the mode and the selection are
// how the operator looks at the session, and live here. Regions, and mix,
// live in the document, and change only through submit().
//
// A gesture that cannot be done whole is refused by name, never half done:
// on several selected tracks every track is planned first, and one that
// refuses (a MIDI track, a grouped clip under Shuffle) leaves them all as
// they were. Shuffle moves every later region when one changes length, and
// a Shuffle that moved only one would be a mode that lies about what it did.
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "automation_edit.h"
#include "lane_scale.h"
#include "sonora/model/arrangement.h"
#include "edit_automation_dip.h"
#include "edit_view_scroll.h"
#include "edit_clipboard.h"
#include "edit_drag.h"
#include "edit_selection.h"
#include "group_scope.h"
#include "hw_outputs.h"
#include "nudge_controller.h"
#include "peak_source.h"
#include "sample_view.h"
#include "strip_silence.h"
#include "time_format.h"
#include "tool_modes.h"
#include "timeline_document.h"
#include "track_row_geometry.h"

namespace sonora::ui {

enum class EditMode { Shuffle, Slip, Spot, Grid };
// Zoomer and Scrubber are view tools (ADR-0158, ADR-0219): they move the
// view or the playhead and never touch the session, so they leave no undo step.
enum class Tool { Smart, Trim, Select, Grab, Pencil, Zoomer, Scrubber };

const char* edit_mode_name(EditMode m);
const char* tool_name(Tool t);

// Between an automation lane's edges and the highest and lowest value it
// draws, so a point at either end is not clipped.
constexpr double kAutolaneInset = 5.0;

struct ViewState {
    double fpp = 1200.0;    // frames per pixel: 40 px a second at 48 kHz
    double scroll = 0.0;    // timeline frame at the left edge
    double scroll_y = 0.0;  // pixels of track lanes above the top edge
    double width = 0.0;     // the track area, in pixels
    double height = 0.0;
    double track_height = 72.0;
    float wave_scale = 1.0f;  // vertical zoom of the waveforms
    // Device pixels per logical pixel (ADR-0377 §3): waveforms and curves are
    // drawn one column per device pixel. Set by the window, never by an edit.
    double dpr = 1.0;
    // Sources the engine cannot open (ADR-0301): their clips are drawn
    // hatched with the name struck, as they play silence. Not owned; null
    // when none is known.
    const std::set<model::Id>* missing_sources = nullptr;
    // Automation lanes (ADR-0027) disclosed under a track make its row
    // taller; "lane" elsewhere in this file is a track's row. `tops[i]` is
    // track i's top in row pixels and `tops[n]` the end of the last; empty
    // when no track discloses lanes, and every track is then `track_height`
    // tall. `open[i]` says track i shows its lanes.
    static constexpr double kAutolaneBaseHeight = 56.0;  // at wave_scale 1
    double autolane_height = kAutolaneBaseHeight;
    // The window each automation lane shows (ADR-0364), by track id and lane;
    // the controller seeds and changes it, a lane not in it reads as the
    // default window around 0.
    std::map<std::pair<model::Id, int>, LaneScale> lane_scales;
    // The clip gain line, its value and its grip on every clip (ADR-0387);
    // off, only a clip whose gain was changed shows its line.
    bool gain_lines = false;
    LaneScale lane_scale(model::Id track, int lane) const {
        const auto it = lane_scales.find({track, lane});
        return it != lane_scales.end() ? it->second : LaneScale::opened(lane_param(lane), 0.0f);
    }
    std::vector<double> tops;
    std::vector<std::uint8_t> open;
    // Each track's own row, apart from its lanes (ADR-0106): empty while
    // every row is `track_height`, 0 for a hidden track.
    std::vector<double> heights;
    double row_h(int index) const {
        return index >= 0 && static_cast<std::size_t>(index) < heights.size()
                   ? heights[static_cast<std::size_t>(index)]
                   : track_height;
    }
    bool row_hidden(int index) const { return row_h(index) <= 0.0; }
    // Take lanes (ADR-0031 §1, ADR-0049): a track's other playlists shown
    // under its row, below its automation lanes, each `comp_lane_height`
    // tall. `lanes[i]` is how many track i shows; empty when none does.
    static constexpr double kCompLaneBaseHeight = 46.0;  // at wave_scale 1
    double comp_lane_height = kCompLaneBaseHeight;
    std::vector<std::uint8_t> lanes;
    int lanes_shown(int index) const {
        return index >= 0 && static_cast<std::size_t>(index) < lanes.size() ? lanes[index] : 0;
    }
    // The top of take lane `lane` (0 first) under track `index`.
    double y_of_complane(int index, int lane) const {
        return y_of_track(index) + row_h(index) +
               (autolanes_open(index) ? kLaneCount * autolane_height : 0.0) +
               lane * comp_lane_height;
    }
    // The take lane under pixel `y`, -1 over the track's own row or its
    // automation lanes.
    int complane_at(int index, double y) const {
        const int n = lanes_shown(index);
        if (n == 0) return -1;
        const double rel = y - y_of_complane(index, 0);
        if (rel < 0) return -1;
        return std::min(n - 1, static_cast<int>(rel / comp_lane_height));
    }

    double x_of(model::Frames f) const { return (static_cast<double>(f) - scroll) / fpp; }
    model::Frames frame_at(double x) const;
    double y_of_track(int index) const;
    int track_at(double y) const;  // -1 above or below the lanes is the caller's check
    bool autolanes_open(int index) const {
        return index >= 0 && static_cast<std::size_t>(index) < open.size() && open[index] != 0;
    }
    // The top of automation lane `lane` (0 .. kLaneCount - 1) under track `index`.
    double y_of_autolane(int index, int lane) const {
        return y_of_track(index) + row_h(index) + lane * autolane_height;
    }
    // The automation lane under pixel `y` of track `index`'s block: -1 over
    // the track's own row.
    int autolane_at(int index, double y) const;
    // A lane position (0 bottom to 1 top, automation_edit.h) as a y in
    // lane `lane` of track `index`, and back.
    double autolane_y(int index, int lane, float position) const {
        return y_of_autolane(index, lane) + kAutolaneInset +
               (1.0 - position) * (autolane_height - 2 * kAutolaneInset);
    }
    float autolane_position(int index, int lane, double y) const {
        const double p = 1.0 - (y - y_of_autolane(index, lane) - kAutolaneInset) /
                                   (autolane_height - 2 * kAutolaneInset);
        return static_cast<float>(std::clamp(p, 0.0, 1.0));
    }
    // The height of `tracks` rows, automation lanes included.
    double content_height(std::size_t tracks) const;
};

// FadeIn / FadeOut: the Smart Tool's top corners, as in Pro Tools.
enum class HitZone {
    None, Lane, Body, Select, TrimStart, TrimEnd, FadeIn, FadeOut, Automation,
    LoopHandle,   // a selected clip's bottom-right corner: drag past it to loop (ADR-0098 4a)
    Crossfade,    // the lower half of a cut between butted clips, Smart Tool: drag to crossfade
    TakeLane   // a take lane under the track: Hit::lane, and its region if one is there
};

struct TrackFadeTarget;
struct FadePlan;

// What the selection would fade: across one cut a crossfade, over a region's
// start or end a fade. `edge` is the cut or the region's end that is faded;
// `length` and `align` read off the selection; `existing` says one is already
// there (its shape in `shape`), which the dialog may change or remove. Both is
// a whole clip, faded in and out.
struct FadeTarget {
    enum class Kind { None, FadeIn, FadeOut, Crossfade, Both };
    Kind kind = Kind::None;
    model::Id left = 0, right = 0;  // a fade's region is `left`
    model::Frames edge = 0, length = 0;
    model::Align align = model::Align::Centre;
    model::FadeShape shape = model::FadeShape::Linear;
    bool existing = false;
};
// The Fades dialog's choice: a zero length keeps the selection's own.
struct FadeSettings {
    model::FadeShape shape = model::FadeShape::Linear;
    model::Frames length = 0;
    model::Align align = model::Align::Centre;
};

struct Hit {
    int track = -1;
    int autolane = -1;   // with HitZone::Automation
    int lane = -1;       // with HitZone::TakeLane: an index into take_lane_ids()
    model::Id region = kNoId;
    HitZone zone = HitZone::None;
};

// One channel's lane of a clip in a track row at [row_top, row_top +
// row_height): the waveform area under the name band, split evenly between
// `count` channels, as the sample view draws them. The inset is the
// timeline's lane inset (timeline_scene.cpp) and the band theme's
// kRegionNameBand, so a level read from a y is the level drawn there.
struct SampleLane {
    double top = 0.0, height = 0.0;
    double mid() const { return top + height / 2; }
};
SampleLane sample_lane(double row_top, double row_height, int count, int lane);

class MarkerViewStore;
class SelectionLink;
struct NewTracksSpec;
struct TracksAtRisk {
    int tracks = 0;
    int clips = 0;
};

class EditController {
public:
    explicit EditController(TimelineDocument& doc);

    // Link Timeline and Edit Selection (ADR-0167): not owned, may be null.
    void set_link(SelectionLink* link) { link_ = link; }
    // The timeline range was set: when linked the edit selection takes it, on
    // the tracks it already covers.
    void apply_timeline_range(model::Frames a, model::Frames b);

    TimelineDocument& document() { return doc_; }
    // Import Session Data: the planned Compound as one undo step.
    bool apply_import(const model::Compound& ops, std::string& why);
    // After TimelineDocument::reset (a session was opened): the selection,
    // the drag and the scroll belonged to the old session and are dropped.
    // Zoom, mode, tool and grid are how the operator works and are kept.
    void document_replaced();
    const model::Snapshot& snapshot() const { return doc_.snapshot(); }

    // --- view ---
    const ViewState& view() const {
        refresh_rows();
        return view_;
    }
    void set_viewport(double width, double height);
    void set_track_height(double h);
    // Per-track heights and hidden rows (ADR-0106); not owned, null for plain rows.
    void set_row_policy(const RowPolicy* p) { rows_ = p; }
    void zoom_in();
    void zoom_out();
    // `x` is the pixel kept still. Zoom In/Out use the anchor policy (the
    // centre by default, ADR-0374); Ctrl+wheel and the Zoomer pass the pointer.
    void zoom_by(double factor, double anchor_x);
    void set_zoom_anchor(ZoomAnchor a);
    ZoomAnchor zoom_anchor() const { return nav_.zoom_anchor; }
    // The transport as the interface last read it: the playhead anchor and
    // the follow's hold after a locate need it.
    void note_transport(bool rolling, model::Frames playhead);
    // Why the view last moved, oldest first (tests; ADR-0374).
    const std::vector<ViewLogEntry>& view_log() const;
    void clear_view_log();
    bool zoom_fit_session(std::string& why);
    bool zoom_fit_selection(std::string& why);
    bool zoom_toggle(std::string& why);
    // The pixel Zoom In/Out hold still (ADR-0374).
    double zoom_x() const;
    // The row set_track_height holds still (rows must be refreshed).
    int height_anchor_row() const;
    void vertical_zoom(bool in);
    void scroll_by(double dx_px, double dy_px);
    void scroll_to_frame(double left_frame);
    // Scrolls up or down so that track's row is at the top of the track
    // area, as far as the content allows.
    void scroll_to_row(int index);
    // Page-scrolls so `playhead` stays on screen while the transport rolls.
    // Returns true when the view moved.
    bool follow(model::Frames playhead);
    double max_scroll_y() const;

    // --- modes, tools, grid ---
    EditMode mode() const { return mode_; }
    void set_mode(EditMode m) { mode_ = m; }
    void next_mode();
    Tool tool() const { return tool_; }
    void set_tool(Tool t) {
        tool_ = t;
        view_drag_ = ViewDrag{};
        forget_object_picks();
    }
    void next_tool();
    // The Trim and Grabber sub-modes (edit_tool_modes.cpp, ADR-0376).
    TrimMode trim_mode() const { return trim_mode_; }
    GrabMode grab_mode() const { return grab_mode_; }
    void set_trim_mode(TrimMode m) { trim_mode_ = m; }
    void set_grab_mode(GrabMode m) {
        if (m != grab_mode_) sel_.objects.clear();
        grab_mode_ = m;
    }
    // Picks belong to the Grabber (Time, Object) and the Smart Tool; any
    // other tool drops them.
    bool picks_tool() const {
        return tool_ == Tool::Smart || (tool_ == Tool::Grab && grab_mode_ != GrabMode::Separation);
    }
    // The clips an Edit group selected together stay so under any tool.
    void forget_object_picks();
    // Steps the current tool's sub-mode; false with `why` for a tool that has none.
    bool next_tool_mode(std::string& why);
    // The current tool is Trim or Grab in a sub-mode other than the first.
    bool sub_mode_active() const {
        return (tool_ == Tool::Trim && trim_mode_ != TrimMode::Standard) ||
               (tool_ == Tool::Grab && grab_mode_ != GrabMode::Time);
    }
    // How a Stretch drag reaches the engine: audio.elastic's sender and the
    // Hello capabilities (the shell's, set by link_transport). Without them
    // the drag refuses rather than appear to stretch.
    using StretchSender = std::function<void(const std::string& command, const std::string& argument)>;
    using StretchCapabilities = std::function<const std::vector<std::string>*()>;
    void set_stretch_link(StretchSender send, StretchCapabilities caps) {
        stretch_sender_ = std::move(send);
        stretch_caps_ = std::move(caps);
    }
    // Whether the engine behind that link has the stretcher; `why` when not.
    bool can_stretch(std::string& why) const;
    GridValue grid() const { return grid_; }
    NudgeController& nudge_controller() { return nudge_; }
    const NudgeController& nudge_controller() const { return nudge_; }
    void set_grid(GridValue g) { grid_ = g; }
    // How far Nudge moves (ADR-0149); FollowGrid is the grid's step.
    void set_nudge_value(NudgeValue v) { nudge_.set(v); }
    NudgeValue nudge_value() const { return nudge_.value(); }
    bool grid_lines() const { return mode_ == EditMode::Grid || snap_; }
    // Snap outside Grid mode (edit.toggle_snap): Slip, Shuffle and Spot place
    // on the grid too. Refused in Grid, which always snaps.
    bool snap() const { return snap_; }
    bool toggle_snap(std::string& why);
    // Pro Tools' Automation Follows Edit (Options menu), on by default as
    // there: a region moved or cleared takes the automation under it along
    // (ADR-0027 §7). How the operator works, so kept when a session opens.
    bool automation_follows_edit() const { return automation_follows_edit_; }
    void set_automation_follows_edit(bool on) { automation_follows_edit_ = on; }
    // What the last edit went ahead without, named, so the operator learns
    // the automation did not go where the edit implied: the lanes a region
    // move or clear left behind, too full to follow it (follow_move_ops),
    // and the tracks a lane range covered but whose lanes are hidden, or a
    // paste had no track for. Shown held, not on the status line. Empty
    // once taken, and when nothing was left out.
    // The Edit group members an edit left alone are named here too.
    std::string take_follow_notice();

    // --- selection ---
    const Selection& selection() const { return sel_; }
    void select_track(int index);
    // A click on a track's name, as Pro Tools': alone it selects that track
    // (and its group's members when the group links selection), Shift
    // extends from the selected track to it, Ctrl adds or removes it.
    // Hidden tracks are never picked up by a Shift range.
    void click_track(int index, bool shift, bool ctrl);
    // The selected tracks, display indices ascending: the picked ones, or
    // the run from selection().track.
    std::vector<int> selected_tracks() const;
    // The one track a command for a single track acts on: the one the
    // operator selected on, when its Edit group spread the selection.
    int lead_track() const;
    // The tracks a track command (Delete, Duplicate, Mute...) acts on: those
    // the operator selected, without the ones an Edit group added, which it
    // links for edits on the timeline only.
    std::vector<int> chosen_tracks() const;
    // The same as a first row and a count, for what takes one run; tracks
    // that are not one run give the first alone.
    struct TrackRun {
        int first = -1;
        int count = 1;
    };
    TrackRun chosen_run() const;
    // Exactly `indices` selected (a group's members); false when none exist.
    bool select_tracks(std::vector<int> indices);
    // A drag of track names, as Pro Tools': `moved` (display indices) go
    // together, in their order, before the track now at `before` (the
    // track count: to the bottom). One ReorderTracks, one undo step; the
    // moved tracks stay selected. dropped_order is the order it leaves.
    std::vector<model::Id> dropped_order(std::vector<int> moved, int before) const;
    bool move_tracks(std::vector<int> moved, int before, std::string& why);
    bool select_next_track(int delta, std::string& why);
    void set_insertion(model::Frames f);
    // The marked point (edit_mark.cpp, ADR-0387): the last click in time,
    // kept while clips are picked and moved, until another click or session.
    const std::optional<model::Frames>& mark() const { return mark_; }
    void set_mark(model::Frames f) { mark_ = f < 0 ? 0 : f; }
    void set_gain_lines(bool on) { view_.gain_lines = on; }
    // As a click with the Grabber: the region, its track, and its bounds.
    bool select_region(model::Id region);
    // Whether a right-click on `region` at frame `at` of row `track` is on
    // what is already selected: a selected or picked clip, or a time range.
    bool selection_holds(model::Id region, int track, model::Frames at) const;
    // As a Selector drag from `a` to `b` leaves it, on `count` tracks from
    // `track` down (cut to the session's last track).
    void select_range(int track, model::Frames a, model::Frames b, int count = 1);
    // Pro Tools' Select All: every track, from the session start to the end
    // of its last region. Refused when there is no region to select.
    bool select_all(std::string& why);
    void clear_selection();
    // After tracks were removed elsewhere: the selection covers only tracks
    // that exist, so it never draws or edits a lane that is not there.
    void clamp_selection();

    // --- mouse, in track-area pixels ---
    Hit hit(double x, double y) const;
    bool press(double x, double y, std::string& why);
    void move(double x, double y);
    bool release(double x, double y, std::string& why);
    const Drag& drag() const { return drag_; }
    // Esc during a gesture: nothing is submitted, the session is untouched.
    void cancel_drag() { drag_ = Drag{}; }
    // The pointer held past the lanes' edge during a drag: scrolls one step
    // that way, faster the further out, and follows with the drag. False when
    // nothing moved. The window calls it on a timer while the button is down.
    bool edge_scroll(double x, double y);

    // The Zoomer and Scrubber's pointer, apart from press/move/release so the
    // Edit tools' own gestures stay as they are. Each returns false when the
    // current tool is not a view tool (the caller then uses press/move).
    // `dt_us` is the time since the last move, from the event timestamps.
    bool view_press(double x, double y);
    bool view_move(double x, double y, int64_t dt_us);
    bool view_release(double x, double y, bool alt);
    bool is_view_tool() const { return tool_ == Tool::Zoomer || tool_ == Tool::Scrubber; }
    // The Zoomer's rubber band while dragging, for the window to draw.
    bool zoom_box(double& x0, double& y0, double& x1, double& y1) const;
    // UI-side bounded audition: the signed speed (+-4x) the scrub asks for,
    // 0 on release. Never reaches the audio thread but through transport.
    using Auditioner = std::function<void(double speed)>;
    void set_auditioner(Auditioner a) { audition_ = std::move(a); }

    // --- edit commands; each one operation at most ---
    bool separate(std::string& why);
    // Pro Tools' Heal Separation: joins regions that butt at a cut the
    // insertion point sits on, or the range or selected region covers, when
    // they still play one stretch of one source. Refused, naming the pair,
    // when the join would change what plays (moved, faded, gain, mute).
    bool heal_separation(std::string& why);
    // Strip Silence on the selected region, or the regions a selected range
    // covers whole: each stretch that stays under the threshold for the
    // minimum time is separated out and removed, leaving gaps (Slip, Spot,
    // Grid). One undo step. Refused, naming the threshold, when nothing is
    // quiet enough or everything is.
    bool strip_silence(const PeakSource& peaks, const StripParams& params, std::string& why);
    bool trim_start_to_insertion(std::string& why);
    bool trim_end_to_insertion(std::string& why);
    // Every clip under the selected range is cut back to it, on every
    // selected track (edit_range_clean.cpp).
    bool trim_to_selection(std::string& why);
    // The selected range left silent; in Shuffle, that much silence opened
    // at its start and what follows moved later.
    bool insert_silence(std::string& why);
    // The selected clips, or those the range covers whole, muted; unmuted
    // when all of them were (edit_clip_mute.cpp).
    bool toggle_clip_mute(std::string& why);
    // A region selected, or a time range on the selected track: removes
    // what the range covers, leaving the gap (Slip, Spot and Grid). A range
    // that is exactly one fade or crossfade removes that instead.
    bool clear(std::string& why);
    // Thin the selected lane's range (`automation.thin`); refused with a
    // reason when no lane range is selected or nothing would go.
    bool thin_automation(std::string& why);
    // Write to Selection (`automation.write_selection`): the selected lane
    // range held flat at the track's fader or pan as it stands now (Volume
    // Trim: 0 dB). Refused with a reason when no lane range is selected.
    bool write_automation_to_selection(std::string& why);
    // Snapshot (`automation.snapshot`): one breakpoint at the insertion point
    // on the event list's lane of each selected track, holding the fader or
    // pan as it stands now (Volume Trim: 0 dB). One undo step.
    bool snapshot_automation(std::string& why);
    // Automation Dip (ADR-0363): lower or raise the Volume (or Trim) lane of
    // every track the range reaches (range_targets) by `args.db`, relative to
    // the automation already there, as one undo step. Lanes need not be
    // shown. Refused, saying why, with no range or when the plan is refused.
    bool automation_dip(const DipArgs& args, std::string& why);
    // The last dip that went through, again on the current range.
    bool automation_dip_repeat(std::string& why);
    // The values the dialog opens on: the last dip's.
    const DipArgs& dip_last() const { return dip_last_; }
    // A range on at least one audio track; `tracks` counts them.
    bool dip_ready(int& tracks, std::string& why) const;

    // --- the Event List (`window.event_list`) ---
    // The lane it lists, 0..kLaneCount-1, on the selected track: the lane
    // last touched on the timeline, or the one its picker chose.
    int event_lane() const { return event_lane_; }
    void set_event_lane(int lane) {
        if (lane >= 0 && lane < kLaneCount) event_lane_ = lane;
    }
    // The listed lane's points, null when the track has none there.
    const model::AutomationLane* event_points() const;
    // Point `row` moved to `at` and given `value`, as one undo step; it keeps
    // its place between its neighbours (moved_point). A step's two points
    // keep their frame.
    bool event_edit(std::size_t row, model::Frames at, float value, std::string& why);
    // Point `row` removed, one undo step.
    bool event_delete(std::size_t row, std::string& why);
    // With no region selected and a time range, nudges the range on every
    // target track instead (shift_range).
    bool nudge(int direction, std::string& why);
    // --- range edits on N tracks (edit_range_edits.cpp, ADR-0363 4-5) ---
    // Every audio region inside the selected range, on every range target
    // (range_targets), moves by `delta`; a region the range cuts is split at
    // the edge and only its inside part moves. With Automation Follows Edit
    // the lanes' span moves too. One Compound, one undo step; the range
    // moves with it. Refused in Shuffle: the parts land over neighbours.
    bool shift_range(model::Frames delta, const char* gesture, std::string& why);
    // --- a range to another track (edit_range_transfer.cpp, ADR-0368) ---
    // The selected range on every target track moves (or with `copy` is
    // copied) `row_offset` tracks down (negative: up) and `time_delta` later:
    // straddling regions split at the edges, the destination overwritten,
    // automation left on the source. One Compound, one undo step; refused
    // whole with `why` and nothing changed. The selection follows the range.
    bool transfer_range(int row_offset, model::Frames time_delta, bool copy, std::string& why);
    // --- a whole clip to another track (edit_region_drag.cpp, ADR-0375) ---
    // `region` with its group or loop moves (or with `copy` is copied) to
    // track `dest`, starting at `to`: the destination is overwritten under
    // each piece, automation stays on the source. One Compound, one undo
    // step; refused whole with `why` (MIDI, channel count, frozen, Shuffle).
    bool transfer_region(model::Id region, int dest, model::Frames to, bool copy, std::string& why);
    // The pointer's Alt and Shift while a range drag is in the hand: Alt
    // copies, Shift holds the time (a purely vertical move).
    void set_drag_keys(bool alt, bool shift);
    bool drag_alt() const { return drag_alt_; }
    // Clip gain on the range only: `db` is added (relative) or becomes the
    // level (absolute) on every region it covers; a cut region gets it on its
    // gain line inside the range. One Compound, one undo step.
    bool range_clip_gain(float db, bool absolute, std::string& why);
    // Pro Tools' Insert Time and Delete Time on the selected range of the
    // selected tracks (a selected region counts as its bounds): the range's
    // length is opened at its start, or taken out, in every edit mode.
    // Regions of those tracks that start at or after it move by the length
    // (a straddling one is split, or cut, first), and so do the automation
    // points after it on those tracks and every marker, all in one compound,
    // one undo step. Delete Time takes markers inside the range to its start.
    bool insert_time(std::string& why);
    bool delete_time(std::string& why);
    // Spot mode: the selected region placed so that it starts exactly at
    // `to`, typed, never snapped (Pro Tools' Spot dialog, start time). What
    // it lands on is overwritten, as a drag in Slip does. Refused in Shuffle.
    bool spot_region(model::Frames to, std::string& why);
    // A click on a region in Spot mode leaves the region here for the
    // window to ask where it starts; kNoId once taken, and when no click
    // asked.
    model::Id take_spot_request() { return std::exchange(spot_request_, kNoId); }

    // --- the clipboard (edit_clipboard.h) ---
    // On a selected region, or a time range on the selected tracks, every
    // track of it in the same compound. Each
    // edit is one compound, so one undo step labelled with its name; one
    // that needs more than model::kMaxCompoundMembers members is refused
    // before anything is sent. In Shuffle, Clear and Cut close the gap, and
    // Paste, Duplicate and Repeat open one, by moving every later region
    // (ShiftRegions) inside the same compound.
    //
    // Copy changes no document and is no undo step, as in Pro Tools.
    bool copy(std::string& why);
    bool cut(std::string& why);
    // At the selection's start, the clipboard's first lane on the selected
    // track and each next lane on the track below, overwriting what the
    // clipboard's whole length covers there; the pasted range is then
    // selected. Lanes with no track below to land on are left out, as Pro
    // Tools leaves them: the paste goes ahead, and `why` then names what was
    // not pasted, for the status line (empty when everything was).
    bool paste(std::string& why);
    // Where the open session lives, and how a paste brings another session's
    // audio in (ADR-0142). Unset, a paste of audio from another session is
    // refused, saying so.
    void set_session_folder_source(std::function<std::string()> folder);
    void set_bring_in(BringInFn bring_in);
    // A copy of the selection placed straight after it on the same tracks,
    // which then becomes the selection. The clipboard is left alone.
    bool duplicate(std::string& why);
    // Pro Tools' Repeat: `count` copies of the selection end to end straight
    // after it, as one compound ("Repeat"), so one undo step. What they
    // cover is overwritten, as Duplicate's copy overwrites. The copies then
    // become the selection, as Duplicate's does. A count below 1 is refused;
    // so is one needing more than model::kMaxCompoundMembers members, by
    // the count, before anything is built.
    bool repeat(int count, std::string& why);
    // True when Repeat has something to repeat; otherwise false and why
    // not, as repeat() would say it. The count dialog opens only when this is
    // empty, so the operator is not asked for a number and then refused.
    // `track` and `length`, when given, are what one copy would be: the
    // names of the tracks it lands on and the range's length, for the dialog.
    bool can_repeat(std::string& why, std::string* track = nullptr,
                    model::Frames* length = nullptr) const;
    // The count the last Repeat used, which the dialog offers next.
    int repeat_count() const { return repeat_count_; }
    const Clipboard& clipboard() const { return clipboard_; }
    // Changes whenever the clipboard is replaced.
    uint64_t clipboard_serial() const { return clipboard_serial_; }
    // Fades (Pro Tools' Fade to Start, Fade to End, and the crossfade
    // without its dialog). Fades change no region's position, so every edit
    // mode allows them. The shape is the last one used, as Pro Tools'
    // no-dialog fades are; the window says which.
    bool fade_to_start(std::string& why);
    bool fade_to_end(std::string& why);
    // On the selected track's time range: across one cut between two
    // butted regions, a crossfade (centred; pre or post when the range ends
    // or starts at the cut); over one region's start, a fade-in; over its
    // end, a fade-out. Anything else is refused by name rather than guessed.
    // The selection becomes what was made, so Clear takes it away again.
    // A crossfade longer than the handles at the cut is shortened to them
    // (ADR-0021): true, with `why` saying what was made instead.
    bool fade_selection(std::string& why);
    // The Fades dialog (edit_fade_dialog.cpp): what the selection would fade,
    // the same done with the dialog's shape, length and alignment, and the
    // fade or crossfade there taken away. Refusals are fade_selection's.
    bool fade_target(FadeTarget& out, std::string& why) const;
    bool apply_fades(const FadeSettings& s, std::string& why);
    bool remove_fades(std::string& why);
    model::FadeShape fade_shape() const { return fade_shape_; }
    model::FadeShape crossfade_shape() const { return crossfade_shape_; }
    void set_fade_shape(model::FadeShape s) { fade_shape_ = s; }
    void set_crossfade_shape(model::FadeShape s) { crossfade_shape_ = s; }
    bool undo(std::string& why);
    bool redo(std::string& why);
    // The Undo History window's jump: undo or redo, one step at a time, until
    // History::undo_depth() is `depth`, as Pro Tools does from its list.
    // Each step is its own Undo or Redo, as pressing the key that many times
    // would be. A refusal here (offline, behind the engine) comes at the
    // first step, before anything is sent, so the jump does nothing. On the
    // engine's document every step is sent at once: a step the engine
    // refuses later is reported on its own (ReplicaDocument::on_refused),
    // and the steps after it have already gone. A depth past the newest step
    // is refused.
    bool undo_to(std::size_t depth, std::string& why);

    // --- automation lanes (ADR-0027) ---
    //
    // A track discloses a lane for each parameter the model automates
    // (kLaneCount, top to bottom) under its row; whether it does is how the
    // operator looks at the session, so it is interface state, dropped when
    // a session opens. Every edit below is one EditAutomation, so one undo
    // step; a gesture with the mouse is previewed in the Drag and sent at the
    // release. The Smart Tool and the Grabber add a breakpoint where the lane
    // is pressed or move the one there; the Pencil draws freely (thinned at
    // the release); the Selector selects a range of the lane, which Cut,
    // Copy, Paste, Clear and Thin then act on instead of the regions.
    // Dragged across tracks, the range covers that lane on each (shown
    // tracks only), and their edits go as one Compound, so one undo step.
    // Clear on a selected breakpoint deletes it.
    bool autolanes_shown(int track) const;
    // The vertical scale of the lanes (ADR-0364), interface state like the
    // lanes themselves: never in the session, reset when one opens. A lane
    // opens on +-6 dB around its value at the insertion point (edit_lane_scale.cpp).
    LaneScale lane_scale(int track, int lane) const;
    // Zoom the selected lane (the Event List's when only a track is selected)
    // one span in or out, or fit it to its breakpoints. Refused with no lane.
    bool zoom_lane(int direction, std::string& why);
    bool fit_lane(std::string& why);
    bool set_lane_span(int track, int lane, LaneSpan span, std::string& why);
    // The wheel over a lane: Alt zooms, Shift moves the centre. False when the
    // pointer is not over a lane or neither key is down, so the caller scrolls.
    bool lane_wheel(double x, double y, double dx, double dy, bool alt, bool shift);
    // Ctrl held during a point drag or stroke: values are free, not snapped.
    void set_free_values(bool on) { free_values_ = on; }
    // The span a lane opens at; tests that read taper values pin Full.
    void set_default_lane_span(LaneSpan s) { default_lane_span_ = s; }
    // Refused on a MIDI track, which has no audio to automate.
    bool toggle_autolanes(int track, std::string& why);
    // The lane under the selection: its track's edit state, or null.
    const model::AutomationLane* selected_lane() const;
    // One clip a track the copied range covered, top down; a track with
    // nothing to copy (no automation, its lanes hidden) holds an empty one,
    // so a paste still lands every other clip on its own track.
    const std::vector<AutomationClip>& automation_clipboard() const { return auto_clips_; }

    // --- markers: Pro Tools' Memory Locations (edit_markers.cpp) ---
    //
    // A marker is session state: adding or clearing one is an operation and
    // an undo step ("New Marker", "Clear Marker"). Recalling one is how the
    // operator looks at the session, so it changes the selection only.
    //
    // Where a new marker goes: with the transport rolling, the playhead
    // (`rolling` true), as Pro Tools drops one on the fly; else a selected
    // range becomes a selection marker over it (Pro Tools' Selection memory
    // location), and an insertion point a marker there.
    struct MarkerPlace {
        model::Frames position = 0;
        model::Frames length = 0;
    };
    MarkerPlace marker_place(bool rolling, model::Frames playhead) const;
    // The name a new marker is offered: "Marker N", the first N no marker
    // of the session is called already.
    std::string next_marker_name() const;
    // `name` trimmed; an empty one is next_marker_name().
    bool add_marker(const std::string& name, MarkerPlace at, std::string& why);
    bool remove_marker(model::Id marker, std::string& why);
    // The marker dropped at pixel `x` of its ruler, snapped as a clip is.
    bool drag_marker(model::Id marker, double x, std::string& why);
    // What a press on the marker ruler takes hold of: the whole marker, or
    // one edge of its range.
    enum class MarkerGrip { Move, Start, End };
    struct MarkerHit {
        model::Id marker = 0;
        MarkerGrip grip = MarkerGrip::Move;
    };
    MarkerHit marker_hit(double x, double y, double height) const;
    // The frames recalling `marker` selects: its range, or for a point marker
    // the section up to the next marker or the session's end. `end` equals
    // `start` when nothing follows.
    void marker_section(const model::Marker& marker, model::Frames& start,
                        model::Frames& end) const;
    // `end` equal to `start` makes a point marker. One undo step.
    bool set_marker_range(model::Id marker, model::Frames start, model::Frames end,
                          std::string& why);
    bool drag_marker_edge(model::Id marker, MarkerGrip grip, double x, std::string& why);
    // Start and/or end taken from the Edit selection.
    bool marker_to_selection(model::Id marker, bool start, bool end, std::string& why);
    // The marker last recalled, while its selection is still the one in
    // place: what Delete removes. kNoId once the operator selects elsewhere.
    model::Id selected_marker() const;
    void release_marker() { picked_marker_ = {}; }
    // The marker's section (marker_section) is selected, on the selected
    // tracks (the first track when none is), and the marker is picked. Never
    // snapped to the grid: the marker is where it was put. The playhead
    // follows, to the marker's start, through the locator.
    bool recall_marker(model::Id marker, std::string& why);
    // Recall by the number the Memory Locations window shows ("#", 1-based),
    // as the keypad sequence does; "No memory location N" when there is none.
    bool recall_marker_number(int number, std::string& why);
    // Tab / Ctrl+Tab: the insertion point moves to the next / previous clip
    // start or end on the selected tracks (all when none), a range collapsing
    // to it; next starts from the range's end, previous from its start. At the
    // last boundary nothing moves and `why` says so (edit_navigation.cpp).
    bool go_next_clip_boundary(std::string& why);
    bool go_prev_clip_boundary(std::string& why);
    // Shift+Tab and its kin: the range grows to the next or previous clip
    // boundary of the selected tracks, or to the session's start or end. The
    // playhead stays where it is (edit_selection_extend.cpp).
    bool extend_to_clip_boundary(bool forward, std::string& why);
    bool extend_to_session(bool to_end, std::string& why);
    // Counter entry: the insertion point moves to `frame` exactly (typed,
    // so never snapped to the grid), the view pages to it, and the playhead
    // follows through the locator, as a marker recall does.
    void locate_to(model::Frames frame);
    // Where recall sends the playhead: transport.locate, wired by
    // link_marker_locate(). None, recall moves the selection only.
    using Locator = std::function<void(model::Frames frame)>;
    void set_locator(Locator l) { locate_ = std::move(l); }
    // The Edit window's view stored with a marker (ADR-0137): interface
    // state kept by `store`, not owned. Recall applies what the marker's
    // Zoom and Track layout toggles tick, after the locate. `hide` receives
    // the track ids to hide (ids that no longer exist already dropped); it
    // is what applies the track layout, since the rows belong to the track
    // list. With neither wired, a recall moves the position only.
    using TrackHider = std::function<void(const std::vector<std::uint64_t>& hidden)>;
    void set_marker_views(MarkerViewStore* store, TrackHider hide) {
        marker_views_ = store;
        hide_tracks_ = std::move(hide);
    }
    bool marker_has_view(model::Id marker) const;
    // Captures zoom, left edge, track height and hidden tracks now.
    bool store_marker_view(model::Id marker, std::string& why);
    bool clear_marker_view(model::Id marker, std::string& why);
    // `zoom` true sets the Zoom toggle, false the Track layout one.
    bool set_marker_view_part(model::Id marker, bool zoom, bool on, std::string& why);
    // The marker drawn under `x` on the marker ruler, in its pixels: a
    // marker's flag, else a selection marker's bar; kNoId over neither.
    model::Id marker_at(double x) const;
    const model::MarkerList& markers() const { return *snapshot().edit->markers; }

    // --- arrangement sections (edit_arrangement.cpp, ADR-0116) ---
    // The session's range markers: the sections Move to / Copy to act on.
    std::vector<model::Marker> arrangement_sections() const;
    // Moves or copies `section` to the timeline frame `destination` as one
    // Compound, one undo step. `message` is set either way: on success what
    // the edit left where it was, else the refusal (nothing was changed).
    bool arrangement_apply(model::Id section, model::Frames destination, model::SectionMode mode,
                           std::string& message);

    // --- tracks: Pro Tools' Track menu (ADR-0023), each one undo step ---
    // `count` mono audio tracks named "Audio <n>" with the lowest free
    // numbers, each on the lowest capture input no audio track uses, below
    // the selected track (at the end with none). The first is selected.
    bool new_tracks(int count, std::string& why);
    // The New Tracks dialog's rows (edit_tracks_new.cpp, ADR-0274): audio
    // tracks, mono or stereo, below the selection in row order, aux inputs
    // as buses at the end of the aux order, all one undo step. `capture` is
    // the device's capture channels, 0 when unknown; `note`, when given, says
    // what the operator must know (tracks whose input the device lacks).
    bool new_tracks(const NewTracksSpec& spec, int capture, std::string& why,
                    std::string* note = nullptr);
    // Per row, the input its first track would take, as input_label() on `device` reads it.
    std::vector<std::string> new_tracks_inputs(const NewTracksSpec& spec, int capture,
                                               const std::string& device = {}) const;
    // The device the Out lists are built from (hw_outputs.h).
    void set_device(DeviceOutputs dev) { dev_ = std::move(dev); }
    // The outputs a new track can feed, as {label, token}: the Master, then
    // each aux input the session has ("b<id>"), then the device's outputs
    // ("h<first>w<width>", ADR-0273). The dialog adds "New Aux...".
    std::vector<std::pair<std::string, std::string>> new_tracks_outputs() const;
    // How many capture inputs no audio track uses, of `capture`.
    int free_input_count(int capture) const;
    // The track's active playlist, plug-ins and mix copied onto a new track
    // below it, named "<name>.dup<n>" (Pro Tools' Duplicate Tracks with its
    // default choices). The copy is selected.
    bool duplicate_track(int track, std::string& why);
    bool delete_track(int track, std::string& why);
    // `count` tracks from `first` down, one compound, one undo step; the
    // count is cut at the last track.
    bool delete_tracks(int first, int count, std::string& why);
    // What a delete of those tracks would take with it: they, and the clips
    // on any of their playlists. The Track > Delete confirm asks when
    // clips > 0 (ADR-0274).
    TracksAtRisk delete_risk(int first, int count) const;
    // The same for picked tracks, which need not be one run (the Track menu
    // acts on every selected track): one compound, one undo step.
    bool delete_track_rows(std::vector<int> rows, std::string& why);
    TracksAtRisk delete_risk_rows(const std::vector<int>& rows) const;
    // A copy of each picked track (as duplicate_track makes it), all placed
    // after the last picked one in the order they were picked from: one
    // compound, one undo step. The copies are selected.
    bool duplicate_tracks(std::vector<int> rows, std::string& why);
    // One row up (delta -1) or down (+1); the selection goes with it.
    bool move_track(int track, int delta, std::string& why);

    // --- names and colours (ADR-0023, update of 2026-11-02) ---
    // Each one undo step. A track name is refused empty or as another
    // track is named, as Pro Tools refuses it; surrounding spaces go.
    bool rename_track(int track, const std::string& name, std::string& why);
    // `colour` a palette index (model::kColours of them), on `count`
    // tracks from `track` down, as one step: Pro Tools colours every
    // selected track at once.
    bool set_track_colour(int track, int count, int colour, std::string& why);
    // The same on the picked tracks, which need not be one run.
    bool set_tracks_colour(const std::vector<int>& rows, int colour, std::string& why);
    // The region Rename and Colour act on: the one selected, or why there
    // is none. Never the one under the insertion point, which the operator
    // did not pick.
    const model::Region* selected_region(std::string& why) const;
    // The picked or selected clips with their groups, else those the range
    // covers whole.
    std::vector<model::Id> clips_in_hand() const;
    bool rename_region(const std::string& name, std::string& why);
    // A palette index, or model::kTrackColour for the track's.
    bool set_region_colour(int colour, std::string& why);
    // --- clip gain (edit_clip_gain.cpp) ---
    // On the selected region (a level or a nudge: on every picked one), each
    // one undo step; with no region and a time
    // range, on the range across its tracks (range_clip_gain). set_clip_gain is the
    // region's own level in dB (-144 to +24); a nudge adds to it and is
    // refused at the limit. A gain point sits at a timeline frame inside
    // the region, `db` its level on top of the clip's; the first one also
    // holds both ends at 0 dB. The line is stored in source frames.
    bool set_clip_gain(float db, std::string& why);
    bool nudge_clip_gain(float delta_db, std::string& why);
    bool set_gain_point(model::Frames at, float db, std::string& why);
    bool remove_gain_point(model::Frames at, std::string& why);
    bool clear_gain_line(std::string& why);
    // --- tempo (edit_tempo.cpp, ADR-0050) ---
    // Tempo edits are session settings, outside the edit undo: each one is
    // a SetSettings with the tempo map replaced, and tempo_undo / tempo_redo
    // step through them on a stack of their own, emptied when the session is
    // replaced or the map is changed by anyone else.
    bool set_tempo(model::Frames at, float bpm, std::string& why);
    // bpm_from <= 0 starts the ramp at the tempo in force at `from`.
    bool ramp_tempo(model::Frames from, model::Frames to, float bpm_from, float bpm_to,
                    std::string& why);
    bool scale_tempo(model::Frames from, model::Frames to, double factor, std::string& why);
    // The tempo change nearest `at`, the first excepted.
    bool remove_tempo(model::Frames at, std::string& why);
    // On the bar line nearest `near`.
    bool set_meter(model::Frames near, std::uint32_t beats, std::uint32_t note, std::string& why);
    // One SetSettings with the map replaced, on the Undo Tempo stack
    // (also the entry for tempo.edit detect, ui/beat).
    bool submit_tempo(std::vector<model::TempoEntry> next, std::string& why);
    bool tempo_undo(std::string& why);
    bool tempo_redo(std::string& why);
    // What the Tempo dialog and the tempo.edit command take, at the start of
    // the range or else the insertion point:
    //   "96"      the tempo becomes 96 bpm there
    //   "120>90"  ramp from 120 to 90 over the range (">90": from the
    //             tempo in force)
    //   "x2"      the range at double the tempo ("x0.5": half)
    //   "3/4"     a 3/4 bar starts on the nearest bar line
    //   "remove"  the tempo change nearest the insertion point goes
    bool edit_tempo(const std::string& text, std::string& why);
    bool can_tempo_undo() const { return !tempo_undo_.empty(); }
    bool can_tempo_redo() const { return !tempo_redo_.empty(); }
    // The line's level (dB, 0 with none) at a timeline frame of `r`.
    static float clip_line_db_at(const model::Region& r, model::Frames timeline_frame);
    // --- clip groups, loops and sample edits (edit_clip_groups.cpp; ADR-0052) ---
    // Group joins the clips the range selection touches on the selected track,
    // or the clips picked on it (two or more, none already grouped); Ungroup frees the selected clip's
    // group. Loop lays `count` repeats after the selected clip, or after its
    // group, taking out the repeats an earlier Loop laid; Unloop takes them
    // out. A group moves as one (Move, Nudge): the same distance for every
    // member, stopping at the session start. Each is one undo step.
    bool group_clips(std::string& why);
    bool ungroup_clip(std::string& why);
    bool loop_clip(int count, std::string& why);
    bool unloop_clip(std::string& why);
    int loop_count() const { return loop_count_; }
    // The engine's sample.edit argument for `verb` on the range selection,
    // which must lie inside one clip; otherwise why not.
    bool sample_edit_argument(const std::string& verb, const std::string& param,
                              std::string& argument, std::string& why) const;
    // --- the sample view and the Pencil on the waveform (ADR-0096) ---
    // At kSampleViewMaxFpp or closer the sample view replaces the overview.
    bool sample_zoom() const { return view_.fpp <= kSampleViewMaxFpp; }
    // True where the sample view shows: at sample zoom, over a clip on a
    // track's own row.
    bool sample_view_at(double x, double y) const;
    // What the Pencil checks before it draws (ready(), so it never draws over
    // a window still loading); none, and it does not check.
    void set_sample_source(const SampleSource* s) { samples_ = s; }
    // What the timeline draws the sample view from (sample_scene.h).
    const SampleSource* sample_source() const { return samples_; }
    // Where a finished stroke goes: the argument of one `sample.edit`. None,
    // and a stroke is refused: there is no engine to draw.
    using SampleEditSender = std::function<void(const std::string& argument)>;
    void set_sample_edit_sender(SampleEditSender s) { sample_sender_ = std::move(s); }
    // Whether a take is recording. The engine refuses sample.edit then
    // (sample_edit.h); the Pencil refuses before sending, so nothing is drawn
    // on screen that the engine will not write.
    void set_recording(bool on) { recording_ = on; }
    bool recording() const { return recording_; }
    // The `sample.edit draw REGION FROM TO CHANNEL POINTS` argument a Pencil
    // drag `d` would send (pencil_points), cut at its clip's edges; otherwise
    // why not.
    bool pencil_argument(const Drag& d, std::string& argument, std::string& why) const;
    // The palette index a region is drawn in: its own, else its track's.
    static int region_colour(const model::TrackEdit& t, const model::Region& r) {
        return r.colour == model::kTrackColour ? t.colour : r.colour;
    }

    // --- playlists: the track's playlist selector (ADR-0026) ---
    // Each one undo step. New and Duplicate name the playlist
    // "<track>.<nn>" (next_playlist_name()) and make it the active one.
    // The names of a track's playlists in their order, and its active one.
    std::vector<std::string> playlist_names(int track) const;
    std::string active_playlist_name(int track) const;
    bool new_playlist(int track, std::string& why);
    bool duplicate_playlist(int track, std::string& why);
    bool choose_playlist(int track, const std::string& name, std::string& why);
    // The active playlist renamed; refused empty, or as another playlist of
    // the session is named.
    bool rename_playlist(int track, const std::string& name, std::string& why);
    // Every playlist but the active one off the track; their audio stays in
    // the pool, and undo brings them back.
    bool delete_unused_playlists(int track, std::string& why);

    // --- take lanes and comping (edit_comping.cpp, ADR-0031, ADR-0049) ---
    //
    // A track's lanes are its playlists other than the active one (the
    // comp). Showing them is how the operator looks at the session, so it
    // is interface state, dropped when a session opens, like automation
    // lanes. A range selected on a lane is the lane selection, apart from
    // the selection every other edit acts on, so Cut or Clear never reach
    // the comp through it. Copy to Main Playlist (a button on the lane, a
    // key) swipes it onto the active playlist as one compound, one undo
    // step; with Quick Swipe on, the gesture does it as the button comes
    // up and the joins get a short crossfade, as Logic's does.
    bool comp_lanes_shown(int track) const;
    bool toggle_comp_lanes(int track, std::string& why);
    // The track's lane playlists in their order (ids), and their names.
    std::vector<model::Id> take_lane_ids(int track) const;
    std::vector<std::string> take_lane_names(int track) const;
    // Which lane of the active playlist's regions each was swiped from:
    // the lane's index in take_lane_ids(), -1 for none (model::comp_origin).
    int comp_origin_lane(int track, const model::Region& r) const;
    struct LaneSelection {
        int track = -1;          // display index
        model::Id lane = 0;      // the playlist
        model::Frames start = 0, end = 0;
        bool valid() const { return lane != 0 && end > start; }
    };
    // The lane range selected, or one with valid() false: it also lapses
    // when its playlist is the active one now or is gone.
    LaneSelection lane_selection() const;
    bool select_lane_range(int track, model::Id lane, model::Frames a, model::Frames b,
                           std::string& why);
    // A lane's region selected whole: the swipe a click makes.
    bool select_lane_region(int track, model::Id lane, model::Id region, std::string& why);
    bool quick_swipe() const { return quick_swipe_; }
    void set_quick_swipe(bool on) { quick_swipe_ = on; }
    // Copy Selection to Main Playlist. True with `why` set when the swipe went
    // ahead but not all of it as asked: the joins that stayed hard cuts.
    bool comp_copy_to_main(std::string& why);
    // Pro Tools' Duplicate Playlist for comping, or Logic's new comp: a new
    // empty playlist named "<active> comp" (numbered when taken) becomes the
    // active one, so what was active is a take lane, and the lanes open.
    // One undo step.
    bool comp_new(int track, std::string& why);
    // Consolidate's request: one per track, the selected region's span on its
    // track, or the range on every selected track (ADR-0288), for
    // `session.consolidate`; refused with a reason when there is none.
    struct ConsolidateRequest {
        model::Id track = 0;
        model::Id playlist = 0;
        model::Frames start = 0, end = 0;
        std::string name;
    };
    bool consolidate_request(std::vector<ConsolidateRequest>& out, std::string& why) const;

    // --- VCA masters and folders (ADR-0048) ---
    // A VCA of `count` tracks from `first` down (the selected tracks): one
    // SetVca, one undo step. `name` empty takes "VCA N". A track may be on
    // several VCAs.
    bool vca_new(int first, int count, const std::string& name, std::string& why);
    // The VCA at `vca` (an index into snapshot().edit->vcas) holds the
    // selected tracks instead of what it held.
    bool vca_assign(int vca, int first, int count, std::string& why);
    bool vca_remove(int vca, std::string& why);
    // Not undoable: the VCA's fader and mute.
    bool set_vca_gain(int vca, float db, std::string& why);
    bool toggle_vca_mute(int vca, std::string& why);
    // A folder of the selected tracks. A track already in one is refused by
    // name, since a track is in one folder at most.
    bool folder_new(int first, int count, const std::string& name, std::string& why);
    // The folder `track` is in goes; the tracks stay where they are.
    bool folder_dissolve(int track, std::string& why);
    // Mute (or solo) every member of `track`'s folder, or release them when
    // all were already: one Compound of SetMix.
    bool folder_toggle(int track, bool solo, std::string& why);
    // The index in snapshot().edit->folders of the folder `track` is in, or -1.
    int folder_index(int track) const;
    // --- mix and edit groups (ADR-0041) ---
    // Group `count` tracks from `first` down (the selected tracks): one
    // SetGroup, one undo step. `name` empty takes "Group N". `attrs` is
    // model::kGroup* bits; a track already in another group joins this one
    // too (ADR-0287).
    bool group_tracks(int first, int count, const std::string& name, std::uint8_t attrs,
                      std::string& why);
    // The same for any set of tracks; `colour` (below model::kColours, or
    // -1 to leave them) recolours the members in the same undo step.
    bool group_track_list(const std::vector<int>& tracks, const std::string& name,
                          std::uint8_t attrs, int colour, std::string& why);
    // The Groups list (edit_group_list.cpp): `group` is an index in
    // snapshot().edit->groups; each is one undo step and refuses by name.
    bool set_group_active(int group, bool active, std::string& why);
    bool rename_group(int group, const std::string& name, std::string& why);
    bool remove_group(int group, std::string& why);
    bool colour_group(int group, int colour, std::string& why);
    std::vector<int> group_members(int group) const;
    // Every group `track` is in, as indices in snapshot().edit->groups.
    std::vector<int> groups_of_track(int track) const;
    // Group `group`'s members become `tracks` (indices; two or more) and, when
    // `name` is not empty, its name: one SetGroup, one undo step. A taken name
    // or fewer than two members is refused by name of the cause.
    // `buses` (bus indices) replaces the bus members; null keeps them.
    bool edit_group(int group, const std::string& name, const std::vector<int>& tracks,
                    std::string& why, const std::vector<int>* buses = nullptr);
    // Aux buses as group members, and their colours (ADR-0041): bus indices
    // in snapshot().edit->buses.
    std::vector<int> group_bus_members(int group) const;
    std::vector<int> groups_of_bus(int bus) const;
    bool set_bus_in_group(int group, int bus, bool in, std::string& why);
    // `colour` below model::kColours, or -1 to take the colour off.
    bool set_bus_colour(int bus, int colour, std::string& why);
    // A new aux bus ("Bus N") fed by every member: a send in each member's
    // first free slot (`as_return` false), or each member's output routed
    // to it, a submix (true). One undo step; refused whole, by name, when a
    // member cannot (a MIDI track, no free send slot).
    bool route_group(int group, bool as_return, std::string& why);
    // The group `track` is in goes; the tracks and their mix stay.
    bool dissolve_group(int track, std::string& why);
    // Pro Tools' suspend: the group stays and links nothing, or links again.
    bool toggle_group_suspend(int track, std::string& why);
    // Relative or Absolute volume for `track`'s group.
    bool set_group_relative(int track, bool relative, std::string& why);
    // Link or unlink one attribute (model::kGroup*) on `track`'s group.
    bool toggle_group_attribute(int track, std::uint8_t attr, std::string& why);
    // The index in snapshot().edit->groups of the group `track` is in, or -1.
    int group_index(int track) const;

    // --- mix: not undoable, but still operations ---
    // `scope` Alone changes the track and none of its group (Ctrl+Shift).
    bool set_gain(int track, float db, std::string& why, GroupScope scope = GroupScope::Linked);
    bool set_pan(int track, float pan, std::string& why, GroupScope scope = GroupScope::Linked);
    bool toggle_mute(int track, std::string& why, GroupScope scope = GroupScope::Linked);
    bool toggle_solo(int track, std::string& why, GroupScope scope = GroupScope::Linked);
    // Pro Tools' rule for a mute or solo asked on several tracks: every one is
    // set to the opposite of `reference`'s state, never flipped one by one.
    bool spread_mute(int reference, const std::vector<int>& rows, std::string& why);
    bool spread_solo(int reference, const std::vector<int>& rows, std::string& why);
    // Solo safe (TrackMix::solo_safe): another track's solo never silences
    // this one. Its own solo and mute are left as they are.
    bool toggle_solo_safe(int track, std::string& why);
    // A track's automation mode (ADR-0027), the two trim modes included
    // (§8 slice 5).
    bool set_automation_mode(int track, model::AutomationMode mode, std::string& why);
    // Pro Tools' TrackInput: Input mode (the live input whatever the
    // transport does) or back to Auto. Off, which only a file can set, is
    // not Input, so it goes to Input. Refused on a MIDI or instrument
    // track, whose engine track carries no audio of its own (ADR-0014 M-1).
    bool toggle_input_monitor(int track, std::string& why);
    // TrackPunch (TrackMix::track_punch, ADR-0043): whether the armed track
    // records in punch takes. Refused on a MIDI or instrument track.
    bool toggle_track_punch(int track, std::string& why);
    // Record Safe (TrackMix::record_safe, ADR-0245): the engine refuses to
    // arm the track. Refused on a MIDI or instrument track.
    bool toggle_record_safe(int track, std::string& why);
    // The strip filters (TrackMix::filters, ADR-0371, edit_track_filters.cpp):
    // a track's values, a whole set clamped into range, one switched in or
    // out. Refused on a MIDI or instrument track.
    bool track_filters(int track, model::TrackFilters& out, std::string& why) const;
    bool set_track_filters(int track, const model::TrackFilters& filters, std::string& why);
    // The input trim and phase before them (TrackMix::input_stage, ADR-0387,
    // edit_input_stage.cpp), the same way; set_filter_hz() also puts the
    // filter in. All refused on a frozen track, which has them printed.
    model::InputStage input_stage(int track) const;
    bool set_input_stage(int track, const model::InputStage& stage, std::string& why);
    bool set_input_trim(int track, float db, std::string& why);
    bool toggle_polarity(int track, std::string& why);
    bool set_filter_hz(int track, bool high_pass, float hz, std::string& why);
    bool toggle_track_filter(int track, bool high_pass, std::string& why);
    // Off, Read, Touch, Latch, Write, Trim (Touch/Trim), Write/Trim and
    // round to Off: the selector's order. Pro Tools' own order is unverified
    // (brain/research/protools-logic-key-bindings.md has no automation modes).
    bool step_automation_mode(int track, std::string& why);
    // The Clear button of a lane header and Clear All Automation on Track
    // (ADR-0372): the whole lane, whatever is selected, as one undo step.
    // `rolling` is the transport's, read by the caller as the command runs: a
    // writing mode (Touch, Latch, Write, Trim, Write/Trim) is refused while
    // it rolls, because the engine's writer is feeding the lane. On success
    // `why` says what was cleared, for the status line.
    bool clear_automation_lane(int track, int lane, bool rolling, std::string& why);
    bool clear_automation_track(int track, bool rolling, std::string& why);
    // Whether the lane has a point, for the button's disabled state.
    bool lane_has_points(int track, int lane) const;
    bool set_bus_gain(float db, std::string& why);

    // The end of the last region, or one minute when the session is empty.
    model::Frames session_end() const;
    // The playlist and region under `frame` on display track `track`.
    const model::Region* region_at(int track, model::Frames frame) const;

private:
    bool submit(const model::Operation& op, std::string& why);
    // The ids of `count` tracks from `first` down.
    bool selected_ids(int first, int count, std::vector<model::Id>& out, std::string& why) const;
    model::Frames snapped(model::Frames f) const;
    void clamp_scroll(ViewCause cause = ViewCause::Clamp);
    // The only writers of view_.scroll and scroll_y (edit_view_scroll.cpp).
    void set_scroll(ViewCause cause, double frame);
    void set_scroll_y(ViewCause cause, double pixels);
    void log_view(ViewCause cause);
    // Pages the view so `frame` is a tenth in from the left edge, when it
    // is off screen (as follow() pages).
    void reveal(model::Frames frame);
    const model::TrackEdit* track(int index) const;
    // `m` as one SetMix, or with the members `m`'s group links as one
    // Compound of SetMix: one revision, so the group moves together.
    // Alone is the one SetMix, whatever the group links.
    bool submit_mix(const model::TrackMix& m, GroupScope scope, std::string& why);
    // The region a command acts on: the selected one, else the one under
    // the insertion point on the selected track.
    const model::Region* target_region(int& track_index) const;
    // A single fade on `region`'s `end`, with the refusals every fade path
    // shares: a crossfaded end, a length past the other end's fade.
    bool set_region_fade(model::Id region, model::FadeEnd end, model::Frames length,
                         std::string& why);
    // Clear on a range that is exactly one fade or crossfade removes it.
    bool clear_fade_at_selection(bool& done, std::string& why);
    // The edit that removes the fade or crossfade on track `row` whose extent
    // is exactly the selected range; nothing when there is none.
    std::optional<model::Member> exact_fade(int row) const;
    // The Smart Tool's crossfade drag (edit_crossfade_drag.cpp), from a cut
    // between butted clips: the press, the move and the release that makes it.
    bool cut_zone(int row, const model::Region& r, double x, double x0, double x1) const;
    bool press_crossfade(const Hit& h, double x);
    void move_crossfade(double x);
    bool release_crossfade(const Drag& d, std::string& why);
    // Fades are planned into members first, across every selected track and
    // cut (edit_fade_plan.cpp), then submitted as one undo step or not at all.
    bool fade_tracks(std::vector<int>& out, std::string& why) const;
    bool collect_fade_targets(std::vector<TrackFadeTarget>& out, std::string& why) const;
    // Whole clips selected: each gets a fade in and a fade out.
    bool collect_clip_fades(std::vector<TrackFadeTarget>& out, std::string& why) const;
    bool plan_clip_fades(model::Id region, model::Frames length, const model::FadeShape* shape,
                         FadePlan& plan, std::string& why) const;
    void plan_clip_unfade(const TrackFadeTarget& t, FadePlan& plan) const;
    bool collect_track_fades(const model::TrackEdit& t, bool several,
                             std::vector<TrackFadeTarget>& out, std::string& why) const;
    bool plan_region_fade(model::Id region, model::FadeEnd end, model::Frames length,
                          const model::FadeShape* shape, FadePlan& plan, std::string& why) const;
    bool plan_crossfade(const TrackFadeTarget& t, model::Frames length, model::Align align,
                        const model::FadeShape* shape, FadePlan& plan, std::string& why) const;
    bool plan_fade_target(const TrackFadeTarget& t, model::Frames length, model::Align align,
                          const model::FadeShape* shape, FadePlan& plan, std::string& why) const;
    bool submit_fade_plan(FadePlan& plan, std::size_t targets, std::string& why);
    bool fade_at_insertion(model::FadeEnd end, std::string& why);
    // The tracks and range a clipboard edit acts on.
    struct Span {
        int first = -1, count = 0;
        model::Frames a = 0, b = 0;
        // The range's targets when they are not the run first..first+count
        // (Ctrl-clicked tracks, range_targets); empty means the run.
        std::vector<int> tracks{};
    };
    // A span's tracks, ascending: `tracks`, else the run.
    static std::vector<int> span_tracks(const Span& e);
    // The selection's tracks that exist: none without a selected track.
    int span() const;
    // A selected region's bounds on its track, else the selected tracks'
    // time range. `nothing_was` finishes the refusal ("... Nothing was cut.").
    bool edit_range(Span& span, const char* nothing_was, std::string& why) const;
    // One lane per track of `span`; false, and why, when no lane holds a
    // region.
    bool copy_lanes(const Span& span, Clipboard& out, const char* nothing_was,
                    std::string& why) const;
    // `span` becomes the selection: a range on its tracks, no region.
    void select_span(int first, int count, model::Frames a, model::Frames b);
    void reselect(const Span& e, model::Frames a, model::Frames b);
    bool shift_time(bool insert, std::string& why);
    bool extend_range(model::Frames a, model::Frames b, model::Frames show, std::string& why);
    void follow_clears(const std::vector<int>& rows, model::Frames a, model::Frames b,
                       std::vector<model::Member>& members,
                       std::vector<std::string>& left_names) const;
    std::vector<std::string> lanes_under_selection() const;
    void note_not_carried(const char* gesture, const std::vector<std::string>& lanes);
    // Shuffle's trim, move and spot: one compound with the ripple
    // (edit_shuffle_ops.h). A grouped clip is refused: its group would not ripple.
    bool group_picks(std::string& why);
    bool plan_shuffle_trim(const model::TrimRegion& op, std::vector<model::Member>& out, int& at,
                           std::string& why) const;
    bool plan_shuffle_move(const model::MoveRegion& op, std::vector<model::Member>& out,
                           std::string& why);
    bool submit_shuffle_move(const model::MoveRegion& op, std::string& why);
    // Trim / move through the mode: Shuffle ripples, the others send the one op.
    bool submit_trim(const model::TrimRegion& op, std::string& why);
    // Several trims (one per selected track) as one undo step, or none.
    bool submit_trims(const std::vector<model::TrimRegion>& ops, std::string& why);
    // Trim to the insertion point on every selected track that has a region there.
    bool trim_to_insertion(model::Edge edge, std::string& why);
    bool submit_place(const model::MoveRegion& op, std::string& why);
    // Shuffle moves regions, not the automation under them: names the tracks
    // whose lanes now sit out of step, as a held notice.
    void note_shuffle_automation(const char* gesture, int first, int count);
    void note_shuffle_automation(const char* gesture, const std::vector<int>& tracks);
    // One gesture's members as one Compound labelled `gesture`, refused
    // unsent past the member limit.
    bool submit_compound(std::vector<model::Member> members, const char* gesture,
                         const char* nothing_was, std::string& why);
    // `op` alone, or with `follow` (Automation Follows Edit) as one
    // Compound labelled `gesture`, so one undo step.
    bool submit_following(model::Member op, std::vector<model::EditAutomation> follow,
                          const char* gesture, const char* nothing_was, std::string& why);
    // follow_notice_ for `lanes` (lane_labels), once `gesture` went through.
    void note_left_behind(const char* gesture, const std::vector<std::string>& lanes);
    // A region move, its lanes following when Automation Follows Edit is on.
    bool submit_move(const model::MoveRegion& op, std::string& why);
    // The moves that carry a clip group with the clip `op` moves; false when
    // the clip is in no group.
    bool group_move_ops(const model::MoveRegion& op, std::vector<model::Member>& out) const;

    TimelineDocument& doc_;
    DeviceOutputs dev_;
    void refresh_rows() const;
    const RowPolicy* rows_ = nullptr;
    bool autolane_selected() const { return sel_.autolane >= 0; }
    // Cut, Copy, Paste and Clear on the selected lane's range: that lane on
    // every track the range covers that shows its lanes; the others are
    // appended to `hidden` by name. Several lanes' edits go as one Compound.
    std::vector<int> lane_range_tracks(std::vector<std::string>& hidden) const;
    // "Audio 1's Volume lane" on one track, "the selected Volume lanes" on several.
    std::string lane_range_label() const;
    bool submit_lane_ops(std::vector<model::EditAutomation> ops, const char* gesture,
                         const char* nothing_was, std::string& why);
    // follow_notice_ for the tracks `gesture` left alone, its lanes hidden.
    void note_lanes_hidden(const char* gesture, const std::vector<std::string>& tracks);
    // After an undo or redo step.
    void after_history_step();
    bool automation_copy(bool cut, std::string& why);
    bool automation_paste(std::string& why);
    bool automation_clear(std::string& why);
    bool press_takelane(const Hit& h, double x, std::string& why);
    bool release_swipe(const Drag& d, std::string& why);
    bool press_autolane(const Hit& h, double x, double y, std::string& why);
    bool release_autolane(const Drag& d, std::string& why);
    void move_autolane(double x, double y);
    // The Pencil on a clip's waveform (edit_gestures.cpp).
    bool press_pencil(const Hit& h, double x, double y, std::string& why);
    // A body press inside `before`'s range on one of its tracks keeps that
    // range and arms a range drag (edit_range_edits.cpp); false otherwise.
    bool press_range_move(const Selection& before, const Hit& h, model::Frames at);
    // The Trim and Grabber sub-modes (edit_tool_modes.cpp, ADR-0376). The
    // press starts a moded drag (`drag_.mode`) and sets `handled`; false for
    // `handled` leaves the press to the ordinary path. Move and release hand
    // a moded drag over before their own switch.
    bool press_tool_mode(const Hit& h, const Selection& before, double x, double y, std::string& why,
                         bool& handled);
    bool press_carry(const Hit& h, const Selection& before, double x, double y, std::string& why);
    bool release_carry(const Drag& d, std::string& why);
    void begin_region_drag(const Hit& h, double x, double y, Drag::Kind kind, Drag::Mode mode);

    // --- Edit groups (edit_group_link.cpp, ADR-0287 section 2) ---
    // `rows` and the audio tracks their active Edit groups link, ascending.
    std::vector<int> linked_rows(std::vector<int> rows) const;
    // `region`, then the clip with its start and end on each linked track.
    std::vector<model::Id> linked_regions(model::Id region) const;
    // Those, each whole with its clip group or loop.
    std::vector<model::Id> linked_unit(model::Id region) const;
    // The picked clips are one clip and what its Edit group links to it.
    bool linked_only(const Selection& s) const;
    bool linked_only() const { return linked_only(sel_); }
    // Several picks to edit one by one. Linked clips under Shuffle are not:
    // they share one span, which ripples on each track as a range does.
    bool picks_apart() const {
        return many_picked() && !(mode_ == EditMode::Shuffle && linked_only());
    }
    // The tracks an edit of the selected region reaches.
    std::vector<int> selected_region_rows() const;
    // The selected region's linked clips join it; the selected tracks' do
    // (`lead` the one selected on). Nothing changes without an Edit group.
    void link_picks();
    void link_rows(int lead);
    // Exactly `rows` (ascending) selected, the time selection kept.
    void set_rows(const std::vector<int>& rows);
    // Of the tracks now selected the operator chose `rows` only.
    void keep_choice(const std::vector<int>& rows);
    // The members `op` leaves alone, and the hidden ones it edits, by name.
    std::string link_note(const model::Operation& op) const;
    // The gestures on linked clips (edit_group_gestures.cpp).
    bool plan_linked_trims(const std::vector<model::Id>& ids, model::Edge edge, model::Frames to,
                           std::vector<model::TrimRegion>& out) const;
    void move_trim(double x);
    bool release_trim(const Drag& d, std::string& why);
    void move_fade(double x);
    bool release_fade(const Drag& d, std::string& why);
    bool shuffle_linked_move(const Drag& d, std::string& why);
    bool press_linked_carry(const Hit& h, const Selection& before, double x, double y);
    bool refuses_frozen_clips(const std::vector<model::Id>& ids, const char* nothing_was,
                              std::string& why) const;
    // The linked tracks with two clips that meet at `cut` too (edit_crossfade_drag.cpp).
    std::vector<int> rows_with_cut(int row, model::Frames cut) const;
    void move_tool_mode(double x);
    bool release_tool_mode(const Drag& d, std::string& why);
    bool release_stretch(const Drag& d, std::string& why);
    bool release_loop_trim(const Drag& d, std::string& why);
    // Several picked clips: the mouse (edit_picks.cpp), their drop on other
    // tracks (edit_picks_transfer.cpp) and the edits (edit_picks_edits.cpp).
    // live_picks is empty once another selection has replaced the picks.
    std::vector<model::Id> live_picks(const Selection& s) const;
    bool many_picked() const { return sel_.picking() && live_picks(sel_).size() >= 2; }
    bool press_picks(const Hit& h, const Selection& before, double x, double y, std::string& why,
                     bool& handled);
    void set_picks(const std::vector<model::Id>& ids, model::Id primary, int fallback_track);
    void release_pick_click(const Drag& d);
    void move_picks_drag(double x, double y);
    // A Shift press where a range would begin: `before` grows to the pointer,
    // in time and in tracks (edit_shift_extend.cpp). False: nothing to extend.
    bool press_extend(const Selection& before, const Hit& h, double x);
    bool release_picks_drag(const Drag& d, std::string& why);
    bool transfer_picks(const Drag& d, int rows, std::string& why);
    bool copy_picks(Clipboard& out, const char* nothing_was, std::string& why,
                    bool whole_group = false) const;
    bool plan_clear_picks(std::vector<model::Member>& out, std::vector<std::string>& left,
                          const char* gesture, const char* nothing_was, std::string& why);
    bool delete_picks(const char* gesture, const char* nothing_was, std::string& why);
    bool duplicate_picks(std::string& why);
    bool nudge_picks(int direction, std::string& why);
    bool picks_clip_gain(float db, bool absolute, std::string& why);
    bool shuffle_refuses_picks(const char* nothing_was, std::string& why) const;
    // A frozen playlist is not edited: true, with `why`, for such a track.
    bool refuses_frozen(int row, const char* nothing_was, std::string& why) const;
    bool release_separation(const Drag& d, std::string& why);
    // That drag in the hand and its drop (edit_range_transfer.cpp): another
    // row is transfer_range, the same row without Alt is shift_range.
    void move_range_drag(double x, double y);
    bool release_range_drag(const Drag& d, std::string& why);
    // Where a moved clip or range starts when its pointer asks for `start`:
    // the marked point when near, else snapped(). Ctrl and Alt together
    // place it freely, so together they do not copy.
    model::Frames placed(model::Frames start);
    bool drag_free() const { return drag_alt_ && free_values_; }
    // The clip gain line (edit_clip_gain_drag.cpp).
    bool press_gain_line(const Hit& h, const Selection& before, double x, double y);
    void move_clip_gain(double x, double y);
    bool release_clip_gain(const Drag& d, std::string& why);
    std::vector<model::Id> gain_drag_clips(const Drag& d) const;
    // A whole clip in the hand (edit_region_drag.cpp): the row under the
    // pointer, Ctrl or Alt to copy, Shift or the dead zone to hold the time.
    void move_region_drag(double x, double y);
    bool release_region_drag(const Drag& d, std::string& why);
    float pencil_level(const Drag& d, double y) const;
    bool release_pencil(const Drag& d, std::string& why);
    // The lane value under pixel `y` of lane `lane` of track `index`.
    float autolane_value_at(int index, int lane, double y) const;
    // Seeds the window of every shown lane that has none, from the lane's
    // value at the insertion point (refresh_rows calls it).
    void seed_lane_scales() const;
    void prune_lane_scales() const;
    mutable uint64_t lane_scales_revision_ = UINT64_MAX;
    bool lane_target(int& track, int& lane) const;
    bool change_lane_scale(int track, int lane, const LaneScale& to);
    bool free_values_ = false;
    std::optional<model::Frames> mark_;
    // A press on the gain line that turned out to be another gesture's.
    bool gain_line_passed_ = false;
    LaneSpan default_lane_span_ = LaneSpan::Db6;

    mutable ViewState view_;
    ViewState saved_view_;
    ViewNav nav_;
    bool has_saved_view_ = false;
    EditMode mode_ = EditMode::Slip;
    bool snap_ = false;
    bool automation_follows_edit_ = true;
    bool drag_alt_ = false, drag_shift_ = false;   // set_drag_keys
    std::string follow_notice_;
    std::string link_notice_;   // link_note of the last edit
    DipArgs dip_last_;
    Tool tool_ = Tool::Smart;
    TrimMode trim_mode_ = TrimMode::Standard;
    GrabMode grab_mode_ = GrabMode::Time;
    StretchSender stretch_sender_;
    StretchCapabilities stretch_caps_;
    GridValue grid_ = GridValue::Beat;
    NudgeController nudge_;
    Selection sel_;
    struct PickedMarker {
        model::Id id = 0;
        int track = -1;
        model::Frames start = 0, end = 0;
    };
    PickedMarker picked_marker_;
    void select_marker_section(const model::Marker& marker);
    // The picks a modifier press outside a clip's body would lose on a click.
    std::optional<Selection> keep_picks_;
    SelectionLink* link_ = nullptr;
    struct TempoStep {
        std::vector<model::TempoEntry> before, after;
    };
    bool tempo_step(bool undo, std::string& why);
    std::vector<TempoStep> tempo_undo_, tempo_redo_;
    Drag drag_;
    model::FadeShape fade_shape_ = model::FadeShape::Linear;
    model::FadeShape crossfade_shape_ = model::FadeShape::EqualPower;
    Clipboard clipboard_;
    std::function<std::string()> session_folder_;
    BringInFn bring_in_;
    void stamp_origin(Clipboard& clip) const;
    bool bring_clipboard_in(Clipboard& use, std::vector<model::Member>& ops,
                            std::shared_ptr<void>& writing, std::string& why);
    std::vector<AutomationClip> auto_clips_;
    std::set<model::Id> autolanes_open_;
    // Tracks whose lanes the operator closed while their row was tall enough
    // to disclose them on its own (RowSpec::lanes): they stay closed there.
    std::set<model::Id> autolanes_closed_;
    std::set<model::Id> comp_lanes_open_;
    LaneSelection lane_sel_;
    bool quick_swipe_ = false;
    int event_lane_ = 0;
    int repeat_count_ = 1;
    int loop_count_ = 3;
    void apply_marker_view(model::Id marker);
    bool go_to_clip_boundary(bool forward, std::string& why);
    void prune_marker_views();
    Locator locate_;
    MarkerViewStore* marker_views_ = nullptr;
    TrackHider hide_tracks_;
    Auditioner audition_;
    // View tools (view_tool_gestures.cpp).
    struct ViewDrag {
        bool active = false;
        double x0 = 0, y0 = 0, x = 0, y = 0;
    };
    ViewDrag view_drag_;
    uint64_t clipboard_serial_ = 0;
    model::Id spot_request_ = kNoId;
    const SampleSource* samples_ = nullptr;
    SampleEditSender sample_sender_;
    bool recording_ = false;
};

// The audio playlist `id` of `t`, or null.
const model::Playlist* audio_playlist(const model::TrackEdit& t, model::Id id);
// A track's take lanes: its playlists other than the active one, in their
// order, at most kMaxTakeLanes; none on a MIDI track.
constexpr std::size_t kMaxTakeLanes = 32;
std::vector<model::Id> take_lanes_of(const model::TrackEdit& t);

// --- fades, as the engine plays them ---
//
// The gain at `x` (0..1 through a fade-in) for each shape: the engine's own
// sonora::fade_in_gain() from common/base's sonora/fade_curve.h, the one
// definition engine/core plays, so the curve the timeline draws cannot drift
// from the gain the operator hears. engine/core's test_playback_mix pins the
// law's values.
float fade_gain(model::FadeShape shape, float x);
const char* fade_shape_name(model::FadeShape shape);
model::FadeShape next_fade_shape(model::FadeShape shape);

// Where a region's own fades are heard. A crossfade at an end replaces that
// end's fade (engine/control's plan builder), so it is 0 there and the
// crossfade is drawn instead: drawing both would show a fade nobody hears.
struct RegionFades {
    model::Frames in = 0, out = 0;
    model::FadeShape in_shape = model::FadeShape::Linear;
    model::FadeShape out_shape = model::FadeShape::Linear;
    const model::Crossfade* in_crossfade = nullptr;   // at the region's start
    const model::Crossfade* out_crossfade = nullptr;  // at its end
};
RegionFades region_fades(const model::Playlist& p, const model::Region& r);

// --- resolvers: command + snapshot -> one fully resolved operation ---
//
// These are what engine/control will run when it resolves a command
// (timeline-model.md, "Operations"). They clamp to what the model allows,
// so a gesture that went too far becomes the nearest valid edit instead of
// an error: a trim stops where the source's audio runs out, and a trim or a
// move into a neighbour overwrites it, as Slip and Grid do. Ids come from the caller (`spare_id`, used only when the move
// lands inside another region and must split it); a resolver never invents
// one.
bool resolve_move(const model::Snapshot& s, model::Id region, model::Frames to,
                  model::Id spare_id, model::MoveRegion& out);
bool resolve_trim(const model::Snapshot& s, model::Id region, model::Edge edge,
                  model::Frames to, model::TrimRegion& out);

}  // namespace sonora::ui
