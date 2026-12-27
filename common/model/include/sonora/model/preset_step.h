// SPDX-License-Identifier: GPL-3.0-or-later
//
// A plug-in preset load as one edit-undo step (ADR-0393). Plug-in values are
// mix state and make no step of their own (operations.h); a preset moves many
// at once, so it does. The step is a Compound of exactly two SetInsertParams
// on one insert, labelled kPresetStepPrefix + name: the values it replaces,
// then the values it sets. It carries its own prior, so whoever holds the
// document (the engine; ModelDocument where there is none) can put the values
// back on Undo and set them again on Redo. History moves only the step.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "sonora/model/history.h"
#include "sonora/model/operations.h"

namespace sonora::model {

inline constexpr const char* kPresetStepPrefix = "Preset: ";

// `before` must hold every key `after` does: a key the document never held
// has no value to go back to, so the caller writes the plug-in's default.
Compound preset_step(Id insert, const std::string& name, std::vector<ParamValue> before,
                     std::vector<ParamValue> after);
// The shape above, and nothing else: any other compound keeps its own rule.
bool is_preset_step(const Compound& c);

// The preset steps one history made, by the revision of the step.
class PresetSteps {
public:
    // Older loads past this keep their step but lose their values; far more
    // than anyone walks back through, and it bounds the memory of a session
    // spent auditioning.
    static constexpr std::size_t kMaxSteps = 512;

    // After the document took `op` and reached `revision`. Not a preset
    // step: nothing happens.
    void applied(const Operation& op, std::uint64_t revision);

    // Asked before the Undo (or Redo) that `h` is about to make: the values
    // to apply after it, or nothing when the step is not a preset's, or when
    // a value it set was moved by hand since. A hand move is the user's and
    // is never overwritten (ADR-0366, Decision 3).
    std::optional<Operation> values(const History& h, bool undo) const;

    // A session opened: its history is another one.
    void reset() { steps_.clear(); }

private:
    struct Values {
        SetInsertParams before;
        SetInsertParams after;
    };
    std::map<std::uint64_t, Values> steps_;
};

}  // namespace sonora::model
