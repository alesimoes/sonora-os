// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone tab's ten controls (ids and ranges the contract's, readouts the
// window's) and Apply for the neural fit: one insert, one undo step, the
// model named by its sha256 in the plugin's saved state; every refusal
// leaves the strip as it was and writes no state file.
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <limits>

#include "sonora/tonematch/fakes.h"
#include "sonora/ui_tone_match/neural_apply.h"
#include "tone_match_test_support.h"

using namespace sonora::ui_tone_match;
namespace tmc = sonora::tonematch;
namespace model = sonora::model;
namespace fs = std::filesystem;

namespace {

const CellParam* find(const std::vector<CellSection>& s, const std::string& key) {
    for (const auto& sec : s)
        for (const auto& p : sec.params)
            if (p.key == key) return &p;
    return nullptr;
}

int test_the_four_sections_and_ten_cells() {
    const auto s = tone_sections(tone_defaults());
    CHECK(s.size() == 4);
    CHECK_EQ_STR(s[0].name, "Input and gate");
    CHECK_EQ_STR(s[1].name, "Model");
    CHECK_EQ_STR(s[2].name, "Trim EQ");
    CHECK_EQ_STR(s[3].name, "Level");
    std::size_t n = 0;
    for (const auto& sec : s) n += sec.params.size();
    CHECK(n == tmc::kParamCount);
    // The ids, ranges and defaults are the contract's.
    for (std::size_t i = 0; i < tmc::kParamCount; ++i) {
        const tmc::ParamSpec& sp = tmc::param_specs()[i];
        const CellParam* c = find(s, sp.id);
        CHECK(c != nullptr);
        CHECK(c->min == sp.min && c->max == sp.max && c->default_value == sp.def);
    }
    CHECK(find(s, "model_variant")->choices == 3 && find(s, "cab_ir")->choices == 2);
    CHECK_EQ_STR(find(s, "eq_low_mid_db")->name, "Low mid");
    return 0;
}

// The three differences against the plugin's own strings are settled here.
int test_the_readouts_settle_the_plugins_three_strings() {
    const auto s = tone_sections(tone_defaults());
    CHECK_EQ_STR(tone_text(*find(s, "gate_threshold_db"), -96.0), "Off");  // not "-96.0 dB"
    CHECK_EQ_STR(tone_text(*find(s, "gate_threshold_db"), -60.0), "-60.0 dB");
    CHECK_EQ_STR(tone_text(*find(s, "mix"), 1.0), "100 %");  // not "1.00"
    CHECK_EQ_STR(tone_text(*find(s, "mix"), 0.5), "50 %");
    CHECK_EQ_STR(tone_text(*find(s, "model_variant"), 0), "Auto");
    CHECK_EQ_STR(tone_text(*find(s, "model_variant"), 1), "Full");  // not "model"
    CHECK_EQ_STR(tone_text(*find(s, "model_variant"), 2), "Eco");
    CHECK_EQ_STR(tone_text(*find(s, "cab_ir"), 0), "Off");
    CHECK_EQ_STR(tone_text(*find(s, "input_db"), 3.25), "3.2 dB");
    CHECK_EQ_STR(tone_text(*find(s, "output_db"), -12.0), "-12.0 dB");
    return 0;
}

int test_values_are_clamped_and_stepped_values_snap() {
    double v = 99.0;
    CHECK(tone_clamp("input_db", v) && v == 24.0);
    v = -50.0;
    CHECK(tone_clamp("eq_high_db", v) && v == -12.0);
    v = 1.4;
    CHECK(tone_clamp("model_variant", v) && v == 1.0);
    v = 0.3;
    CHECK(tone_clamp("mix", v) && v == 0.3);  // continuous: not snapped
    v = 1.0;
    CHECK(!tone_clamp("not_a_param", v));
    v = std::numeric_limits<double>::quiet_NaN();
    CHECK(!tone_clamp("input_db", v));
    CHECK(tone_index("mix") == static_cast<int>(tmc::Param::Mix) && tone_index("x") == -1);
    // Defaults: cab IR off (the reference is miked), mix 100 %.
    const ToneValues d = tone_defaults();
    CHECK(d[static_cast<std::size_t>(tmc::Param::CabIr)] == 0.0f && d[static_cast<std::size_t>(tmc::Param::Mix)] == 1.0f);
    return 0;
}

struct FakeResolver final : PluginResolver {
    bool installed = true;
    std::vector<std::string> keys;
    std::string asked;
    FakeResolver() {
        for (const auto& s : tmc::param_specs()) keys.push_back(s.id);
    }
    bool resolve(const std::string& id, ResolvedPlugin& out, std::string& why) override {
        asked = id;
        if (!installed) {
            why = "The " + step_plugin_name(id) + " plugin is not installed here; nothing was applied.";
            return false;
        }
        out.ref.id = "urn:sonora:native:" + id;
        out.param_keys = keys;
        return true;
    }
};

struct FakeWriter final : StateWriter {
    bool fail = false;
    int writes = 0;
    std::string bytes;
    bool write(const std::string& b, model::StateRef& ref, std::string& why) override {
        if (fail) {
            why = "Cannot write the plugin state.";
            return false;
        }
        ++writes;
        bytes = b;
        ref.sha256 = sonora_sha(b);
        ref.file = model::plugin_state_file(ref.sha256);
        ref.bytes = b.size();
        return true;
    }
    static std::string sonora_sha(const std::string& b) { return std::string(64, b.empty() ? '0' : 'a'); }
};

int test_apply_is_one_insert_one_undo_step() {
    FakeResolver res;
    FakeWriter w;
    ToneValues v = tone_defaults();
    v[static_cast<std::size_t>(tmc::Param::InputDb)] = 3.5f;
    ApplyPlan plan;
    std::string why;
    model::Id next = 100;
    const auto asset = tmc::fakes::fake_asset();
    CHECK(build_neural_apply_plan(asset, v, res, w, 7, {2, 3}, [&next] { return next++; }, plan, why));
    CHECK(res.asked == "tonematch");
    CHECK_EQ_STR(plan.compound.label, "Tone Match: guitar");
    CHECK(plan.compound.ops.size() == 1);
    const auto* add = plan.compound.ops[0].get_if<model::AddInsert>();
    CHECK(add != nullptr);
    CHECK(add->track == 7 && add->slot == 2 && add->insert == 100);
    CHECK(add->params.size() == tmc::kParamCount);
    CHECK(add->state.has_value() && add->state->sha256.size() == 64 && w.writes == 1);
    // The saved state names the model by its content address and holds the values.
    tmc::PluginState parsed;
    CHECK(tmc::parse_state(w.bytes, parsed).empty());
    CHECK(parsed.has_model && parsed.model == asset);
    CHECK(parsed.params[static_cast<std::size_t>(tmc::Param::InputDb)] == 3.5f);
    CHECK(w.bytes.find("assets/tonematch/") != std::string::npos);
    return 0;
}

int test_every_refusal_leaves_the_strip_as_it_was() {
    FakeResolver res;
    FakeWriter w;
    ApplyPlan plan;
    std::string why;
    model::Id next = 1;
    auto id = [&next] { return next++; };
    // No free slot.
    CHECK(!build_neural_apply_plan(tmc::fakes::fake_asset(), tone_defaults(), res, w, 1, {}, id, plan, why));
    CHECK_EQ_STR(why, "Needs 1 free insert slot; this track has 0.");
    // An invalid asset (a path that is not the content address).
    tmc::ToneModelAsset bad = tmc::fakes::fake_asset();
    bad.relative_path = "../../etc/passwd";
    CHECK(!build_neural_apply_plan(bad, tone_defaults(), res, w, 1, {0}, id, plan, why));
    CHECK(why.find("The model is not usable") == 0);
    // The plugin is not installed.
    res.installed = false;
    CHECK(!build_neural_apply_plan(tmc::fakes::fake_asset(), tone_defaults(), res, w, 1, {0}, id, plan, why));
    CHECK_EQ_STR(why, "The Tone Match plugin is not installed here; nothing was applied. The fitted model is kept in "
                      "the session folder (assets/tonematch).");
    // A parameter the installed plugin does not have.
    res.installed = true;
    res.keys.pop_back();
    CHECK(!build_neural_apply_plan(tmc::fakes::fake_asset(), tone_defaults(), res, w, 1, {0}, id, plan, why));
    CHECK(why.find("has no parameter 'mix'") != std::string::npos);
    CHECK(w.writes == 0);  // a state file is only left by an Apply that goes ahead
    // The state cannot be written.
    res.keys.push_back("mix");
    w.fail = true;
    CHECK(!build_neural_apply_plan(tmc::fakes::fake_asset(), tone_defaults(), res, w, 1, {0}, id, plan, why));
    CHECK_EQ_STR(why, "Cannot write the plugin state.");
    CHECK(plan.compound.ops.empty());
    CHECK(next == 1);  // no id was spent
    return 0;
}

struct Dir {
    fs::path path;
    Dir() {
        std::error_code ec;
        path = fs::temp_directory_path(ec) / ("sonora-tmn-apply-" + std::to_string(::getpid()));
        fs::create_directories(path, ec);
    }
    ~Dir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

int test_the_folder_writer_is_content_addressed_and_never_rewrites() {
    Dir d;
    auto w = make_folder_state_writer(d.path.string());
    model::StateRef a, b;
    std::string why;
    CHECK(w->write("state bytes", a, why));
    CHECK(a.file == "Plugin State/" + a.sha256 + ".state" && a.bytes == 11 && a.sha256.size() == 64);
    const fs::path p = d.path / a.file;
    CHECK(fs::exists(p) && fs::file_size(p) == 11);
    const auto stamp = fs::last_write_time(p);
    CHECK(w->write("state bytes", b, why) && b == a);
    CHECK(fs::last_write_time(p) == stamp);
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(d.path / "Plugin State", ec))
        CHECK(e.path().extension() == ".state");  // no .partial left behind
    // A folder that cannot be created is a refusal, not a crash.
    auto none = make_folder_state_writer("/proc/no-such/session");
    CHECK(!none->write("x", a, why) && !why.empty());
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_the_four_sections_and_ten_cells();
    rc |= test_the_readouts_settle_the_plugins_three_strings();
    rc |= test_values_are_clamped_and_stepped_values_snap();
    rc |= test_apply_is_one_insert_one_undo_step();
    rc |= test_every_refusal_leaves_the_strip_as_it_was();
    rc |= test_the_folder_writer_is_content_addressed_and_never_rewrites();
    if (!rc) std::puts("ui_tone_match tone apply: ok");
    return rc;
}
