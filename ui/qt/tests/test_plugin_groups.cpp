// SPDX-License-Identifier: GPL-3.0-or-later
//
// The chooser's group table and width rule (ADR-0249): each class and VST3
// sub-category lands where the table says, the first known label wins, "Fx"
// is ignored, and anything unknown is Other. Then the guard: every native
// bundle declares an LV2 class and VST3 sub-categories that map to a named
// group, so a plugin shipped without a class fails here instead of turning
// up under Other.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "plugin_groups.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            return 1;                                                                \
        }                                                                            \
    } while (0)

namespace {

api::PluginInfo with(std::vector<std::string> cats, uint32_t in = 1, uint32_t out = 1) {
    api::PluginInfo p;
    p.name = "X";
    p.categories = std::move(cats);
    p.inputs = in;
    p.outputs = out;
    return p;
}

int table() {
    const std::vector<std::pair<const char*, const char*>> cases = {
        {"Dynamics", "Dynamics"}, {"Compressor", "Dynamics"}, {"Limiter", "Dynamics"},
        {"Gate", "Dynamics"}, {"Expander", "Dynamics"}, {"EQ", "EQ"}, {"Equaliser", "EQ"},
        {"Filter", "EQ"}, {"Distortion", "Distortion/Saturation"},
        {"Waveshaper", "Distortion/Saturation"}, {"Simulator", "Distortion/Saturation"},
        {"Saturator", "Distortion/Saturation"}, {"Reverb", "Reverb"}, {"Delay", "Delay"},
        {"Echo", "Delay"}, {"Modulator", "Modulation"}, {"Chorus", "Modulation"},
        {"Flanger", "Modulation"}, {"Phaser", "Modulation"}, {"Tremolo", "Modulation"},
        {"Pitch", "Modulation"}, {"Spatial", "Modulation"}, {"Utility", "Utility/Analysis"},
        {"Analyzer", "Utility/Analysis"}, {"Analysis", "Utility/Analysis"},
        {"Meter", "Utility/Analysis"}, {"Mastering", "Utility/Analysis"},
        {"Instrument", "Instruments"}, {"Synth", "Instruments"}, {"Generator", "Instruments"},
        {"Weird", "Other"}};
    for (const auto& c : cases) CHECK(group_of(with({c.first})) == c.second);
    // Any case; "Fx" ignored; first known label wins; none is Other.
    CHECK(group_of(with({"rEvErB"})) == "Reverb");
    CHECK(group_of(with({"Fx", "Reverb"})) == "Reverb");
    CHECK(group_of(with({"Fx"})) == "Other");
    CHECK(group_of(with({"Compressor", "Dynamics"})) == "Dynamics");
    CHECK(group_of(with({"Unknown", "Delay", "Reverb"})) == "Delay");
    CHECK(group_of(with({})) == "Other");
    CHECK(plugin_group_names().back() == "Other");
    std::printf("  group table: ok\n");
    return 0;
}

int width_rule() {
    CHECK(fits(with({}, 1, 1), 1));
    CHECK(!fits(with({}, 2, 2), 1));
    CHECK(fits(with({}, 2, 2), 2));
    CHECK(!fits(with({}, 1, 2), 1));   // mono in, stereo out is not offered
    api::PluginInfo refused = with({}, 1, 1);
    refused.usable = false;
    CHECK(!fits(refused, 1));
    std::printf("  width rule: ok\n");
    return 0;
}

// `LV2_CATEGORY "lv2:XPlugin" VST3_CATEGORIES "Fx|A|B"` out of the bundle's
// CMakeLists, as the declared label lists the plugin host reports back.
int native_bundles() {
    namespace fs = std::filesystem;
    int bundles = 0;
    for (const auto& dir : fs::directory_iterator(SONORA_NATIVE_PLUGINS_DIR)) {
        const fs::path file = dir.path() / "CMakeLists.txt";
        if (!fs::exists(file) || dir.path().filename() == "format") continue;
        std::ifstream in(file);
        std::stringstream ss;
        ss << in.rdbuf();
        const std::string text = ss.str();
        std::size_t at = 0;
        while ((at = text.find("LV2_CATEGORY \"lv2:", at)) != std::string::npos) {
            at += 18;
            const std::string lv2 = text.substr(at, text.find("Plugin\"", at) - at);
            const std::size_t v = text.find("VST3_CATEGORIES \"", at);
            CHECK(v != std::string::npos);
            const std::size_t vs = v + 17;
            std::string vst3 = text.substr(vs, text.find('"', vs) - vs);
            std::vector<std::string> subs;
            std::stringstream parts(vst3);
            for (std::string one; std::getline(parts, one, '|');) subs.push_back(one);
            ++bundles;
            if (group_of(with({lv2})) == "Other") {
                std::fprintf(stderr, "%s: LV2 class %s lands in Other\n",
                             dir.path().filename().c_str(), lv2.c_str());
                return 1;
            }
            // VST3 carries sub-categories; "Fx" alone (the cabinet) is fine
            // because the host also reports the LV2 class, but any named one
            // must be known to the table.
            for (const std::string& sub : subs) {
                if (sub != "Fx" && group_of(with({sub})) == "Other") {
                    std::fprintf(stderr, "%s: VST3 sub-category %s lands in Other\n",
                                 dir.path().filename().c_str(), sub.c_str());
                    return 1;
                }
            }
        }
    }
    CHECK(bundles >= 20);
    std::printf("  native bundles: %d declare a mapped class\n", bundles);
    return 0;
}

}  // namespace

int main() {
    if (table() != 0) return 1;
    if (width_rule() != 0) return 1;
    if (native_bundles() != 0) return 1;
    return 0;
}
