// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/mix_assist_service.h"

#include <utility>

#include "sonora/audio_import.h"
#include "sonora/feature_extract.h"
#include "sonora/mix_space_plan.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/plan_sources.h"

namespace sonora {

namespace {

// A missing or different file fails Apply loudly, never as a silent
// missing-media region.
bool planned_files_match(const model::Snapshot& at, const std::string& session_dir,
                         const std::vector<model::Member>& ops, std::string& why) {
    for (const model::Member& m : ops) {
        const auto* a = model::get_if<model::AddSource>(&m);
        if (a == nullptr) continue;
        const model::Source& s = a->source;
        AudioInfo info;
        std::string probe;
        if (!probe_audio(session_dir + "/" + s.path, info, probe)) {
            why = s.path + ": " + probe;
            return false;
        }
        if (info.channels != s.channels || info.frames != s.length ||
            info.sample_rate != at.settings.sample_rate) {
            why = s.path + ": the file is not the planned " + std::to_string(s.channels) +
                  " channels, " + std::to_string(s.length) + " frames at " +
                  std::to_string(at.settings.sample_rate) + " Hz";
            return false;
        }
        const bool planned_float = s.format == model::AudioFormat::Float32;
        if (info.floating != planned_float) {
            why = s.path + ": the file is " + (info.floating ? "floating point" : "integer") +
                  ", the plan says " + (planned_float ? "floating point" : "integer");
            return false;
        }
    }
    return true;
}

}  // namespace

namespace {

MixPlanKind kind_of(api::MixPlanScope scope) {
    switch (scope) {
        case api::MixPlanScope::Gain: return MixPlanKind::Gain;
        case api::MixPlanScope::Buses: return MixPlanKind::Buses;
        case api::MixPlanScope::Parallel: return MixPlanKind::Parallel;
        case api::MixPlanScope::Space: return MixPlanKind::Space;
        case api::MixPlanScope::All: break;
    }
    return MixPlanKind::All;
}

constexpr const char* kMeasuring =
    "the session's audio is being measured: suggest again in a moment";

}  // namespace

std::shared_ptr<const MeasuredMix> MixAssistService::measured(const model::Snapshot& at,
                                                              const std::string& session_dir) {
    std::shared_ptr<const MeasuredMix> m = analysis_.latest();
    // An older pass still describes the audio, as long as only the mix
    // moved; a fresh one is asked for so the next suggestion is current.
    if ((m == nullptr || m->revision != at.revision) && !session_dir.empty()) {
        analysis_.request(at, session_dir);
    }
    return m;
}

bool MixAssistService::propose(const model::Snapshot& at, const std::string& session_dir,
                               const std::string& argument, std::string& reply,
                               std::string& why) {
    api::MixPlanScope scope{};
    AmbienceOptions ambience;
    const RefAwareStyles styles(ref_styles_);
    ambience.styles = &styles;
    if (!api::decode_mix_plan_request(argument, scope, ambience.style_id, why)) return false;
    // An unknown style is refused here, before any planner runs: in scope
    // All it would otherwise only become a note (ADR-0336).
    if (!space_style_known(ambience.style_id, styles)) {
        why = "space style \"" + ambience.style_id + "\" is not in the library or registered";
        return false;
    }
    const std::shared_ptr<const MeasuredMix> m = measured(at, session_dir);
    const MixAnalysis none;
    model::Plan plan;
    if (!propose_mix_plan(kind_of(scope), at, m != nullptr ? m->analysis : none, plan, why,
                          nullptr, catalog_, &ambience)) {
        if (m == nullptr && analysis_.running()) why += "; " + std::string(kMeasuring);
        return false;
    }
    plan.label = kMixAssistLabel;
    api::MixPlanReply wire;
    if (!to_wire_plan(at, plan, scope, wire, why)) return false;
    reply = api::encode_mix_plan_reply(wire);
    return true;
}

bool MixAssistService::features(const model::Snapshot& at, const std::string& session_dir,
                                std::size_t track_capacity, std::string& reply,
                                std::string& why) {
    const std::shared_ptr<const MeasuredMix> m = measured(at, session_dir);
    return extract_features_json(at, m != nullptr ? &m->analysis : nullptr, track_capacity,
                                 reply, why);
}

bool MixAssistService::prepare_apply(const model::Snapshot& at, const std::string& session_dir,
                                     const std::string& argument, model::Compound& out,
                                     std::string& why) {
    api::MixPlanApply apply;
    if (!api::decode_mix_plan_apply(argument, apply, why)) return false;
    if (apply.base_revision != at.revision) {
        why = api::kMixPlanStale;
        return false;
    }
    out = model::Compound{};
    out.label = kMixAssistLabel;
    for (std::size_t i = 0; i < apply.members.size(); ++i) {
        const std::string where = "member " + std::to_string(i + 1) + ": ";
        model::Operation op;
        if (!model::decode_operation(apply.members[i], op, why)) {
            why = where + why;
            return false;
        }
        model::Member member;
        if (!model::to_member(std::move(op), member)) {
            why = where + "a compound inside a plan";
            return false;
        }
        // "One undo reverts it all" must stay true (plan.h).
        if (!member.holds<model::AddSource>() && !model::plan_revertible(member)) {
            why = where + "an operation the Mix Assistant cannot take back";
            return false;
        }
        out.ops.push_back(std::move(member));
    }
    why = model::plan_sources_problem(at, out.ops);
    return why.empty() && planned_files_match(at, session_dir, out.ops, why);
}

void MixAssistService::applied(const model::Snapshot& before, const model::Compound& applied,
                               std::uint64_t revision, bool pushed_step,
                               const model::Snapshot* after) {
    MixAssistReceipt r;
    r.revision = revision;
    r.step = revision;
    r.pushed_step = pushed_step;
    r.restore = restore_values(before, applied);
    if (after != nullptr) {
        r.reapply = restore_values(*after, applied);
        r.reapply.label = "Redo " + std::string(kMixAssistLabel);
    }
    receipt_ = std::move(r);
}

const MixAssistReceipt* MixAssistService::receipt_for(std::uint64_t revision) const {
    return receipt_ && receipt_->revision == revision ? &*receipt_ : nullptr;
}

void MixAssistService::rebase(std::uint64_t from, std::uint64_t to) {
    if (receipt_ && receipt_->revision == from) receipt_->revision = to;
}

void MixAssistService::reset() {
    receipt_.reset();
    analysis_.reset();
    ref_styles_.clear();
}

}  // namespace sonora
