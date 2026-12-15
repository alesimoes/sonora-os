// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's half of the Mix Assistant (ADR-0307): mix.plan.propose,
// mix.features and mix.plan.apply over the document, on the control thread.
// The planners are ADR-0045's; their plan (ADR-0038) crosses as
// api/mix_assist.h text, one op_codec member per step.
//
// Apply is one Compound labelled "Mix Assistant". History makes it one undo
// step, even of faders alone (ADR-0366), but faders, send levels and aux
// gains are values History never restores (ADR-0009 §3); the service keeps
// what they were and what the apply set (a Receipt, as plan.h's accept_plan
// does) so the engine's Undo puts them back and its Redo sets them again.
// A receipt holds while the document's values are still the ones the
// apply, its undo or its redo left: Undo and Redo of other steps carry it
// along (they never touch values), anything else voids it (a fader moved by
// hand included), and Undo and Redo then move the step alone and leave
// every value as the user left it.
//
// Nothing here is reachable from Session::process(): it allocates, and
// propose reads the analysis cache under its mutex.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "sonora/api/mix_assist.h"
#include "sonora/mix_analysis_runner.h"
#include "sonora/mix_planner.h"
#include "sonora/model/model.h"
#include "sonora/model/operations.h"
#include "sonora/model/plan.h"
#include "sonora/ref_style.h"

namespace sonora {

inline constexpr const char* kMixAssistLabel = model::kMixAssistStepLabel;

struct MixAssistReceipt {
    std::uint64_t revision = 0;   // the document's, when its values were last ours
    std::uint64_t step = 0;       // the History step the apply pushed, by revision
    bool pushed_step = false;     // the apply made an edit-undo step
    model::Compound restore;      // the values it overwrote; may be empty
    model::Compound reapply;      // the values it set, for Redo; may be empty
};

// The values `apply` overwrites, as they are in `before`: one SetMix,
// SetSendMix or SetBusMix per strip it touches. A send or bus the compound
// itself adds has nothing to restore: undoing the step removes it.
model::Compound restore_values(const model::Snapshot& before, const model::Compound& apply);

// A native plan as wire steps: id "<scope>.<n>", the planner's title and
// reason (a step that needs earlier ones names them), one member, the plan's
// notes under the step that names their subject (ADR-0347), and the
// preview's diff lines. False, with `error`, when the plan does not preview
// or a member does not encode.
bool to_wire_plan(const model::Snapshot& at, const model::Plan& plan, api::MixPlanScope scope,
                  api::MixPlanReply& out, std::string& error);

class MixAssistService {
public:
    // `catalog` null: the native suite (mix_planner.h).
    explicit MixAssistService(MixAnalysisRunner& analysis,
                              const PluginCatalog* catalog = nullptr)
        : analysis_(analysis), catalog_(catalog) {}

    // Ok: `reply` is encode_mix_plan_reply(). The last finished analysis is
    // used, and a new pass is asked for when it is older than `at`; a scope
    // that needs measurements and has none is refused saying so.
    bool propose(const model::Snapshot& at, const std::string& session_dir,
                 const std::string& argument, std::string& reply, std::string& why);
    // Ok: `reply` is the FeatureBundle JSON (feature_extract.h);
    // `track_capacity` is the engine's.
    bool features(const model::Snapshot& at, const std::string& session_dir,
                  std::size_t track_capacity, std::string& reply, std::string& why);
    // The checked members as the one Compound to apply. Refused with
    // kMixPlanStale on another revision, and for a member that does not
    // decode, is itself a Compound, or is one a plan cannot take back. An
    // AddSource is taken only as plan_sources.h allows, and only when its
    // file under `session_dir` opens with the channels and length it states
    // at the session's rate (ADR-0307 amendment of 2026-12-15).
    bool prepare_apply(const model::Snapshot& at, const std::string& session_dir,
                       const std::string& argument, model::Compound& out, std::string& why);
    // After the document took `applied`: remembers how to take it back.
    // `after`, when given, is the document the apply reached: Redo sets its
    // values again.
    void applied(const model::Snapshot& before, const model::Compound& applied,
                 std::uint64_t revision, bool pushed_step,
                 const model::Snapshot* after = nullptr);
    // The receipt whose values are still the document's at `revision`.
    const MixAssistReceipt* receipt_for(std::uint64_t revision) const;
    // The document went from `from` to `to` without its values changing
    // (an Undo or Redo of a step, ours or another's): a receipt valid at
    // `from` stays valid.
    void rebase(std::uint64_t from, std::uint64_t to);
    void forget() { receipt_.reset(); }
    // A session opened: no receipt, no analysis of the last one.
    void reset();
    // ADR-0346: the reference styles a tool registered for this session;
    // `;style=refx:<tag>` on propose reads them. reset() empties it.
    RefStyleStore& ref_styles() { return ref_styles_; }

private:
    std::shared_ptr<const MeasuredMix> measured(const model::Snapshot& at,
                                                const std::string& session_dir);

    MixAnalysisRunner& analysis_;
    const PluginCatalog* catalog_;
    RefStyleStore ref_styles_;
    std::optional<MixAssistReceipt> receipt_;
};

}  // namespace sonora
