// SPDX-License-Identifier: GPL-3.0-or-later
//
// A table-driven SpaceStyleSource (ADR-0335): the five styles of plan
// ai.mix_space section 1 with plausible defaults, until PR C reads them
// from the preset library.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "sonora/mix_space.h"

namespace mix_space_fake {

class TableStyleSource : public sonora::SpaceStyleSource {
public:
    explicit TableStyleSource(std::vector<sonora::SpaceStyle> table) : table_(std::move(table)) {}
    TableStyleSource() : table_(defaults()) {}

    std::vector<sonora::SpaceStyle> styles() const override { return table_; }
    bool find(const std::string& id, sonora::SpaceStyle& out) const override {
        for (const auto& s : table_)
            if (s.id == id) {
                out = s;
                return true;
            }
        return false;
    }

    static std::vector<sonora::SpaceStyle> defaults() {
        using K = sonora::SpaceKind;
        //       id              name            decay pre  size low   high   width wet   gated kind
        return {{"tight_room", "Tight Room", 0.6, 5.0, 0.25, 250.0, 9000.0, 0.8, -16.0, true, K::Other},
                {"warm_plate", "Warm Plate", 1.6, 25.0, 0.5, 200.0, 7000.0, 1.0, -18.0, false, K::Plate},
                {"wide_hall", "Wide Hall", 2.4, 40.0, 0.9, 200.0, 8000.0, 1.0, -20.0, false, K::BigSpace},
                {"dark_chamber", "Dark Chamber", 1.4, 20.0, 0.6, 180.0, 5000.0, 0.9, -18.0, false, K::BigSpace},
                {"slap_and_echo", "Slap and Echo", 0.8, 90.0, 0.3, 300.0, 6000.0, 0.7, -20.0, false, K::Other}};
    }

private:
    std::vector<sonora::SpaceStyle> table_;
};

}  // namespace mix_space_fake
