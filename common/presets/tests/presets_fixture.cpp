// SPDX-License-Identifier: GPL-3.0-or-later
#include "presets_fixture.h"

namespace presets_test {

using namespace sonora::presets;

FakePluginCatalog catalog() {
    FakePluginCatalog c;
    c.add("sonora.test_drive", "gain", 0.0f, 10.0f);
    c.add("sonora.test_drive", "tone", -1.0f, 1.0f);
    c.add("sonora.test_eq", "low_gain_db", -18.0f, 18.0f);
    c.add("sonora.test_eq", "high_gain_db", -18.0f, 18.0f);
    return c;
}

Preset sample() {
    Preset p;
    p.family = Family::Guitar;
    p.name = "Synthetic Tight Edge";
    p.notes = "Made from a sine sweep through the test chain.\nSecond line.";
    p.style.tags = {"warm", "tight"};
    p.style.tilt_db_oct = -1.5f;
    p.style.low_db = 2.0f;
    p.style.crest_db = 12.25f;
    p.style.gain_class = GainClass::Edge;
    ChainSlot eq{"sonora.test_eq", 1, {{"low_gain_db", -3.0f}, {"high_gain_db", 1.5f}}};
    ChainSlot drive{"sonora.test_drive", 0, {{"tone", 0.25f}, {"gain", 6.5f}}};
    p.chain = {eq, drive};  // out of slot order on purpose
    p.neural = NeuralAsset{std::string(64, 'a'), NeuralRole::Amp, std::string(64, 'b')};
    p.targets.curve = {{100.0f, -2.0f}, {1000.0f, 0.0f}, {8000.0f, -6.5f}};
    p.targets.curve_tolerance_db = 1.5f;
    p.targets.metrics["presence_db"] = Metric{2.0f, 0.5f};
    p.targets.metrics["crest_db"] = Metric{12.0f, 1.0f};
    p.provenance.source = Source::Agent;
    p.provenance.created = "2026-11-21T10:20:30Z";
    p.provenance.generator = Generator{"preset-agent", "0.1.0", 42, "analyze ref1; evaluate x3"};
    p.licence = Licence{"CC-BY-4.0", "Synthetic Dataset contributors", false};
    return p;
}

std::string bytes_of(const Preset& p) {
    std::string out;
    Errors e;
    CHECK(write_preset(p, out, e));
    return out;
}

bool has_error(const Errors& e, const std::string& field) {
    for (const auto& x : e) {
        if (x.field == field) return true;
        const char last = field.empty() ? '\0' : field.back();
        if ((last == '.' || last == '[') && x.field.compare(0, field.size(), field) == 0)
            return true;
    }
    return false;
}

}  // namespace presets_test
