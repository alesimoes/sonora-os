// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference search's view of a confirmed kit (design 18.7; ADR-0353,
// "Confirmed kit: the search reads its mics", 2026-12-02).
//
// With Align drums and a confirmed kit the kit's tracks are one unit, so
// every mic gets the same cuts (18.1). Pass 1 pools that unit's flux into
// one onset list, and the tempo and reference search used to read that
// pool. That is not what the unconfirmed run measures: there every mic is
// a unit of its own, the beat pass runs on the best mics, and the live
// backbone is the mics that sit on the beat. On the owner's session the
// unconfirmed run followed the kit at 107 bpm while the same eleven tracks,
// confirmed and pooled (overheads, hat, toms and a snare reverb among
// them), were refused: "no track is steady enough to follow".
//
// So the search sees the kit as its mics, exactly as the unconfirmed run
// does, and whatever it picks among them (the reference, the backbone, the
// kit members) is the kit unit. Everything after the search (the kit stage,
// pass 2, the report) still works on the kit as one unit. Without a
// confirmed kit of two or more tracks the view is the units themselves and
// nothing changes.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "synctracks/joins.h"
#include "synctracks/song.h"
#include "synctracks/sync_pipeline.h"

namespace sonora::analyze::synctracks {

struct KitView {
    std::size_t kit = 0;                // the split kit unit; the unit count when nothing is split
    std::vector<std::size_t> first;     // per unit, its first entry
    std::vector<std::size_t> unit_of;   // per entry, its unit
    std::vector<std::string> names;     // per entry: the unit's name, or the kit track's own
    bool split() const { return kit < first.size(); }
};

// `kit` is the kit unit (units.size() for none); a kit of one track is not
// split. `track_names` gives each kit track its own name (the drum scan and
// the kit list read drum names from them); a missing one reads "Kit #k".
KitView make_kit_view(const std::vector<UnitSpec>& units, std::size_t kit,
                      const std::vector<std::pair<std::uint64_t, std::string>>& track_names);

using UnitFeaturesOf = std::function<bool(const Members& members, UnitFeatures& out)>;

// Each mic of `members` measured alone with `features`, as its own unit is
// in the unconfirmed run; `members` is unchanged afterwards. False when
// `features` is (cancelled).
bool mic_features(Members& members, const UnitFeaturesOf& features, std::vector<UnitFeatures>& out);

// The search's units: `f` with the kit's entry replaced by `mics`.
std::vector<UnitFeatures> view_features(const KitView& v, const std::vector<UnitFeatures>& f,
                                        std::vector<UnitFeatures>&& mics);

// The entry the search reads for a named reference: the named track itself
// when it is a kit track, else its unit.
std::size_t view_entry(const KitView& v, const std::vector<UnitSpec>& units, std::size_t unit, const std::string& track);

// Entries back to units, sorted, each once.
std::vector<std::size_t> view_units(const KitView& v, const std::vector<std::size_t>& entries);

// What the operator can do when even the kit's mics are not steady enough:
// name a kit track as the reference (the kit stage then runs on it).
std::string kit_search_hint();

}  // namespace sonora::analyze::synctracks
