// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Where an AAF slot's crossfades and fades land on its placed regions: the
// part of the mapper that needs the source handles (ADR-0154).

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "aaf_rational.h"
#include "sonora/interchange/aaf_document.h"
#include "sonora/interchange/interchange.h"
#include "sonora/model/model.h"

namespace sonora::interchange::aaf_detail {

// What a slot's regions need to know about each other once placed.
struct SlotState {
    struct Placed {
        bool is_region = false;
        std::size_t region = 0;
    };
    std::vector<Placed> placed;              // per component
    std::vector<model::Frames> in_x, out_x;  // per region: crossfade frames inside it, -1 none
};

// One rounding of edit units to samples, one line in the report; sets `ok`
// false (and the mapper's error) when the rate cannot be converted.
using UnitConv =
    std::function<model::Frames(std::int64_t, const AafRational&, const std::string&, bool&)>;

class FadePlacer {
public:
    FadePlacer(ConversionReport& report, std::string& error, UnitConv conv,
               const std::vector<model::Source>& sources)
        : report_(report), error_(error), conv(std::move(conv)), sources_(sources) {}

    bool place_crossfades(const AafSlot& slot, const std::string& label, model::Playlist& pl,
                          SlotState& st);
    bool place_fades(const AafSlot& slot, model::Playlist& pl, SlotState& st);

private:
    ConversionReport& report_;
    std::string& error_;
    UnitConv conv;
    const std::vector<model::Source>& sources_;

    bool add_crossfade(const AafSlot& slot, const std::string& what, model::Playlist& pl,
                       SlotState& st, std::size_t li, std::size_t ri, std::int64_t before_u,
                       std::int64_t after_u, const model::SourcePool& pool, AafCurve curve);
    void clamp_fades(model::Region& r, model::Frames in_x, model::Frames out_x,
                     const std::string& what);
};

}  // namespace sonora::interchange::aaf_detail
