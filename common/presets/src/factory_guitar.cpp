// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/presets/factory_presets.h"

namespace sonora::presets {

namespace {

// Slots follow the guitar chain template (instrument_profile.h): pre eq,
// saturator, amp, post eq. The cab has no searchable parameter, so a preset
// leaves it out; Apply never loads a capture or an IR file either way.
constexpr int kPreEq = 0;
constexpr int kSaturator = 1;
constexpr int kAmp = 2;
constexpr int kPostEq = 3;

Preset guitar_base(const char* name, const char* notes, GainClass gain,
                   std::vector<std::string> tags) {
    Preset p;
    p.family = Family::Guitar;
    p.name = name;
    p.notes = notes;
    p.style.tags = std::move(tags);
    p.style.gain_class = gain;
    p.provenance.source = Source::Factory;
    p.provenance.created = "2026-11-22T00:00:00Z";
    p.provenance.generator = Generator{"hand-authored", "1", 0,
                                       "values set by hand inside the guitar profile's ranges"};
    p.licence = Licence{"GPL-3.0-or-later", "Sonora authors", false};
    return p;
}

Preset tight_scooped_high_gain() {
    Preset p = guitar_base(
        "Tight Scooped High-Gain",
        "A hand-set starting point, not measured against a reference. Low end "
        "tightened before the drive, mids scooped, fizz tamed after it. Run the "
        "Tone Match search on a reference to refine it.",
        GainClass::HighGain, {"aggressive", "scooped", "tight"});
    p.chain = {
        {"eq", kPreEq, {{"bell1_freq", 110.0f}, {"bell1_gain", -5.0f}, {"bell2_freq", 800.0f}, {"bell2_gain", -3.0f}}},
        {"saturator", kSaturator, {{"drive", 28.0f}, {"shape", 1.0f}, {"mode", 0.0f}, {"focus", 1800.0f}, {"tone", 1.0f}}},
        {"amp", kAmp, {{"input", 0.0f}}},
        {"eq", kPostEq, {{"bell3_freq", 3200.0f}, {"bell3_gain", 2.5f}, {"bell4_freq", 7500.0f}, {"bell4_gain", -4.0f}}},
    };
    return p;
}

Preset warm_edge_of_breakup() {
    Preset p = guitar_base(
        "Warm Edge-of-Breakup",
        "A hand-set starting point, not measured against a reference. Light "
        "drive that opens up when played hard, a soft top end. Run the Tone "
        "Match search on a reference to refine it.",
        GainClass::Edge, {"natural", "round", "warm"});
    p.chain = {
        {"eq", kPreEq, {{"bell1_freq", 90.0f}, {"bell1_gain", -2.0f}, {"bell2_freq", 650.0f}, {"bell2_gain", 1.5f}}},
        {"saturator", kSaturator, {{"drive", 11.0f}, {"shape", 0.0f}, {"mode", 1.0f}, {"focus", 1200.0f}, {"tone", -2.0f}}},
        {"amp", kAmp, {{"input", -3.0f}}},
        {"eq", kPostEq, {{"bell3_freq", 2800.0f}, {"bell3_gain", 1.0f}, {"bell4_freq", 6500.0f}, {"bell4_gain", -3.0f}}},
    };
    return p;
}

Preset clean_glassy() {
    Preset p = guitar_base(
        "Clean Glassy",
        "A hand-set starting point, not measured against a reference. Almost no "
        "drive, a bright open top. Run the Tone Match search on a reference to "
        "refine it.",
        GainClass::Clean, {"airy", "clean", "glassy"});
    p.chain = {
        {"eq", kPreEq, {{"bell1_freq", 100.0f}, {"bell1_gain", -3.0f}, {"bell2_freq", 500.0f}, {"bell2_gain", -1.0f}}},
        {"saturator", kSaturator, {{"drive", 3.0f}, {"shape", 0.0f}, {"mode", 1.0f}, {"focus", 3000.0f}, {"tone", 3.0f}}},
        {"amp", kAmp, {{"input", 0.0f}}},
        {"eq", kPostEq, {{"bell3_freq", 4500.0f}, {"bell3_gain", 2.0f}, {"bell4_freq", 10000.0f}, {"bell4_gain", 2.5f}}},
    };
    return p;
}

}  // namespace

std::vector<Preset> factory_presets(Family family) {
    if (family != Family::Guitar) return {};
    return {tight_scooped_high_gain(), warm_edge_of_breakup(), clean_glassy()};
}

}  // namespace sonora::presets
