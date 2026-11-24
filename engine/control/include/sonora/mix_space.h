// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Assistant's ambience contract (ADR-0335, plan ai.mix_space): the
// sub-roles a space recipe is chosen by, the style a return takes its
// settings from, and the hard limits every proposed return is checked
// against. The limits live here, in the planner's library, and are never
// trusted from a model: a reply that names a style or a value only ever
// reaches the session through `validate_space`.
//
// No new model Operation: the planner still emits AddBus, AddSend and
// AddInsert plan steps (ADR-0252). A SpaceProposal is the planner's own
// summary of those steps, built beside the plan, so the limits read levels
// in dB per source and per return rather than decoding the op list.
//
// Control thread or a worker only; allocates.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/mix_planner.h"
#include "sonora/model/model.h"

namespace sonora {

// Bumped on any change a consumer of these types must notice (a field's
// meaning or unit, a limit's default, an enumerator).
constexpr int kMixSpaceContractVersion = 2;   // 2: SpaceRule::NoTrack

// --- sub-roles -------------------------------------------------------------------

// Finer than Role, for the recipes that differ inside a role (a snare goes
// to the plate, a kick goes to no reverb). Role is unchanged; a track whose
// name names no sub-role keeps its plain Role behaviour and a note says so.
enum class SubRole {
    None,
    Kick,
    Snare,
    Tom,
    Overhead,
    Room,
    LeadVocal,
    BackingVocal,
    RhythmGuitar,
    LeadGuitar,
};
const char* sub_role_name(SubRole role);

// From the track's name only, case-insensitive, by whole-word keywords
// ("Kick In" -> Kick, "OH L" -> Overhead, "Gtr Solo" -> LeadGuitar,
// "BV 2" -> BackingVocal). None when nothing matches.
SubRole sub_role_of(const std::string& track_name);

// True for the low-end sources (bass, kick). They never feed a Plate or a
// Big Space return, and any other return they feed needs the higher low-cut
// floor (plan ai.mix_space section 1: bass kept dry or short).
bool sub_role_keeps_dry(Role role, SubRole sub);

// --- styles ----------------------------------------------------------------------

// Which recipe a return is. Plate and BigSpace refuse bass and kick sends;
// Other (short rooms, echoes, parallel) accepts them above the low-end floor.
// Unset is the fail-safe default: a return whose kind nobody set takes its
// style's kind, and with no style known it refuses low-end sends too.
enum class SpaceKind { Unset, Other, Plate, BigSpace };
const char* space_kind_name(SpaceKind kind);

// One preset of the space library, in our own names ("Tight Room",
// "Warm Plate", "Wide Hall", "Dark Chamber", "Slap and Echo"). Values are
// physical units; the planner maps them onto Sonora Reverb's parameters.
struct SpaceStyle {
    std::string id;            // stable, lower-case: "warm_plate"
    std::string name;          // shown in the Style drop-down
    double decay_s = 1.2;      // RT60
    double predelay_ms = 20.0;
    double size = 0.5;         // [0, 1]
    double low_cut_hz = 200.0;
    double high_cut_hz = 8000.0;
    double width = 1.0;        // [0, 1], 1 = full stereo
    double wet_db = -18.0;     // default send level under the dry source
    bool gated = false;        // a Sonora Gate after the reverb (Tight Room)
    SpaceKind kind = SpaceKind::Unset;   // a library style always sets it
};

// Where styles come from: the preset library in PR C, a table in tests.
class SpaceStyleSource {
public:
    virtual ~SpaceStyleSource() = default;
    virtual std::vector<SpaceStyle> styles() const = 0;
    // False when the id is not in the library; the caller refuses the step.
    virtual bool find(const std::string& id, SpaceStyle& out) const = 0;
};

// --- proposal --------------------------------------------------------------------

// One source's send into a return, as the planner set it.
struct SpaceSend {
    model::Id track = 0;
    std::string track_name;
    Role role = Role::Unknown;
    SubRole sub = SubRole::None;
    double level_db = -200.0;   // send level relative to the dry source
};

// One ambience return: the aux bus, its style, its reverb's settings after
// any reference or Claude adjustment, and every send into it.
struct SpaceReturn {
    std::string bus_name;       // "Guitar Space", "Drum Plate", ...
    std::string style_id;
    SpaceKind kind = SpaceKind::Unset;   // Unset: the style's kind
    double decay_s = 0.0;
    double predelay_ms = 0.0;
    double width = 1.0;
    double low_cut_hz = 0.0;
    double bus_gain_db = 0.0;
    std::vector<SpaceSend> sends;
};

struct SpaceProposal {
    std::vector<SpaceReturn> returns;
};

// --- limits ----------------------------------------------------------------------

// The hard limits of plan ai.mix_space section 1. Defaults are the plan's.
struct SpaceLimits {
    double max_send_db = -10.0;          // per return, under the dry source
    double max_source_sum_db = -8.0;     // power sum of one source's sends
    double min_low_cut_hz = 150.0;
    double min_low_cut_low_end_hz = 250.0;   // a return fed by bass or kick
    double min_bus_gain_db = -12.0;
    double max_bus_gain_db = 0.0;
};

enum class SpaceRule {
    SendTooWet,
    SourceSumTooWet,
    LowCutTooLow,
    BusGainOutOfRange,
    LowEndToReverb,
    UnknownStyle,
    KindMismatch,   // the return's kind is not its style's kind
    NonFinite,
    NoTrack,        // a send with track id 0 (version 2)
};
const char* space_rule_name(SpaceRule rule);

struct SpaceViolation {
    SpaceRule rule = SpaceRule::SendTooWet;
    std::string bus_name;     // empty for a per-source rule
    std::string track_name;   // empty for a per-return rule
    std::string text;         // "Guitar Space: Rhythm Gtr L send -6.0 dB > -10.0 dB"
};

// The space report: every rule a proposal breaks, in return order, then the
// per-source sums. Empty = the proposal may become plan steps. `styles` may
// be null; then style ids and kinds are not checked, and a return left
// Unset refuses bass and kick as a Plate or BigSpace would.
std::vector<SpaceViolation> validate_space(const SpaceProposal& proposal,
                                           const SpaceLimits& limits,
                                           const SpaceStyleSource* styles);

}  // namespace sonora
