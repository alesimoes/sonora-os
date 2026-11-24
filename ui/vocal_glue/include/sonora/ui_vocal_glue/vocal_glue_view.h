// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Vocal Glue window shows, as plain data (docs/design/vocal-glue-window.md,
// ADR-0312 Seat, ADR-0313 Harmony). The window draws this and decides
// nothing: every state, string and enabled flag of the spec's section 4 is
// computed in HarmonyModel and SeatModel and checked by a test per row, so
// the QML stays a drawing. The meter, cell and tone types are Tone Match's
// (ui/tone_match), reused, not copied.
#pragma once

#include <string>
#include <vector>

#include "sonora/ui_tone_match/tone_match_view.h"

namespace sonora::ui_vocal_glue {

using ui_tone_match::CellParam;
using ui_tone_match::CellSection;
using ui_tone_match::Tone;

// ---- Seat (spec 4.1) ------------------------------------------------------

enum class SeatState {
    Empty,
    Ready,
    NoReference,
    RateConverted,
    ReferenceInvalid,
    ReferenceTooShort,
    NoRegion,
    RegionSilent,
    Analysing,
    Converged,
    PartlyMatched,
    BudgetReached,
    Edited,
    NotEnoughSlots,
    Cancelled,
    Interrupted,
    Error,
    Applied,
};

const char* seat_state_name(SeatState s) noexcept;

// One of the nine feature rows (spec 2.4). A feature that was not measured
// reads "not measured", never a zero; the ducking row reads "off, not judged"
// while its block is unchecked.
struct FeatureRowView {
    std::string field;    // the report key, "vocal_to_bed_lu"
    std::string name;     // "Vocal to bed"
    Tone tone = Tone::None;
    std::string word;     // WITHIN / CLOSE / BEYOND, empty when not judged
    std::string readout;  // "+2.4 LU"
    std::string target;   // "+2 +/- 1 LU", "<= 3 LU", "8 to 14 dB"
    double fill = 0.0;    // distance / (2 x tolerance), 0..1
    std::string note;     // the analyzer's residual note, as given
    std::string rule;     // "ceiling 4 dB: amber up to 8 dB"
    bool judged = false;
};

struct BlockView {
    std::string id;       // "eq", "aux.reverb", "cut.1", "bus.duck"
    std::string name;     // our plugin name, or the bed track's name
    std::string target;   // where it goes: the lead, "Glue Room", a bed track
    std::string summary;  // the two or three values that matter
    bool checked = false;
    bool enabled = true;  // the checkbox can change
    bool edited = false;
    bool optional = false;
    bool editable = false;  // has cells to open
    std::string note;       // why it is off, for a disabled block
};

struct GroupView {
    std::string id;     // vocal, sends, cuts, duck
    std::string title;  // "VOCAL CHAIN"
    bool checked = false;
    bool partial = false;
    bool enabled = true;
    std::string note;
    std::vector<BlockView> blocks;
};

struct SeatEnabled {
    bool choose_track = false;
    bool analyse = false;
    bool stop = false;
    bool choose_reference = false;
    bool isolation = false;
    bool suggest = false;
    bool use_region = false;
    bool handles = false;
    bool edit = false;  // checkboxes and cells
    bool ab = false;
    bool apply = false;
    bool cancel = false;
    bool open_insert_panel = false;
    bool close = false;
    bool help = true;
};

struct SeatView {
    SeatState state = SeatState::Empty;
    std::string status;
    bool held = false;   // a refusal the operator must see
    bool alarm = false;  // the status is an error, in the alarm colour
    SeatEnabled enabled;

    std::string lead_name;
    std::string bed_text;  // "23 tracks, summed as the mix plays now, offline"
    std::string region_text;
    bool region_confirmed = false;
    bool region_suggested = false;
    double region_start_s = 0.0;
    double region_end_s = 0.0;
    std::string reference_name;  // verbatim, "none (optional)" when none
    bool has_reference = false;
    bool isolation_on = false;

    bool show_progress = false;
    int evaluation = 0;
    int budget = 0;
    std::string progress_text;

    std::vector<FeatureRowView> features;
    int within_count = 0;
    int judged_count = 0;
    std::vector<GroupView> groups;
    int checked_count = 0;
    int block_count = 0;
    std::string apply_label;  // "Apply 6"
    std::string ab_note;      // why A/B is off
    std::string gain_text;    // loudness match, only with a render path
    bool ab_after = false;
};

// ---- Harmony (spec 4.2) ---------------------------------------------------

enum class HarmonyState {
    NoVocal,
    LeadUnusable,
    KeyUnknown,
    KeyDetecting,
    KeyFailed,
    KeyCertain,
    KeyUncertain,
    KeyConfirmed,
    NoShifter,
    NoVoice,
    Ready,
    Rendering,
    Rendered,
    RenderInterrupted,
    RenderFailed,
    Added,
};

const char* harmony_state_name(HarmonyState s) noexcept;

struct VoiceRowView {
    int index = 0;
    bool use = true;
    int degree = 0;
    std::string interval_text;  // "+2 third above"
    double level_db = -12.0;
    std::string level_text;     // "-12.0 dB"
    double pan = 0.0;
    std::string pan_text;       // "R 40 %"
    double timing_ms = 15.0;
    double cents = 8.0;
    double vibrato = 0.6;
    std::string humanise_text;  // "timing 15 ms   pitch 8 ct   vibrato 0.6 (not applied)"
};

struct HarmonyEnabled {
    bool choose_track = false;
    bool detect_key = false;
    bool key_controls = false;  // tonic and mode
    bool confirm = false;
    bool use_detected = false;
    bool presets = false;
    bool voices = false;
    bool add_voice = false;
    bool render = false;
    bool cancel = false;  // stops a job: detection or render
    bool preview = false;
    bool add_tracks = false;
    bool open_folder = false;
    bool close = false;
    bool help = true;
};

struct HarmonyView {
    HarmonyState state = HarmonyState::NoVocal;
    std::string status;
    bool held = false;
    bool alarm = false;
    bool caution = false;
    HarmonyEnabled enabled;

    std::string lead_name;
    // key
    bool key_known = false;
    int tonic = 0;
    bool minor = false;
    std::string key_text;         // "D major", "Key uncertain", "detecting"
    std::string key_label;        // "confirmed" or ""
    double confidence = 0.0;
    std::string confidence_text;  // "confidence 0.82"
    bool uncertain = false;
    bool confirmed = false;
    std::string key_source;       // "Detected from the mix and the lead's own pitches"

    int preset = 0;
    std::vector<VoiceRowView> voices;
    std::string voice_count_text;  // "2 of 4"
    double low_cut_hz = 200.0;
    std::string low_cut_text;
    double formant_st = 0.0;
    std::string formant_text;
    std::string formants_label;  // "Formants: preserved"
    bool vibrato_disabled = true;

    std::string notes_text;  // segments that follow the lead
    std::vector<std::string> warnings;

    bool show_progress = false;
    double progress = 0.0;
    std::string progress_text;
    std::string render_label;  // "Render" / "Render 2 voices"
    int rendered_voices = 0;
    std::string preview_note;  // why Preview is off
    std::string folder_name;   // "Lead Vox Harmony"
};

}  // namespace sonora::ui_vocal_glue
