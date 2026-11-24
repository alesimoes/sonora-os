// SPDX-License-Identifier: GPL-3.0-or-later
//
// A/B of a mix plan at matched loudness (ADR-0347, protocol 114).
//
//   Command  "mix.plan.ab"   argument: encode_mix_plan_ab(), the side and
//                            the plan's checked members on base_revision
//                            (encode_mix_plan_apply's text).
//                            Side B: the engine plays the members as an
//                            audition, outside History and the document,
//                            and trims the monitor path so B's integrated
//                            loudness equals A's. Side A: the document's
//                            own values, trim 0. Ok: the reply's message is
//                            encode_mix_plan_ab_reply(). Failed with
//                            kMixPlanStale when the session moved past
//                            base_revision; any edit ends the audition.
//   Capability "mix.ab_match" in Hello::capabilities, beside mix.assist; the
//            command is announced only with it, so an engine without the
//            audition never receives it.
//
// The trim is the listening level only: it never reaches a bounce, the
// document or a meter's loudness target. Apply stays mix.plan.apply.
//
// Not on the audio thread: everything here allocates.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/api/messages.h"
#include "sonora/api/mix_assist.h"

namespace sonora::api {

inline constexpr const char* kCapabilityMixAbMatch = "mix.ab_match";
inline constexpr const char* kCommandMixPlanAb = "mix.plan.ab";
// A trim past this is a measurement gone wrong, not a plan: refused.
inline constexpr int32_t kMaxMixAbTrimCentiDb = 2400;

enum class MixAbSide : uint32_t { A, B };

struct MixPlanAb {
    MixAbSide side = MixAbSide::A;
    MixPlanApply plan;   // members may be empty only on side A

    bool operator==(const MixPlanAb& o) const { return side == o.side && plan == o.plan; }
};

struct MixPlanAbReply {
    MixAbSide side = MixAbSide::A;
    // Hundredths of a dB on the monitor path, so the text has no locale.
    int32_t trim_cdb = 0;
    // False when the engine had no loudness for one side yet: the trim is
    // 0 and the interface says "unmatched" instead of claiming a match.
    bool matched = false;

    bool operator==(const MixPlanAbReply& o) const {
        return side == o.side && trim_cdb == o.trim_cdb && matched == o.matched;
    }
};

//   "side\t<a|b>" then encode_mix_plan_apply()'s lines.
std::string encode_mix_plan_ab(const MixPlanAb& ab);
// False, with `why`, for a missing or unknown side, side B with no member,
// or plan text decode_mix_plan_apply refuses.
bool decode_mix_plan_ab(const std::string& text, MixPlanAb& out, std::string& why);

//   "side\t<a|b>\ntrim_cdb\t<signed int>\nmatched\t<0|1>\n"
std::string encode_mix_plan_ab_reply(const MixPlanAbReply& reply);
// False, with `why`, for text of another shape, a trim past
// kMaxMixAbTrimCentiDb, a non-zero trim on side A or when not matched.
bool decode_mix_plan_ab_reply(const std::string& text, MixPlanAbReply& out, std::string& why);

inline CommandRequest mix_plan_ab_request(const MixPlanAb& ab) {
    CommandRequest r;
    r.command = kCommandMixPlanAb;
    r.argument = encode_mix_plan_ab(ab);
    return r;
}

}  // namespace sonora::api
