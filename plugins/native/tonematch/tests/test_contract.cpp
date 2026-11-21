// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match contract (ADR-0323): the asset's content address refuses
// paths outside assets/tonematch; the plugin state round-trips and refuses
// out-of-range, unknown and hostile input instead of clamping; the card's
// `tonematch` block round-trips, keeps each mode under its tier ceiling and
// propagates a non-commercial separator licence.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "sonora/json/json.h"
#include "sonora/tonematch/card_tonematch.h"
#include "sonora/tonematch/fakes.h"
#include "sonora/tonematch/model_asset.h"
#include "sonora/tonematch/plugin_state.h"

namespace {

using namespace sonora::tonematch;

int failures = 0;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, \
                         #cond);                                          \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

bool mentions(const std::vector<std::string>& r, const std::string& what) {
    for (const std::string& s : r)
        if (s.find(what) != std::string::npos) return true;
    return false;
}

void test_asset() {
    const std::string sha(64, 'a');
    CHECK(model_relative_path(sha) == "assets/tonematch/" + sha + ".nam");
    CHECK(card_relative_path(sha) == "assets/tonematch/" + sha + ".card.json");
    CHECK(model_relative_path("../etc/passwd").empty());
    CHECK(!is_sha256(std::string(64, 'A')));
    CHECK(!is_sha256(std::string(63, 'a')));
    CHECK(validate_asset(fakes::fake_asset()).empty());
    CHECK(validate_asset(fakes::fake_asset(false)).empty());

    ToneModelAsset escape = fakes::fake_asset();
    escape.relative_path = "../../home/x.nam";
    CHECK(mentions(validate_asset(escape), "model path"));
    ToneModelAsset self = fakes::fake_asset();
    self.eco_sha256 = self.sha256;
    self.eco_relative_path = self.relative_path;
    CHECK(mentions(validate_asset(self), "eco variant is the model"));
    ToneModelAsset half = fakes::fake_asset(false);
    half.eco_relative_path = "assets/tonematch/x.nam";
    CHECK(mentions(validate_asset(half), "eco sha256"));
}

void test_params() {
    const auto& specs = param_specs();
    for (std::size_t i = 0; i < kParamCount; ++i) {
        CHECK(specs[i].min < specs[i].max);
        CHECK(specs[i].def >= specs[i].min && specs[i].def <= specs[i].max);
        for (std::size_t j = 0; j < i; ++j) CHECK(std::string(specs[i].id) != specs[j].id);
    }
    // The miked reference already holds a cab: the IR is off by default.
    CHECK(spec(Param::CabIr).def == 0.0f);
    CHECK(spec(Param::Mix).def == 1.0f);
}

void test_state_round_trip() {
    for (const PluginState& s : {default_state(), fakes::fake_state()}) {
        const std::string text = format_state(s);
        CHECK(!text.empty());
        PluginState back;
        CHECK(parse_state(text, back).empty());
        CHECK(back == s);
        CHECK(format_state(back) == text);  // canonical
    }
    PluginState partial;
    CHECK(parse_state(R"({"version": 1, "params": {"output_db": -3.0}})", partial).empty());
    CHECK(!partial.has_model);
    CHECK(partial.params[static_cast<std::size_t>(Param::OutputDb)] == -3.0f);
    CHECK(partial.params[static_cast<std::size_t>(Param::Mix)] == 1.0f);
}

void test_state_refusals() {
    PluginState s;
    CHECK(mentions(parse_state("{", s), "not valid JSON"));
    CHECK(mentions(parse_state(R"({"version": 2})", s), "unsupported version"));
    CHECK(mentions(parse_state(R"({"params": {}})", s), "version"));
    CHECK(mentions(parse_state(R"({"version": 1, "params": {"input_db": 40.0}})", s), "out of range"));
    CHECK(mentions(parse_state(R"({"version": 1, "params": {"model_variant": 1.5}})", s), "not an integer"));
    CHECK(mentions(parse_state(R"({"version": 1, "params": {"drive": 1.0}})", s), "unknown drive"));
    CHECK(mentions(parse_state(R"({"version": 1, "extra": 0})", s), "unknown key extra"));
    const std::string sha(64, 'a');
    CHECK(mentions(parse_state(R"({"version": 1, "model": {"sha256": ")" + sha +
                                   R"(", "path": "/tmp/x.nam", "architecture": "lstm"}})",
                               s),
                   "model path"));
    CHECK(mentions(parse_state(R"({"version": 1, "model": {"sha256": ")" + sha + R"(", "path": "assets/tonematch/)" +
                                   sha + R"(.nam", "architecture": "standard"}})",
                               s),
                   "unknown architecture"));
    // A refused state leaves the defaults, never half a state.
    CHECK(s == default_state());
}

TonematchBlock round_trip(const TonematchBlock& b) {
    std::string text, err;
    CHECK(sonora::json::write(tonematch_value(b), text, err));
    sonora::json::Value v;
    sonora::json::Error perr;
    CHECK(sonora::json::parse(text, v, perr));
    TonematchBlock back;
    CHECK(read_tonematch(v, back).empty());
    return back;
}

void test_card_block() {
    for (Mode m : {Mode::Capture, Mode::Isolated, Mode::Mix}) {
        const TonematchBlock b = fakes::fake_block(m);
        CHECK(validate_tonematch(b).empty());
        CHECK(round_trip(b) == b);
    }
    CHECK(tier_within(Tier::NotReached, Tier::Exact));
    CHECK(!tier_within(Tier::Exact, Tier::Matched));

    TonematchBlock over = fakes::fake_block(Mode::Isolated);
    over.tier = Tier::Exact;
    CHECK(mentions(validate_tonematch(over), "beyond what mode isolated"));
    over = fakes::fake_block(Mode::Mix);
    over.tier = Tier::Matched;
    CHECK(mentions(validate_tonematch(over), "beyond what mode mix"));

    TonematchBlock nc = fakes::fake_block(Mode::Mix);
    nc.separator_licence = "CC-BY-NC-4.0";
    CHECK(mentions(validate_tonematch(nc), "personal_non_commercial"));
    nc.licence_label = LicenceLabel::PersonalNonCommercial;
    CHECK(validate_tonematch(nc).empty());

    TonematchBlock sep = fakes::fake_block(Mode::Capture);
    sep.separator_id = "hpss";
    CHECK(mentions(validate_tonematch(sep), "only recorded in mix"));
    TonematchBlock nosep = fakes::fake_block(Mode::Mix);
    nosep.separator_id.clear();
    CHECK(mentions(validate_tonematch(nosep), "needs separator"));

    TonematchBlock region = fakes::fake_block();
    region.region_end_s = region.region_start_s + 2.0f;
    CHECK(mentions(validate_tonematch(region), "5-30 s"));
    TonematchBlock ref = fakes::fake_block();
    ref.reference_sha256 = "song.wav";
    CHECK(mentions(validate_tonematch(ref), "reference_sha256"));

    sonora::json::Value bad = tonematch_value(fakes::fake_block());
    bad.set("artist", sonora::json::Value::string("x"));
    TonematchBlock out;
    CHECK(mentions(read_tonematch(bad, out), "unknown key artist"));
    sonora::json::Value tier = tonematch_value(fakes::fake_block());
    *tier.find("tier") = sonora::json::Value::string("perfect");
    CHECK(mentions(read_tonematch(tier, out), "unknown tier perfect"));
}

}  // namespace

int main() {
    test_asset();
    test_params();
    test_state_round_trip();
    test_state_refusals();
    test_card_block();
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return EXIT_FAILURE;
    }
    std::puts("tonematch contract: ok");
    return EXIT_SUCCESS;
}
