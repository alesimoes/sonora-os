// SPDX-License-Identifier: GPL-3.0-or-later
//
// Factory presets (ADR-0330 §4): they parse, they are labelled factory, no
// two share a library file name, and writing them twice gives the same bytes
// (the generator's reproducibility bar). Range checks against the real
// plugin parameter ranges live in ui/presets, which owns that catalog.
#include <set>

#include "presets_fixture.h"
#include "sonora/presets/factory_presets.h"
#include "sonora/presets/preset_library.h"

using namespace sonora::presets;

namespace {

void guitar_ships_three() {
    CHECK(factory_presets(Family::Guitar).size() == 3);
    CHECK(factory_presets(Family::Drums).empty());
}

void each_is_a_clean_factory_document() {
    std::set<std::string> files;
    for (const Preset& p : factory_presets(Family::Guitar)) {
        CHECK(p.family == Family::Guitar);
        CHECK(p.provenance.source == Source::Factory);
        CHECK(!p.licence.non_commercial);
        CHECK(!p.chain.empty());
        CHECK(files.insert(preset_file_name(p.family, p.name)).second);
        std::string bytes;
        Errors e;
        CHECK(write_preset(p, bytes, e));
        Preset back;
        CHECK(parse_preset(bytes, back, e));
        CHECK(back.name == p.name && back.chain.size() == p.chain.size());
    }
}

void writing_twice_is_byte_identical() {
    const auto a = factory_presets(Family::Guitar);
    const auto b = factory_presets(Family::Guitar);
    for (std::size_t i = 0; i < a.size(); ++i)
        CHECK(presets_test::bytes_of(a[i]) == presets_test::bytes_of(b[i]));
}

}  // namespace

int main() {
    guitar_ships_three();
    each_is_a_clean_factory_document();
    writing_twice_is_byte_identical();
    std::puts("presets factory: ok");
    return 0;
}
