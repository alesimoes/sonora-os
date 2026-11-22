// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Assistant's ambience planner (plan ai.mix_space PR C, ADR-0335,
// ADR-0336): Guitar Space, Keys Space, Drum Plate, Drum Big Space and Vocal
// Double, each an aux with a Sonora Reverb set from a space style, and the
// sends into it by sub-role. Every return passes `validate_space` before it
// becomes plan steps; a return that breaks a hard limit is dropped with a
// note naming the rule, never clamped into range.
//
// Control thread or a worker only; allocates. Nothing here runs on the
// audio thread: the plan is applied by the ordinary undoable apply path.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "sonora/mix_planner.h"
#include "sonora/mix_space.h"

namespace sonora {

// The space library shipped with Sonora: the five styles of plan section 1,
// our own names. Every style sets its kind (never Unset), so a return built
// from it always knows whether it may take bass and kick.
class LibrarySpaceStyles : public SpaceStyleSource {
public:
    std::vector<SpaceStyle> styles() const override;
    bool find(const std::string& id, SpaceStyle& out) const override;
};

// The Style choice of the Mix Assistant. Empty = "Auto": each return takes
// its role's default style. A chosen style sets Guitar Space, Keys Space,
// Drum Big Space and Vocal Double; the Drum Plate stays a plate unless the
// chosen style is one.
struct AmbienceOptions {
    std::string style_id;
    SpaceLimits limits;
    // Where `style_id` is looked up; null: LibrarySpaceStyles. The reference
    // styles of ADR-0346 arrive through here (ref_style.h).
    const SpaceStyleSource* styles = nullptr;
};

class AmbiencePlanner : public model::PlanSource {
public:
    // `styles` null: options.styles, then LibrarySpaceStyles. `catalog` null: NativeSuiteCatalog.
    explicit AmbiencePlanner(const MixAnalysis& analysis, AmbienceOptions options = {},
                             const SpaceStyleSource* styles = nullptr,
                             const PluginCatalog* catalog = nullptr)
        : analysis_(analysis), options_(std::move(options)), styles_(styles),
          catalog_(catalog) {}
    // False, with `error`, for an unknown style id or when no role present
    // gets a return.
    bool propose(const model::Snapshot& at, model::Plan& out, std::string& error) override;
    // The returns that became steps, as validate_space saw them.
    const SpaceProposal& proposal() const { return proposal_; }
    const std::vector<ParallelSuggestion>& suggestions() const { return suggestions_; }

private:
    MixAnalysis analysis_;
    AmbienceOptions options_;
    const SpaceStyleSource* styles_;
    const PluginCatalog* catalog_;
    SpaceProposal proposal_;
    std::vector<ParallelSuggestion> suggestions_;
};

// True when `style_id` is empty (Auto) or names a style of `styles`.
bool space_style_known(const std::string& style_id, const SpaceStyleSource& styles);

// Sonora Reverb's settings for one return (its low cut, pre-delay, decay,
// width) under its style.
ProcessorSetting space_reverb_setting(const SpaceStyle& style, const SpaceReturn& r);

}  // namespace sonora
