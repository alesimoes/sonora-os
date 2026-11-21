// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0330 contract, policy: ranges, the catalog, names, paths and the NC
// label. Each case changes one thing in a valid preset and expects that
// field, so a check that stops firing is caught.
#include "presets_fixture.h"
#include "sonora/presets/preset_validate.h"

using namespace sonora::presets;
using presets_test::has_error;
using presets_test::sample;

namespace {

const FakePluginCatalog kCatalog = presets_test::catalog();

template <typename F>
void refused(const std::string& field, F change) {
    Preset p = sample();
    change(p);
    Errors e;
    if (validate(p, kCatalog, e) || !has_error(e, field)) {
        std::printf("expected a refusal of '%s', got: %s\n", field.c_str(), describe(e).c_str());
        CHECK(false);
    }
}

void valid_sample() {
    Errors e;
    CHECK(validate(sample(), kCatalog, e));
    CHECK(e.empty());
}

void catalog_and_ranges() {
    refused("chain[0].plugin_id", [](Preset& p) { p.chain[0].plugin_id = "thirdparty.unknown"; });
    refused("chain[1].params.gain", [](Preset& p) { p.chain[1].params["gain"] = 10.5f; });
    refused("chain[1].params.drive", [](Preset& p) { p.chain[1].params["drive"] = 1.0f; });
    refused("chain[1].slot", [](Preset& p) { p.chain[1].slot = 1; });  // duplicate
    refused("chain", [](Preset& p) { p.chain.clear(); p.neural.reset(); });
    refused("style.tilt_db_oct", [](Preset& p) { p.style.tilt_db_oct = 30.0f; });
    refused("style.lufs", [](Preset& p) { p.style.lufs = 3.0f; });
    refused("style.tags", [](Preset& p) { p.style.tags.push_back("someband"); });
    refused("style.tags", [](Preset& p) { p.style.tags.push_back("warm"); });
    refused("style.gain_class", [](Preset& p) { p.family = Family::Master; p.neural.reset(); });
    refused("targets.curve[1]", [](Preset& p) { p.targets.curve[1].hz = 50.0f; });
    refused("targets.curve[2].db", [](Preset& p) { p.targets.curve[2].db = -90.0f; });
    refused("targets.curve_tolerance_db", [](Preset& p) { p.targets.curve_tolerance_db = -1.0f; });
    refused("targets.metrics.presence_db.tolerance",
            [](Preset& p) { p.targets.metrics["presence_db"].tolerance = -0.1f; });
    refused("targets.metrics.Bad Name", [](Preset& p) { p.targets.metrics["Bad Name"] = {}; });
    // Ranges are inclusive: the plugin's own limits are legal values.
    Preset edge = sample();
    edge.chain[1].params["gain"] = 10.0f;
    edge.chain[1].params["tone"] = -1.0f;
    Errors e;
    CHECK(validate(edge, kCatalog, e));
}

void neural() {
    refused("neural.sha256", [](Preset& p) { p.neural->sha256 = std::string(64, 'A'); });
    refused("neural.sha256", [](Preset& p) { p.neural->sha256 = "abc"; });
    refused("neural.eco_sha256", [](Preset& p) { p.neural->eco_sha256 = p.neural->sha256; });
    refused("neural", [](Preset& p) { p.family = Family::Drums; p.style.gain_class.reset(); });
    Preset native_only = sample();
    native_only.neural.reset();
    Errors e;
    CHECK(validate(native_only, kCatalog, e));
}

void names_and_paths() {
    refused("name", [](Preset& p) { p.name = ""; });
    refused("name", [](Preset& p) { p.name = "   "; });
    refused("name", [](Preset& p) { p.name = std::string(65, 'x'); });
    refused("name", [](Preset& p) { p.name = "../../etc/passwd"; });
    refused("name", [](Preset& p) { p.name = "a/b"; });
    refused("name", [](Preset& p) { p.name = "a\\b"; });
    refused("name", [](Preset& p) { p.name = ".hidden"; });
    refused("name", [](Preset& p) { p.name = std::string("line\nbreak"); });
    refused("name", [](Preset& p) { p.name = std::string("nul\0x", 5); });
    refused("name", [](Preset& p) { p.name = "bad \xC3\x28 utf8"; });
    refused("notes", [](Preset& p) { p.notes = "made from /home/someone/Music/ref.wav"; });
    refused("notes", [](Preset& p) { p.notes = "see ~/ref.wav"; });
    refused("notes", [](Preset& p) { p.notes = "C:/refs/x.wav"; });
    refused("notes", [](Preset& p) { p.notes = std::string(kMaxNotes + 1, 'n'); });
    refused("provenance.generator.recipe",
            [](Preset& p) { p.provenance.generator.recipe = "analyze file:ref.wav"; });
    refused("provenance.generator.tool", [](Preset& p) { p.provenance.generator.tool = "../x"; });
    // A UTF-8 name and a licence URL are fine.
    Preset ok = sample();
    ok.name = "Calor Suave \xC3\xA9";
    ok.licence.attribution = "Synthetic Dataset, https://example.org/licence";
    Errors e;
    CHECK(validate(ok, kCatalog, e));
}

void provenance_and_licence() {
    refused("provenance.created", [](Preset& p) { p.provenance.created = "2026-11-21 10:20:30"; });
    refused("provenance.created", [](Preset& p) { p.provenance.created = "2026-13-21T10:20:30Z"; });
    refused("provenance.generator.seed", [](Preset& p) { p.provenance.generator.seed = -1; });
    refused("provenance.generator.version", [](Preset& p) { p.provenance.generator.version = ""; });
    refused("licence.spdx", [](Preset& p) { p.licence.spdx = "my licence"; });
    // NC without its label: the flag is what every shipping gate reads.
    refused("licence.non_commercial", [](Preset& p) {
        p.licence.spdx = "CC-BY-NC-4.0";
        p.licence.non_commercial = false;
    });
    refused("licence.non_commercial", [](Preset& p) {
        p.provenance.source = Source::Factory;
        p.licence.non_commercial = true;
    });
    refused("licence.attribution", [](Preset& p) { p.licence.attribution = ""; });
    Preset nc = sample();
    nc.licence = Licence{"CC-BY-NC-4.0", "Synthetic Dataset contributors", true};
    Errors e;
    CHECK(validate(nc, kCatalog, e));
}

void every_refusal_listed() {
    Preset p = sample();
    p.name = "";
    p.style.lufs = 5.0f;
    p.licence.spdx = "";
    Errors e;
    CHECK(!validate(p, kCatalog, e));
    CHECK(has_error(e, "name") && has_error(e, "style.lufs") && has_error(e, "licence.spdx"));
}

void load_runs_both() {
    Preset p = sample();
    p.chain[1].params["gain"] = 11.0f;  // structurally fine, out of range
    const std::string b = presets_test::bytes_of(p);
    Preset out;
    out.name = "untouched";
    Errors e;
    CHECK(!load_preset(b, kCatalog, out, e));
    CHECK(out.name == "untouched");
    CHECK(describe(e).find("params.gain: out of range") != std::string::npos);
}

}  // namespace

int main() {
    valid_sample();
    catalog_and_ranges();
    neural();
    names_and_paths();
    provenance_and_licence();
    every_refusal_listed();
    load_runs_both();
    std::printf("presets_validate: ok\n");
    return 0;
}
