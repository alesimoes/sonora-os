// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reference styles (ADR-0346, ADR-0339): a space style whose numbers came
// from an owner's reference analysis (`sonora.refx/1`) instead of the library
// table. Registered in the engine under "refx:<tag>", chosen on
// mix.plan.propose as `;style=refx:<tag>`, and then planned like any style:
// the same validate_space limits refuse what breaks a rule, the result is the
// same visible, undoable diff. Numbers only: no audio, no file name or path
// is ever held (the tag's alphabet cannot spell one).
//
// This slice carries one style for the ambience returns. Per-role returns,
// the delay recipe and the preset export follow in later slices.
#pragma once

#include <mutex>
#include <string>
#include <vector>

#include "sonora/mix_space.h"

namespace sonora {

// What a reference measured, in physical units. Every field is checked by
// RefStyleStore::put against Sonora Reverb's own ranges; nothing is clamped.
struct RefStyleValues {
    double decay_s = 1.2;
    double predelay_ms = 20.0;
    double size = 0.5;          // [0, 1]
    double low_cut_hz = 200.0;
    double high_cut_hz = 8000.0;
    double width = 1.0;         // [0, 1]
    double wet_db = -18.0;      // [-60, 0] default send under the dry source
};

// The kind a style of this decay takes: long tails are Big Space, mid tails
// Plate, short ones Other. The kind decides whether bass and kick may feed
// it, so a measured tail can never smuggle low end into a hall.
SpaceKind ref_style_kind(const RefStyleValues& v);

// Styles registered since the session opened. Thread-safe: the control
// thread plans while a tool thread registers.
class RefStyleStore {
public:
    // False, with `why`, for a bad tag (api::is_refx_style_id on "refx:"+tag),
    // a non-finite or out-of-range value. A known tag is replaced.
    bool put(const std::string& tag, const RefStyleValues& values, std::string& why);
    bool find(const std::string& id, SpaceStyle& out) const;
    std::vector<SpaceStyle> all() const;
    void clear();

private:
    mutable std::mutex mutex_;
    std::vector<SpaceStyle> styles_;
};

// mix.refx.register (ADR-0349): decodes the argument and puts it in
// `store`. Ok: `reply` is "refx:<tag> <kind>". Failed, with `why`, for an
// argument that does not decode or a value put() refuses; never clamps.
bool register_ref_style(RefStyleStore& store, const std::string& argument, std::string& reply,
                        std::string& why);

// The library, then the store: what the planner looks styles up in.
class RefAwareStyles : public SpaceStyleSource {
public:
    explicit RefAwareStyles(const RefStyleStore& store) : store_(store) {}
    std::vector<SpaceStyle> styles() const override;
    bool find(const std::string& id, SpaceStyle& out) const override;

private:
    const RefStyleStore& store_;
};

}  // namespace sonora
