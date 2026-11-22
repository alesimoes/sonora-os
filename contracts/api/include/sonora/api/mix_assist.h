// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Assistant on the wire (ADR-0307, protocol 106).
//
//   Command  "mix.plan.propose"  argument: encode_mix_plan_scope(),
//                                "which=gain|buses|parallel|space|all".
//                                Ok: the reply's message is
//                                encode_mix_plan_reply(), the native
//                                planners' steps (ADR-0045) on the snapshot
//                                of `base_revision`. Failed: why no plan
//                                ("session is empty").
//   Command  "mix.features"      no argument. Ok: the reply's message is the
//                                session's FeatureBundle as JSON, the keys of
//                                assistant/feature_bundle_json.h. Nothing is
//                                measured to answer: a strip without an
//                                analysis result says measured=false and the
//                                engine schedules its analysis.
//   Command  "mix.plan.apply"    argument: encode_mix_plan_apply(), the
//                                base revision and the checked members. Ok:
//                                one Compound in History ("Mix Assistant").
//                                Failed with kMixPlanStale's words when the
//                                session moved past base_revision.
//   Capability "mix.assist" in Hello::capabilities; the three commands are
//            announced beside it only.
//
// The engine runs the planners off the audio thread. Claude is never asked
// by the engine: the interface's worker does that (ADR-0307 §3, ADR-0155),
// and turns Claude's steps into the same member text before Apply.
//
// A member is one model Operation as model/op_codec.h encodes it, carried
// here as opaque bytes: the contract reads no model type.
//
// Not on the audio thread: everything here allocates.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/messages.h"

namespace sonora::api {

inline constexpr const char* kCapabilityMixAssist = "mix.assist";
inline constexpr const char* kCommandProposeMixPlan = "mix.plan.propose";
inline constexpr const char* kCommandMixFeatures = "mix.features";
inline constexpr const char* kCommandApplyMixPlan = "mix.plan.apply";

// model::kMaxCompoundMembers: an apply is one Compound.
inline constexpr std::size_t kMaxMixPlanMembers = 256;
inline constexpr std::size_t kMaxMixPlanSteps = 256;
inline constexpr std::size_t kMaxMixPlanDiffLines = 1024;
inline constexpr std::size_t kMaxMixPlanStepNotes = 16;
// The refusal of a stale apply, so the interface can say "suggest again".
inline constexpr const char* kMixPlanStale = "session changed, suggest again";

// Which ADR-0045 planners run. All runs each and concatenates their steps.
enum class MixPlanScope : uint32_t { Gain, Buses, Parallel, Space, All };

struct MixPlanStep {
    std::string id;       // stable within one reply: "gain.3"
    std::string title;    // "Trim Vox -2.5 dB"
    std::string reason;   // display only
    std::vector<std::string> members;   // op_codec bytes, at least one
    // ADR-0347, protocol 114: what the planner says under the step, display
    // only ("refused (send_too_wet): Vox -> Wide Hall"). At most
    // kMaxMixPlanStepNotes, none empty.
    std::vector<std::string> notes;

    bool operator==(const MixPlanStep& o) const {
        return id == o.id && title == o.title && reason == o.reason && members == o.members &&
               notes == o.notes;
    }
};

struct MixPlanReply {
    uint64_t base_revision = 0;
    std::vector<MixPlanStep> steps;
    // "Vox fader -3.0 -> -5.5 dB", one per changed value, in step order.
    std::vector<std::string> diff;

    bool operator==(const MixPlanReply& o) const {
        return base_revision == o.base_revision && steps == o.steps && diff == o.diff;
    }
};

struct MixPlanApply {
    uint64_t base_revision = 0;
    std::vector<std::string> members;   // op_codec bytes, in apply order

    bool operator==(const MixPlanApply& o) const {
        return base_revision == o.base_revision && members == o.members;
    }
};

const char* mix_plan_scope_name(MixPlanScope scope);
std::string encode_mix_plan_scope(MixPlanScope scope);
// False, with `why`, for anything but "which=" and one of the five names.
bool decode_mix_plan_scope(const std::string& text, MixPlanScope& out, std::string& why);

// ADR-0336: the optional space style of mix.plan.propose, after the scope:
// "which=space;style=warm_plate". The style is an id of the space library
// (lower-case letters and '_', at most 32); empty = Auto. The engine checks
// it against the library and refuses an unknown id; it is never guessed.
//
// ADR-0346: a style may also be "refx:<tag>", the style an owner's reference
// analysis (sonora.refx/1, ADR-0339) registered in the engine; <tag> is 1 to
// kMaxRefxStyleTag lower-case letters, digits or '_', so it can never carry a
// path. The numbers live in the engine, not on the wire.
constexpr const char* kRefxStylePrefix = "refx:";
constexpr std::size_t kMaxRefxStyleTag = 27;
bool is_refx_style_id(const std::string& id);
// A library id or a refx id; what decode_mix_plan_request accepts after ";style=".
bool is_space_style_id(const std::string& id);
std::string encode_mix_plan_request(MixPlanScope scope, const std::string& style);
// Accepts everything decode_mix_plan_scope accepts (style left empty) and
// the ";style=<id>" suffix; false, with `why`, for anything else.
bool decode_mix_plan_request(const std::string& text, MixPlanScope& scope, std::string& style,
                             std::string& why);

// Line-based text; every field is escaped (backslash, tab, line feed, NUL
// and carriage return as \\ \t \n \0 \r), so member bytes cross intact:
//   "revision\t<n>"
//   "step\t<id>\t<title>\t<reason>"     then its members
//   "member\t<bytes>"                   belongs to the step above
//   "note\t<text>"                      belongs to the step above, after
//                                       its members (ADR-0347, protocol 114)
//   "diff\t<line>"                      after every step
std::string encode_mix_plan_reply(const MixPlanReply& reply);
// False, with `why`, for text this version does not write: a missing or
// repeated revision line, an unknown tag, a member before any step, a step
// with no member or an empty id, a duplicate step id, a note that is empty,
// outside a step or before one of its members, a bad escape, or more than
// the caps.
bool decode_mix_plan_reply(const std::string& text, MixPlanReply& out, std::string& why);

//   "revision\t<n>" then one "member\t<bytes>" per member.
std::string encode_mix_plan_apply(const MixPlanApply& apply);
// False, with `why`, for no member, more than kMaxMixPlanMembers, an empty
// member, or text of another shape.
bool decode_mix_plan_apply(const std::string& text, MixPlanApply& out, std::string& why);

inline CommandRequest propose_mix_plan_request(MixPlanScope scope) {
    CommandRequest r;
    r.command = kCommandProposeMixPlan;
    r.argument = encode_mix_plan_scope(scope);
    return r;
}

inline CommandRequest mix_features_request() {
    CommandRequest r;
    r.command = kCommandMixFeatures;
    return r;
}

inline CommandRequest apply_mix_plan_request(const MixPlanApply& apply) {
    CommandRequest r;
    r.command = kCommandApplyMixPlan;
    r.argument = encode_mix_plan_apply(apply);
    return r;
}

}  // namespace sonora::api
