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
#include <map>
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
        {"Amplifier", "Distortion/Saturation"}, {"Multiband", "Dynamics"},
        {"Allpass", "EQ"}, {"Highpass", "EQ"}, {"Lowpass", "EQ"}, {"Bandpass", "EQ"},
        {"Comb", "EQ"}, {"Parametric", "EQ"}, {"Granular", "Modulation"},
        {"Spectral", "Modulation"}, {"Oscillator", "Instruments"},
        {"Sampler", "Instruments"}, {"Drum", "Instruments"}, {"Mixer", "Utility/Analysis"},
        {"Converter", "Utility/Analysis"}, {"Function", "Utility/Analysis"},
        {"Constant", "Utility/Analysis"}, {"Envelope", "Utility/Analysis"},
        {"Restoration", "Utility/Analysis"}, {"Mono", "Utility/Analysis"},
        {"Stereo", "Utility/Analysis"}, {"Surround", "Utility/Analysis"},
        {"Up-Downmix", "Utility/Analysis"}, {"Network", "Utility/Analysis"},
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
    CHECK(!fits(with({}, 1, 2), 1));   // without the catalog's widen flag
    // ADR-0367: a widening plug-in is offered to a mono track, never to a
    // stereo one as a 1-in/2-out plug-in.
    api::PluginInfo spread = with({}, 1, 2);
    spread.widen = true;
    CHECK(fits(spread, 1) && !fits(spread, 2));
    api::PluginInfo room = with({}, 2, 2);
    room.widen = true;
    CHECK(fits(room, 1) && fits(room, 2));
    api::PluginInfo refused = with({}, 1, 1);
    refused.usable = false;
    CHECK(!fits(refused, 1));
    std::printf("  width rule: ok\n");
    return 0;
}

// Plugin -> group the chooser must show it under (ADR-0249). Imager is
// Spatial (the table's Modulation); Mastering and Mix Bus are Dynamics
// (compressor/limiter chains); the Tuner is an analyser.
const std::map<std::string, std::string>& expected() {
    static const std::map<std::string, std::string> m = {
        {"air", "EQ"}, {"channel", "EQ"}, {"chorus", "Modulation"}, {"compressor", "Dynamics"}, {"deesser", "Dynamics"}, {"dehum", "Utility/Analysis"},
        {"delay", "Delay"}, {"eq", "EQ"}, {"drumtrigger", "Dynamics"}, {"fet", "Dynamics"}, {"gate", "Dynamics"},
        {"bass_mono", "Modulation"}, {"stereo_lock", "Modulation"}, {"imager", "Modulation"}, {"limiter", "Dynamics"}, {"mastering", "Dynamics"}, {"mastering2", "Dynamics"},
        {"micro_pitch", "Modulation"}, {"mixbus", "Dynamics"}, {"multiband", "Dynamics"}, {"opto", "Dynamics"},
        {"filter", "EQ"}, {"console_eq", "EQ"}, {"passiveeq", "EQ"}, {"resonance", "EQ"}, {"root", "EQ"}, {"stepped_eq", "EQ"}, {"phaser", "Modulation"}, {"punch", "Dynamics"}, {"reverb", "Reverb"}, {"spring", "Reverb"},
        {"saturator", "Distortion/Saturation"}, {"exciter", "Distortion/Saturation"}, {"tape", "Distortion/Saturation"},
        {"tonaltrim", "EQ"}, {"transformer", "Distortion/Saturation"},
        {"rotary", "Modulation"}, {"transient", "Dynamics"}, {"tremolo", "Modulation"},
        {"tube", "Distortion/Saturation"}, {"tuner", "Utility/Analysis"},
        {"utility", "Utility/Analysis"}, {"varimu", "Dynamics"},
        {"vocal_balance", "EQ"}, {"vocal_rider", "Dynamics"}, {"cab", "Distortion/Saturation"},
        {"tubeneural", "Distortion/Saturation"}, {"tonematch", "Distortion/Saturation"},
        {"amp", "Distortion/Saturation"},
        // AS Sub declares a filter class (no "Bass" group exists, plan native-sub); AS Clip a limiter class.
        {"sub", "EQ"}, {"clip", "Dynamics"},
        // Master and per-track finishers: the group their LV2 class gives.
        {"finisher", "Dynamics"}, {"finisher_track", "EQ"},
        // No LV2/VST3 bundle yet: the group they must declare when one lands.
        {"tonematch_drum", "Dynamics"}};
    return m;
}
const std::set<std::string> kBundleless = {"tonematch_drum"};

// `LV2_CATEGORY "lv2:XPlugin" VST3_CATEGORIES "Fx|A|B"` out of the bundle's
// CMakeLists, as the declared label lists the plugin host reports back.
int native_bundles() {
    namespace fs = std::filesystem;
    int bundles = 0;
    std::set<std::string> seen;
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
            const std::string name = dir.path().filename().string();
            // Both formats must land in the same, named group, and in the
            // group this table expects: the browser must never show a native
            // plugin under Other, nor in a group the owner would not look in.
            const std::string lv2_group = group_of(with({lv2}));
            std::vector<std::string> vst3_labels;
            for (const std::string& sub : subs) vst3_labels.push_back(sub);
            const std::string vst3_group = group_of(with(vst3_labels));
            const auto want = expected().find(name);
            if (want == expected().end()) {
                std::fprintf(stderr, "%s: bundle not in the expected table\n", name.c_str());
                return 1;
            }
            if (lv2_group != want->second || vst3_group != want->second) {
                std::fprintf(stderr, "%s: LV2 %s -> %s, VST3 %s -> %s, expected %s\n",
                             name.c_str(), lv2.c_str(), lv2_group.c_str(), vst3.c_str(),
                             vst3_group.c_str(), want->second.c_str());
                return 1;
            }
            seen.insert(name);
        }
    }
    // Every plugin dir is either a bundle above or listed as not bundled yet.
    for (const auto& kv : expected()) {
        if (!seen.count(kv.first)) {
            CHECK(kBundleless.count(kv.first) == 1);
        }
    }
    for (const auto& dir : fs::directory_iterator(SONORA_NATIVE_PLUGINS_DIR)) {
        const std::string n = dir.path().filename().string();
        if (!fs::exists(dir.path() / "quality.json")) continue;
        if (!expected().count(n)) {
            std::fprintf(stderr, "%s: native plugin missing from the expected table\n", n.c_str());
            return 1;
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
