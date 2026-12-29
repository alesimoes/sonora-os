// SPDX-License-Identifier: GPL-3.0-or-later
#include "param_tables.h"

#include "sonora/finisher/processor.h"
#include "sonora/native/finisher.h"
#include "sonora/native/finisher_telemetry.h"
#include "sonora/native/processor_base.h"

#include <limits>

namespace sonora::native::finisher_tables {

namespace {

using namespace finisher_params;
namespace ui = finisher_ui;

const char* const kTargetChoices[] = {"Profile", "File"};
const char* const kQualityChoices[] = {"Live", "High"};
const char* const kEngineChoices[] = {"Classic", "Modern"};
// The `role` choices (Track, Modern): "None" and then the role profiles in
// the order of data/profiles_track.json (test_native_finisher_roles checks
// both against the data). Appended only; a saved session stores the index.
const char* const kRoleChoices[] = {"None",       "Vocal lead", "Vocal backs", "Bass",          "Guitar base",
                                    "Snare",      "Kick",       "Drum bus",    "Guitar riff",   "Toms",
                                    "Hi-hat",     "Overheads",  "Keys",        "Vocal texture", "Guitar lead",
                                    "Guitar clean", "Guitar bus", "Vocal bus",   "Reverb return"};
constexpr std::uint32_t kRoleChoiceCount = sizeof(kRoleChoices) / sizeof(kRoleChoices[0]);
// The Master's `role` (plan finisher.role_rack S8): None is the `profile`
// choice alone, Dense is the mix-bus profile of the Modern seed.
const char* const kMasterRoleChoices[] = {"None", "Dense"};

// The `profile` choices. The names are the data files' English names and
// the ids below are their ids, in the files' order: the choice index is the
// profile's place in the file (test_profiles checks both against the data).
// A profile added to a file is appended here; ids are never reordered,
// since a saved session stores the index.
const char* const kMasterProfiles[] = {"Balanced", "Warm", "Bright", "Acoustic", "Electronic", "Rock"};
const char* const kMasterProfileIds[] = {"balanced", "warm", "bright", "acoustic", "electronic", "rock"};
const char* const kTrackProfiles[] = {"Vocal",  "Electric guitar", "Acoustic guitar", "Bass",
                                      "Drums",  "Keys",            "Strings and pads"};
const char* const kTrackProfileIds[] = {"vocal", "guitar_electric", "guitar_acoustic", "bass",
                                        "drums", "keys",            "strings"};
constexpr std::uint32_t kMasterProfileCount = sizeof(kMasterProfiles) / sizeof(kMasterProfiles[0]);
constexpr std::uint32_t kTrackProfileCount = sizeof(kTrackProfiles) / sizeof(kTrackProfiles[0]);

// 50 ms on the continuous controls: the core takes values at hop
// boundaries and smooths every correction itself, so the ramp only keeps a
// sweep from being a step at the deciders' input.
#define FIN_PARAM(id, name, unit, taper, lo, hi, def, fmt) \
    {id, name, unit, taper, lo, hi, def, 50.0f, true, false, false, fmt, nullptr, 0}
#define FIN_TOGGLE(id, name, def) \
    {id, name, Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, def, 50.0f, true, false, false, "%.0f", nullptr, 0}
#define FIN_CHOICE(id, name, choices, count) \
    {id, name, Unit::Choice, Taper::Stepped, 0.0f, static_cast<float>((count)-1), 0.0f, 0.0f, true, false, false, \
     "%.0f", choices, count}

#define FIN_COMMON(profiles, profile_count)                                                              \
    kBypassParam,                                                                                        \
    FIN_PARAM("depth", "Amount", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 60.0f, "%.0f %%"),         \
    FIN_PARAM("range", "Range", Unit::Decibel, Taper::Linear, 0.5f, 6.0f, 4.0f, "%.1f dB"),             \
    FIN_PARAM("speed", "Speed", Unit::Ratio, Taper::Log, 0.5f, 4.0f, 1.0f, "%.2fx"),                    \
    FIN_PARAM("low", "Low limit", Unit::Hertz, Taper::Log, 30.0f, 16000.0f, 30.0f, "%.0f Hz"),          \
    FIN_PARAM("high", "High limit", Unit::Hertz, Taper::Log, 30.0f, 16000.0f, 16000.0f, "%.0f Hz"),     \
    FIN_PARAM("open", "Open", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 50.0f, "%.0f %%"),            \
    FIN_PARAM("dynamics", "Dynamics", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 30.0f, "%.0f %%"),    \
    FIN_TOGGLE("match", "A/B match", 0.0f),                                                              \
    FIN_CHOICE("target", "Target", kTargetChoices, 2),                                                   \
    FIN_CHOICE("profile", "Profile", profiles, profile_count)

// New in state version 2 (ADR-0356): on for a new instance, off for a state
// that predates it (absent_value), so an old mix is not changed.
#define FIN_LEVEL_MATCH_PARAM \
    {"level_match", "Level match", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 50.0f, true, false, false, \
     "%.0f", nullptr, 0, 0.0f}

// ADR-0356 section 10: no absent_value, so a state saved before them opens
// with the cut on at 30 Hz, as the owner asked.
#define FIN_LOW_CUT_PARAMS                                                                          \
    FIN_TOGGLE("low_cut", "Low cut", 1.0f),                                                         \
    FIN_PARAM("low_cut_hz", "Low cut frequency", Unit::Hertz, Taper::Log, 20.0f, 120.0f, 30.0f, "%.0f Hz")

// ADR-0356 section 11, state version 3. Default Classic, not only
// absent_value: a session stores insert values as port keys and a key it
// lacks stays at the port default, so any other default would move an old
// mix. Modern is chosen explicitly. Not automatable: a switch is an act of
// the operator, one undo step, never a lane.
#define FIN_ENGINE_PARAM \
    {"engine", "Engine", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.0f", \
     kEngineChoices, 2, 0.0f}

// Plan finisher.role_rack S1: the Modern path macros (macros.h). Default
// 100 % (the paths as the profile has them) for a new instance; absent
// from a state, 0 %, so a state saved before them sounds as it did.
#define FIN_MACRO_PARAM(id, name) \
    {id, name, Unit::Percent, Taper::Linear, 0.0f, 200.0f, 100.0f, 50.0f, true, false, false, "%.0f %%", \
     nullptr, 0, 0.0f}

// Plan finisher.role_rack S2. `role` is not automatable (a different
// profile is a different sound, like `engine`); absent = None. `paths_on`
// is default on for a new instance and off for a state that predates it;
// not automatable either: the bank fades the paths over 50 ms itself.
#define FIN_ROLE_PARAM \
    {"role", "Role", Unit::Choice, Taper::Stepped, 0.0f, static_cast<float>(kRoleChoiceCount - 1), 0.0f, 0.0f, \
     false, false, false, "%.0f", kRoleChoices, kRoleChoiceCount, 0.0f}
// Plan finisher.role_rack S8, Master only, Modern's: `role` Dense picks the
// mix-bus profile; `glue` scales its glue stage (tape and bus compressor,
// glue.h), 100 % as the profile has it, 0 % = off. Absent = None / 0: a
// state that predates them sounds as it did. Neither is automatable: the
// stage crossfades a change itself.
#define FIN_MASTER_ROLE_PARAM \
    {"role", "Role", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.0f", \
     kMasterRoleChoices, 2, 0.0f}
#define FIN_GLUE_PARAM \
    {"glue", "Glue", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 50.0f, true, false, false, "%.0f %%", \
     nullptr, 0, 0.0f}
// ADR-0356 section 16, Master only, Modern's: the Loudness stage's macro
// (modern/loudness.h). Unlike FIN_MACRO_PARAM, default 0 (a new instance is
// as loud as before) and not automatable (the G4 builder sets it once; the
// stage ramps a change over 20 ms itself). Absent = 0.
#define FIN_LOUD_PARAM \
    {"loud", "Loudness", Unit::Percent, Taper::Linear, 0.0f, 200.0f, 0.0f, 20.0f, false, false, false, "%.0f %%", \
     nullptr, 0, 0.0f}
// ADR-0356 section 17, Master only, Modern's: the Level trim and the Tone
// tilt (modern/trim.h, modern/tone.h). Default 0 and absent 0 (neither stage
// runs), not automatable (the acceptance builder sets them once; each stage
// ramps a change over 20 ms itself).
#define FIN_TRIM_PARAM \
    {"trim", "Level", Unit::Decibel, Taper::Linear, -12.0f, 6.0f, 0.0f, 20.0f, false, false, false, "%+.1f dB", \
     nullptr, 0, 0.0f}
#define FIN_TILT_PARAM \
    {"tilt", "Tilt", Unit::Percent, Taper::Linear, -100.0f, 100.0f, 0.0f, 20.0f, false, false, false, "%+.0f %%", \
     nullptr, 0, 0.0f}
#define FIN_PATHS_ON_PARAM \
    {"paths_on", "Paths", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 1.0f, 0.0f, false, false, false, "%.0f", \
     nullptr, 0, 0.0f}

// Analyze (ADR-0356 section 20): a count, so that each press is a change.
// Absent = 0 = follow, as every session from before it.
#define FIN_HOLD_PARAM \
    {"hold", "Analyze", Unit::None, Taper::Stepped, 0.0f, 9999.0f, 0.0f, 0.0f, false, false, false, "%.0f", \
     nullptr, 0, 0.0f}

// Plan finisher.role_rack S3: Learn's bias per tone band. Visible, so the
// operator edits and automates it like any knob; 0 by default and when
// absent (a state without them sounds as it did).
#define FIN_LEARN_PARAM(id, name) \
    {id, name, Unit::Decibel, Taper::Linear, -6.0f, 6.0f, 0.0f, 50.0f, true, false, false, "%+.1f dB", \
     nullptr, 0, 0.0f}

// Plan finisher.role_rack S2b: the role's `recording` taste entries. Off by
// default and when absent: they belong to the recording the role was
// measured on, so only Learn (which writes it) or a session saved with it on
// applies them. Not automatable: the bank crossfades a switch itself.
#define FIN_LEARN_TASTE_PARAM \
    {"learn_taste", "Recording taste", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, \
     "%.0f", nullptr, 0, 0.0f}

// ADR-0356 section 19 (plan finisher.role_rack 11h), Modern's: the Master's
// Air, high cut and Notes, the Track's Width and high cut. Default = absent =
// neutral (the stage is not run), so a state saved before them, and a new
// instance, sound as before. Not automatable: the rack tools set them once
// and each stage ramps a change over 20 ms itself.
const char* const kSlopeChoices[] = {"12 dB/oct", "24 dB/oct", "48 dB/oct"};
#define FIN_S19_PARAM(id, name, unit, taper, lo, hi, def, fmt) \
    {id, name, unit, taper, lo, hi, def, 20.0f, false, false, false, fmt, nullptr, 0, def}
#define FIN_S19_HICUT(slope_def)                                                                            \
    FIN_S19_PARAM("hicut_hz", "High cut", Unit::Hertz, Taper::Log, 4000.0f, 22000.0f, 22000.0f, "%.0f Hz"), \
    {"hicut_slope", "Slope", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, slope_def, 0.0f, false, false, false,   \
     "%.0f", kSlopeChoices, 3, slope_def}
#define FIN_S19_NOTE(n, hz)                                                                                       \
    FIN_S19_PARAM("note" #n "_hz", "Note " #n, Unit::Hertz, Taper::Log, 40.0f, 16000.0f, hz, "%.0f Hz"),          \
    FIN_S19_PARAM("note" #n "_db", "Note " #n " gain", Unit::Decibel, Taper::Linear, -12.0f, 9.0f, 0.0f, "%+.1f dB"), \
    FIN_S19_PARAM("note" #n "_q", "Note " #n " Q", Unit::Q, Taper::Log, 0.5f, 12.0f, 2.0f, "%.2f")

const ParamInfo kMasterParams[kMasterCount] = {
    FIN_COMMON(kMasterProfiles, kMasterProfileCount),
    FIN_PARAM("width", "Width", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 50.0f, "%.0f %%"),
    FIN_PARAM("ambience", "Ambience", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 0.0f, "%.0f %%"),
    FIN_PARAM("balance", "Balance", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, "%.0f %%"),
    FIN_TOGGLE("guard", "Ceiling on", 1.0f),
    FIN_PARAM("ceiling", "Ceiling", Unit::Decibel, Taper::Linear, -6.0f, 0.0f, -0.3f, "%.1f dB"),
    // Applies at the next prepare(): High changes the latency.
    {"quality", "Quality", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f",
     kQualityChoices, 2},
    FIN_LEVEL_MATCH_PARAM,
    // A state that predates it keeps the sample-peak ceiling it ran with
    // (clamped to -3..0), ADR-0356 decision 12; a new instance is -1 dBTP.
    {"ceiling_dbtp", "True-peak ceiling", Unit::Decibel, Taper::Linear, -3.0f, 0.0f, -1.0f, 50.0f, true, false,
     false, "%.1f dBTP", nullptr, 0, std::numeric_limits<float>::quiet_NaN(), "ceiling"},
    FIN_LOW_CUT_PARAMS,
    FIN_ENGINE_PARAM,
    FIN_MASTER_ROLE_PARAM,
    FIN_GLUE_PARAM,
    FIN_LOUD_PARAM,
    FIN_TRIM_PARAM,
    FIN_TILT_PARAM,
    FIN_S19_PARAM("air", "Air", Unit::Decibel, Taper::Linear, -12.0f, 6.0f, 0.0f, "%+.1f dB"),
    FIN_S19_PARAM("air_hz", "Air freq", Unit::Hertz, Taper::Log, 4000.0f, 16000.0f, 12000.0f, "%.0f Hz"),
    FIN_S19_HICUT(1.0f),
    FIN_S19_NOTE(1, 125.0f),
    FIN_S19_NOTE(2, 500.0f),
    FIN_S19_NOTE(3, 1000.0f),
    FIN_S19_NOTE(4, 4000.0f),
    FIN_HOLD_PARAM,
};

const ParamInfo kTrackParams[kTrackCount] = {
    FIN_COMMON(kTrackProfiles, kTrackProfileCount),
    FIN_LEVEL_MATCH_PARAM,
    FIN_LOW_CUT_PARAMS,
    FIN_ENGINE_PARAM,
    FIN_MACRO_PARAM("body", "Body"),
    FIN_MACRO_PARAM("bite", "Bite"),
    FIN_MACRO_PARAM("smash", "Smash"),
    FIN_MACRO_PARAM("space", "Space"),
    FIN_ROLE_PARAM,
    FIN_PATHS_ON_PARAM,
    FIN_LEARN_PARAM("learn_sub", "Learn sub"),
    FIN_LEARN_PARAM("learn_bass", "Learn bass"),
    FIN_LEARN_PARAM("learn_lowmid", "Learn low mid"),
    FIN_LEARN_PARAM("learn_mid", "Learn mid"),
    FIN_LEARN_PARAM("learn_pres", "Learn presence"),
    FIN_LEARN_PARAM("learn_air", "Learn air"),
    FIN_LEARN_TASTE_PARAM,
    FIN_S19_HICUT(2.0f),
    FIN_S19_PARAM("mono_hz", "Mono below", Unit::Hertz, Taper::Log, 20.0f, 250.0f, 20.0f, "%.0f Hz"),
    FIN_S19_PARAM("width_hz", "Width split", Unit::Hertz, Taper::Log, 100.0f, 2000.0f, 400.0f, "%.0f Hz"),
    FIN_S19_PARAM("width_low", "Width low", Unit::Percent, Taper::Linear, 0.0f, 300.0f, 100.0f, "%.0f %%"),
    FIN_S19_PARAM("width_high", "Width high", Unit::Percent, Taper::Linear, 0.0f, 300.0f, 100.0f, "%.0f %%"),
    FIN_HOLD_PARAM,
};

const Descriptor kMasterDesc = {"org.sonora.finisher", "AS Finisher", "Dynamics", 3,
                                kMasterParams,         kMasterCount,      1,          2, false};
const Descriptor kTrackDesc = {"org.sonora.finisher_track", "AS Track Finisher", "EQ", 3,
                               kTrackParams,                kTrackCount,             1,    2, false};

const ParamHint kMasterHints[] = {
    {"depth", "balance", Widget::Knob, nullptr},    {"range", "balance", Widget::Knob, nullptr},
    {"speed", "balance", Widget::Knob, nullptr},    {"open", "balance", Widget::Knob, nullptr},
    {"low", "limits", Widget::Knob, nullptr},       {"high", "limits", Widget::Knob, nullptr},
    {"dynamics", "dynamics", Widget::Knob, nullptr}, {"guard", "dynamics", Widget::Switch, nullptr},
    {"ceiling_dbtp", "dynamics", Widget::Knob, nullptr},
    {"level_match", "ab", Widget::Switch, nullptr}, {"width", "stereo", Widget::Knob, nullptr},
    {"ambience", "stereo", Widget::Knob, nullptr},  {"balance", "stereo", Widget::Knob, nullptr},
    {"low_cut", "balance", Widget::Switch, nullptr}, {"low_cut_hz", "balance", Widget::Knob, nullptr},
    {"profile", "target", Widget::Choice, nullptr}, {"target", "target", Widget::Choice, nullptr},
    {"match", "ab", Widget::Switch, nullptr},       {"quality", "ab", Widget::Choice, nullptr},
    {"engine", "target", Widget::Choice, nullptr},  {"role", "target", Widget::Choice, nullptr},
    {"glue", "dynamics", Widget::Knob, nullptr},    {"loud", "dynamics", Widget::Knob, nullptr},
    {"trim", "dynamics", Widget::Knob, nullptr},    {"tilt", "target", Widget::Knob, nullptr},
    {"air", "air", Widget::Knob, nullptr},          {"air_hz", "air", Widget::Knob, nullptr},
    {"hicut_hz", "air", Widget::Knob, nullptr},     {"hicut_slope", "air", Widget::Choice, nullptr},
    {"note1_hz", "notes", Widget::Knob, nullptr},   {"note1_db", "notes", Widget::Knob, nullptr},
    {"note1_q", "notes", Widget::Knob, nullptr},    {"note2_hz", "notes", Widget::Knob, nullptr},
    {"note2_db", "notes", Widget::Knob, nullptr},   {"note2_q", "notes", Widget::Knob, nullptr},
    {"note3_hz", "notes", Widget::Knob, nullptr},   {"note3_db", "notes", Widget::Knob, nullptr},
    {"note3_q", "notes", Widget::Knob, nullptr},    {"note4_hz", "notes", Widget::Knob, nullptr},
    {"note4_db", "notes", Widget::Knob, nullptr},   {"note4_q", "notes", Widget::Knob, nullptr},
    {"hold", "target", Widget::Knob, nullptr},
};

const ParamHint kTrackHints[] = {
    {"depth", "balance", Widget::Knob, nullptr},    {"range", "balance", Widget::Knob, nullptr},
    {"speed", "balance", Widget::Knob, nullptr},    {"open", "balance", Widget::Knob, nullptr},
    {"low", "limits", Widget::Knob, nullptr},       {"high", "limits", Widget::Knob, nullptr},
    {"dynamics", "dynamics", Widget::Knob, nullptr}, {"profile", "target", Widget::Choice, nullptr},
    {"target", "target", Widget::Choice, nullptr},  {"match", "ab", Widget::Switch, nullptr},
    {"level_match", "ab", Widget::Switch, nullptr},
    {"low_cut", "balance", Widget::Switch, nullptr}, {"low_cut_hz", "balance", Widget::Knob, nullptr},
    {"engine", "target", Widget::Choice, nullptr},
    {"body", "paths", Widget::Knob, nullptr},      {"bite", "paths", Widget::Knob, nullptr},
    {"smash", "paths", Widget::Knob, nullptr},     {"space", "paths", Widget::Knob, nullptr},
    {"role", "target", Widget::Choice, nullptr},   {"paths_on", "paths", Widget::Switch, nullptr},
    {"learn_sub", "learn", Widget::Knob, nullptr}, {"learn_bass", "learn", Widget::Knob, nullptr},
    {"learn_lowmid", "learn", Widget::Knob, nullptr}, {"learn_mid", "learn", Widget::Knob, nullptr},
    {"learn_pres", "learn", Widget::Knob, nullptr}, {"learn_air", "learn", Widget::Knob, nullptr},
    {"learn_taste", "target", Widget::Switch, nullptr},
    {"hicut_hz", "air", Widget::Knob, nullptr},     {"hicut_slope", "air", Widget::Choice, nullptr},
    {"mono_hz", "stereo", Widget::Knob, nullptr},   {"width_hz", "stereo", Widget::Knob, nullptr},
    {"width_low", "stereo", Widget::Knob, nullptr}, {"width_high", "stereo", Widget::Knob, nullptr},
    {"hold", "target", Widget::Knob, nullptr},
};

// In the order of finisher_ui::kMeter*: gain reduction, input and output
// first (the contract's fixed slots); in/out are published by the base.
const MeterDecl kMeters[ui::kMeterCount] = {
    kGainReductionMeter,
    kInputMeter,
    kOutputMeter,
    {"balance", "L/R balance", "dB", MeterKind::Other, -6.0f, 6.0f},
    {"width", "Width (Side/Mid)", "dB", MeterKind::Other, -40.0f, 6.0f},
    {"open", "Muffled / open", "dB", MeterKind::Other, -12.0f, 12.0f},
    {"gr_ceiling", "Ceiling GR", "dB", MeterKind::Other, 0.0f, 12.0f},
    {"trim_rms", "Trim RMS", "dB", MeterKind::Other, 0.0f, 8.0f},
};

// x is the 24 band centres, 30 Hz to 16 kHz, ERB spaced (drawn on a log axis).
const CurveDecl kCurves[ui::kCurveCount] = {
    {"applied", "Applied correction", "Hz", "dB", ui::kPoints, true, 30.0f, 16000.0f, -8.0f, 8.0f},
    {"excess", "Measured minus target", "Hz", "dB", ui::kPoints, true, 30.0f, 16000.0f, -12.0f, 12.0f},
    {"side", "Applied to the Side", "Hz", "dB", ui::kPoints, true, 30.0f, 16000.0f, -11.0f, 11.0f},
    {"target", "Target (re pink)", "Hz", "dB", ui::kPoints, true, 30.0f, 16000.0f, -24.0f, 24.0f},
};

// The trim panel Tonal Trim introduced draws both Finishers as they are.
// No `sat` meter: the host counts the bands at Range from `applied` and
// `range` (ADR-0356 decision 4).
const TrimLayoutDecl kTrimLayout = {"depth", "range", "low", "high", nullptr, "applied", "excess",
                                    nullptr, "trim_rms", ui::kPoints, "target"};

const UiHints kMasterUi = {kMasterHints, sizeof(kMasterHints) / sizeof(kMasterHints[0]), kMeters, ui::kMeterCount,
                           kCurves,      ui::kCurveCount, nullptr, &kTrimLayout};
const UiHints kTrackUi = {kTrackHints, sizeof(kTrackHints) / sizeof(kTrackHints[0]), kMeters, ui::kMeterCount,
                          kCurves,     ui::kCurveCount, nullptr, &kTrimLayout};

}  // namespace

const Descriptor& descriptor(finisher::Variant variant) noexcept {
    return variant == finisher::Variant::Track ? kTrackDesc : kMasterDesc;
}

const UiHints& ui_hints(finisher::Variant variant) noexcept {
    return variant == finisher::Variant::Track ? kTrackUi : kMasterUi;
}

const char* const* profile_ids(finisher::Variant variant, std::uint32_t& count) noexcept {
    const bool track = variant == finisher::Variant::Track;
    count = track ? kTrackProfileCount : kMasterProfileCount;
    return track ? kTrackProfileIds : kMasterProfileIds;
}

}  // namespace sonora::native::finisher_tables

namespace sonora::finisher {

const char* const* profile_choice_ids(Variant variant, std::uint32_t& count) noexcept {
    return native::finisher_tables::profile_ids(variant, count);
}

}  // namespace sonora::finisher
