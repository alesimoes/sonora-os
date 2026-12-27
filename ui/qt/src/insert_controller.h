// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window's insert slots, without the window (ADR-0012 checklist 6):
// which plugin sits in which of a track's slots A to J, what the engine
// says about it, and turning a click, a drag or a slider into an
// operation on the TimelineDocument or a PluginParameterChange. No Qt, so
// test_inserts checks every one of them by calling it.
//
// The workflow is Pro Tools' (ADR-0004: reproduced deliberately, never its
// code): click an empty slot to choose a plugin, Ctrl-click (Command on a
// Mac keyboard) to bypass, Ctrl+Start-click to make it inactive, drag to
// move it to another slot or track, Alt-drag to copy it there with its
// settings. Improved where it is clumsy: the chooser groups by category and
// searches, and a plugin that cannot go on this track is shown with the
// reason rather than left out.
//
// What is model state and what is not (ADR-0012 §6.3, owner decision O1's
// default): structure (add, remove, move, replace, active) is an undo step;
// bypass and parameter values are mix state, saved and never undone, as a
// fader is. A parameter drag sends PluginParameterChange while it runs and
// records the gesture's end with one SetInsertParams.
//
// What the engine says: the catalog (the plugins it can host), a standing
// fault per insert by id, and each slot's flags and latency in the state
// block. A slot the state block calls down shows faulted even before the
// fault's text arrives, and says that it has no reason yet: a slot that
// looked healthy while its plugin was down would be a control that lies.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "engine_adapter.h"
#include "timeline_document.h"

namespace sonora::ui {

// "A" to "J".
std::string slot_letter(int slot);

// What one slot shows.
struct SlotView {
    bool present = false;
    model::Id insert = kNoId;
    std::string name;            // the plugin's, as the insert was made
    bool active = true;          // in the chain (Pro Tools' active)
    bool bypass = false;
    bool faulted = false;        // down: crashed, refused, missing, hosting off
    bool missing = false;        // the plugin is not installed here
    bool restarting = false;
    bool running = false;
    std::string fault;           // why it is down, in the engine's words
    uint32_t latency_frames = 0;
    uint32_t touches_unmapped = 0;   // touches of it the session could not map
    bool has_catalog_entry = false;   // the catalog knows the plugin
    bool widens = false;   // it makes this mono track stereo (ADR-0367)
};

// A plugin name in at most `max_chars` characters, for a slot on a narrow
// strip: the name itself when it fits; else its words run together and
// their inner lower-case vowels dropped from the end until it fits
// ("Fake Compressor" in 8 is "FkCmprss"); else cut. A slot is ten
// characters wide at 18 strips, and "Fake C..." names nothing.
std::string short_plugin_name(const std::string& name, std::size_t max_chars);
// The name a strip's slot shows: without the "AS " / "Sonora " every plug-in
// of ours shares and without the channel count, words kept whole. The slot
// elides it; the whole name is in its tooltip.
std::string strip_plugin_name(const std::string& name);

// The value text a parameter shows, and where it sits on its control:
// labels for stepped values, On/Off for a toggle, the number and its unit
// for a continuous one. A VST3 continuous value is normalised (ADR-0012
// §5.2) and its plain value is the plugin's to compute, so it reads as a
// percentage of the travel and never with the plugin's unit: "50 %" is
// true, "0.50 dB" would not be.
std::string param_text(const api::PluginInfo& plugin, const api::PluginParam& p, float value);
// 0..1 along the control; logarithmic parameters on a log scale.
float param_position(const api::PluginParam& p, float value);
// The value at a control position, clamped to the range and snapped to a
// step when the parameter has steps.
float param_value_at(const api::PluginParam& p, float position);
// The step a stepped value is on, from 0; -1 for a continuous parameter.
int param_step(const api::PluginParam& p, float value);
// The value of step `i`.
float param_step_value(const api::PluginParam& p, int i);

// How the generic editor draws a parameter (ADR-0011 §2.6), from the
// catalog alone, so no plugin needs a hand-drawn panel. A toggle is a
// switch; a few labelled steps are a row of choices, all of them in view;
// anything else is a knob, which snaps when the parameter has steps (an
// enum of twelve values would not fit as a row).
enum class ParamControl { Knob, Toggle, Choices };
constexpr int kMaxChoicesInRow = 6;
ParamControl param_control(const api::PluginParam& p);
// Where a knob's lit arc starts, 0..1: the zero of a range that spans it
// (a gain of -24 to +24 dB lights from the top), else the bottom.
float param_origin(const api::PluginParam& p);

class InsertController {
public:
    explicit InsertController(TimelineDocument& doc);

    TimelineDocument& document() { return doc_; }
    const model::Snapshot& snapshot() const { return doc_.snapshot(); }

    // Where a PluginParameterChange goes: the engine, through the shell.
    using ParamSender = std::function<void(model::Id insert, const std::string& key, float value)>;
    void set_param_sender(ParamSender s) { send_param_ = std::move(s); }

    // --- what the engine says ---
    void set_catalog(const api::PluginCatalog& c);
    bool has_catalog() const { return has_catalog_; }
    const std::vector<api::PluginInfo>& plugins() const { return catalog_.plugins; }
    const api::PluginInfo* find_plugin(const model::PluginRef& ref) const;
    // The insert that makes mono strip `t` stereo (the first active one
    // whose plug-in widens), 0 for none (ADR-0367).
    model::Id widening_insert(int t) const;
    // Empty text clears it. Returns true when it changed.
    bool set_fault(model::Id insert, const std::string& text);
    // A new connection replays the faults that stand; the old ones go first.
    void clear_faults() { faults_.clear(); }
    // The state block's insert slots and compensation. Returns true when
    // anything a slot or a readout shows changed.
    bool set_frame(const EngineFrame& f, bool alive);

    // --- what a slot shows ---
    int track_count() const { return static_cast<int>(snapshot().edit->tracks.size()); }
    // Every strip with insert slots (ADR-0244): the tracks, then each aux
    // return in display order, then the Master; a strip index below is one
    // of these. Beyond the tracks there is no automation lane and no key.
    int strip_count() const;
    // The display name of strip `index` ("Master" for the Master).
    std::string strip_name(int index) const;
    uint16_t strip_channels(int index) const;
    // Where an insert is now: display track and slot. False when it is gone.
    bool locate(model::Id insert, int& track, int& slot) const;
    SlotView slot(int track, int slot) const;
    // The track's chain latency as the engine last published it, IPC block
    // included; -1 when the engine is not there to say.
    int64_t track_latency(int track) const;
    // Touches the strip's plug-in host lost; 0 when unknown or none.
    uint32_t track_touches_lost(int track) const;
    int64_t compensation() const { return alive_ ? compensation_ : -1; }
    int64_t compensation_shortfall() const { return alive_ ? shortfall_ : 0; }
    bool plugins_disabled() const { return alive_ && plugins_disabled_; }

    // --- the plugin chooser ---
    // The group headings (plugin_groups.h) that have a plugin to list on
    // display track `track`, in display order. `show_all` also counts the
    // plugins that do not fit it.
    std::vector<std::string> categories(int track, bool show_all) const;
    // Indices into plugins(), in group order and by name inside a group: the
    // ones that fit `track` (or all of them with `show_all`), in `group`
    // (empty: all) and whose name, vendor, group or category contains `search` (any case).
    std::vector<int> browse(const std::string& group, const std::string& search, int track,
                            bool show_all) const;
    // The plugins `browse` leaves out only because they do not fit `track`
    // (the ones "Show all formats" would add), for the same group and search.
    std::vector<int> hidden(const std::string& group, const std::string& search, int track) const;
    // Why plugin `index` cannot go on display track `track`; empty when it can.
    std::string refusal(int index, int track) const;

    // --- structure: each one undo step ---
    bool add(int track, int slot, int plugin, std::string& why);
    // Several inserts as one step (Tone Match, ADR-0309), built by the caller
    // as a Compound over these helpers (insert_controller_chain.cpp).
    // The empty slots of display track `track`, in order A to J.
    std::vector<uint8_t> free_slots(int track) const;
    // The id an operation names display track `track` by; 0 when none.
    model::Id track_op_id(int track) const;
    // The catalog's plugin with exactly this id and the parameter keys it
    // has; false when the catalog does not list it.
    bool find_plugin_by_id(const std::string& id, model::PluginRef& ref, std::vector<std::string>& keys) const;
    model::Id reserve_id() { return doc_.reserve_id(); }
    bool submit(const model::Operation& op, std::string& why) { return doc_.submit(op, why); }
    bool submit_acked(const model::Operation& op, TimelineDocument::EditDone done, std::string& why) {
        return doc_.submit_acked(op, std::move(done), why);
    }
    uint64_t session_generation() const { return doc_.session_generation(); }
    bool replace(int track, int slot, int plugin, std::string& why);
    bool remove(int track, int slot, std::string& why);
    bool move(int from_track, int from_slot, int to_track, int to_slot, std::string& why);
    // Alt-drag: the plugin and its values onto another slot, a new insert.
    // The source's state is flushed from its running plugin first, so the
    // copy holds what the operator hears. `done` runs once, now or after
    // the engine answers; on success its text is a caution when the copy
    // differs from its source (a follow-up step refused) or took the last
    // saved state because the plugin's own could not be had. A copy whose
    // wait spans another session arriving copies nothing.
    using Done = std::function<void(bool ok, const std::string& text)>;
    void copy(int from_track, int from_slot, int to_track, int to_slot, Done done);
    bool set_active(int track, int slot, bool active, std::string& why);

    // --- values: mix state, never undone ---
    bool toggle_bypass(int track, int slot, std::string& why);

    // --- parameters ---
    const api::PluginInfo* plugin_of(model::Id insert) const;
    // What the panel shows: the value being dragged, else the document's,
    // else the plugin's default.
    float value(model::Id insert, const api::PluginParam& p) const;
    // Whether the insert's track has an automation lane for the parameter
    // (ADR-0027 section 5); read from the document, nothing is asked of the engine.
    bool has_lane(model::Id insert, const std::string& key) const;
    // A gesture: begin, any number of sets (each a PluginParameterChange),
    // end (one SetInsertParams with the insert's whole list).
    bool param_begin(model::Id insert, std::string& why);
    bool param_set(model::Id insert, const std::string& key, float value, std::string& why);
    bool param_end(std::string& why);
    bool gesture_running() const { return gesture_insert_ != kNoId; }

    // --- presets (ADR-0393, insert_controller_presets.cpp) ---
    // The insert's values now, by key: every parameter the document can hold.
    std::map<std::string, float> values_of(model::Id insert) const;
    // Sets `values` as one edit-undo step named after the preset. Keys the
    // plug-in does not have are ignored; values are held to their range and
    // steps; the engine posts what changed to the running plug-in. Nothing to
    // change is a success with no step. False, with `why`, while a control is
    // being moved or when the plug-in's parameters are unknown.
    bool load_values(model::Id insert, const std::string& name,
                     const std::map<std::string, float>& values, std::string& why);

    // --- telemetry (ADR-0057): what the insert's plugin publishes ---
    // A frame older than this reads as none: a meter that stopped moving
    // because nothing arrives must not look like a quiet signal.
    static constexpr uint64_t kTelemetryStaleNs = 1'000'000'000ull;
    // Keeps the latest frame of `f.insert`, stamped `now_ns`. True when it
    // replaced one (the panel redraws); a frame for an insert the document
    // does not have is dropped.
    bool set_telemetry(const api::PluginTelemetry& f, uint64_t now_ns);
    // The insert's latest frame, or null when none arrived or the last one is
    // older than kTelemetryStaleNs at `now_ns`. `ever` says whether any frame
    // ever came (so "waiting" and "stopped" are told apart).
    const api::PluginTelemetry* telemetry(model::Id insert, uint64_t now_ns, bool* ever = nullptr) const;
    void clear_telemetry() { telemetry_.clear(); }
    // Forgets the frames and A/B sets of inserts the document no longer has:
    // a session opened in their place must not inherit them.
    void prune_inserts();

    // --- A/B compare ---
    // Two parameter sets of one insert. B starts as a copy of A; toggling
    // keeps what the plugin sounds like now in the set being left and plays
    // the other, as one gesture (one undo step, and the engine hears each
    // value). Per insert, for the panel being open: reset by compare_reset().
    char compare_slot(model::Id insert) const;
    // False, with `why`, when a control is being moved or the plugin's
    // parameters are unknown (no catalog entry).
    bool compare_toggle(model::Id insert, std::string& why);
    void compare_reset() { compare_.clear(); }
    // The slot the chooser lists for (-1: the track's own width), so a
    // plug-in is judged at the width the chain has there (ADR-0367).
    void set_browse_slot(int slot) { browse_slot_ = slot; }
    // Whether `p` fits strip `t`'s chain at the browse slot.
    bool fits_at(const api::PluginInfo& p, const model::TrackEdit& t) const;
    // Strip `index`'s channels; 0 when there is no such strip.
    uint16_t track_channels(int index) const {
        const model::TrackEdit* t = track(index);
        return t == nullptr ? 0 : t->channels;
    }

private:
    int browse_slot_ = -1;
    // A strip as a TrackEdit: the track, or the return's or Master's chain
    // (model::bus_chain_track, master_chain_track), cached per edit state.
    const model::TrackEdit* track(int index) const;
    // The chooser's one listing rule: fits the strip, or everything if show_all.
    bool listed(const api::PluginInfo& p, int track, bool show_all) const;
    // The id an operation names strip `index` by (the Master: 0), and back.
    model::Id strip_id(int index) const;
    int strip_index(model::Id op_id) const;
    struct TrackState;
    const TrackState* state_of(int index) const;
    const model::Insert* insert_at(int track, int slot) const;
    const model::Insert* find(model::Id insert, int* track_index = nullptr) const;
    bool target_slot(int track, int slot, std::string& why) const;

    TimelineDocument& doc_;
    ParamSender send_param_;
    api::PluginCatalog catalog_;
    bool has_catalog_ = false;
    std::map<model::Id, std::string> faults_;

    bool alive_ = false;
    bool plugins_disabled_ = false;
    int64_t compensation_ = 0;
    int64_t shortfall_ = 0;
    struct TrackState {
        uint32_t latency = 0;
        uint32_t touches_lost = 0;
        std::array<InsertSlotSnapshot, kInsertSlotCount> cells{};
        bool operator==(const TrackState& o) const {
            if (latency != o.latency || touches_lost != o.touches_lost) return false;
            for (std::size_t i = 0; i < cells.size(); ++i) {
                if (cells[i].flags != o.cells[i].flags ||
                    cells[i].latency_frames != o.cells[i].latency_frames ||
                    cells[i].touches_unmapped != o.cells[i].touches_unmapped) {
                    return false;
                }
            }
            return true;
        }
    };
    std::vector<TrackState> tracks_;
    // The returns' chains in engine order, then the Master's.
    std::vector<TrackState> chains_;
    mutable std::shared_ptr<const model::EditState> strips_of_;
    mutable std::vector<std::shared_ptr<const model::TrackEdit>> strips_;

    model::Id gesture_insert_ = kNoId;
    std::map<std::string, float> gesture_;   // by key, the values moved

    struct Stamped {
        api::PluginTelemetry frame;
        uint64_t at_ns = 0;
    };
    std::map<model::Id, Stamped> telemetry_;
    struct Compare {
        char slot = 'A';
        std::map<std::string, float> sets[2];
    };
    std::map<model::Id, Compare> compare_;
};

}  // namespace sonora::ui
