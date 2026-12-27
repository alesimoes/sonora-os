// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_groups.h"

#include <cctype>

namespace sonora::ui {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

struct Rule {
    const char* label;   // lower case
    const char* group;
};

// LV2 class labels and VST3 sub-categories. "tools" and "pitch shift" are
// what the native VST3 bundles declare where LV2 says Utility and Pitch.
const Rule kRules[] = {
    {"dynamics", "Dynamics"}, {"compressor", "Dynamics"}, {"limiter", "Dynamics"},
    {"gate", "Dynamics"}, {"expander", "Dynamics"},
    {"eq", "EQ"}, {"equaliser", "EQ"}, {"equalizer", "EQ"}, {"filter", "EQ"},
    {"distortion", "Distortion/Saturation"}, {"waveshaper", "Distortion/Saturation"},
    {"simulator", "Distortion/Saturation"}, {"saturator", "Distortion/Saturation"},
    {"reverb", "Reverb"},
    {"delay", "Delay"}, {"echo", "Delay"},
    {"modulator", "Modulation"}, {"chorus", "Modulation"}, {"flanger", "Modulation"},
    {"phaser", "Modulation"}, {"tremolo", "Modulation"}, {"rotary", "Modulation"}, {"pitch", "Modulation"},
    {"modulation", "Modulation"}, {"pitch shift", "Modulation"}, {"spatial", "Modulation"},
    {"utility", "Utility/Analysis"}, {"tools", "Utility/Analysis"},
    {"analyzer", "Utility/Analysis"}, {"analyser", "Utility/Analysis"},
    {"analysis", "Utility/Analysis"}, {"meter", "Utility/Analysis"},
    {"mastering", "Utility/Analysis"},
    {"instrument", "Instruments"}, {"synth", "Instruments"}, {"generator", "Instruments"},
    // Further LV2 classes and VST3 sub-categories (the rest of both specs'
    // lists that have a clear home), so they do not pile up under Other.
    {"amplifier", "Distortion/Saturation"}, {"multiband", "Dynamics"},
    {"allpass", "EQ"}, {"bandpass", "EQ"}, {"highpass", "EQ"}, {"lowpass", "EQ"},
    {"comb", "EQ"}, {"parametric", "EQ"},
    {"granular", "Modulation"}, {"spectral", "Modulation"},
    {"oscillator", "Instruments"}, {"sampler", "Instruments"}, {"drum", "Instruments"},
    {"mixer", "Utility/Analysis"}, {"converter", "Utility/Analysis"},
    {"function", "Utility/Analysis"}, {"constant", "Utility/Analysis"},
    {"envelope", "Utility/Analysis"}, {"restoration", "Utility/Analysis"},
    {"mono", "Utility/Analysis"}, {"stereo", "Utility/Analysis"},
    {"surround", "Utility/Analysis"}, {"up-downmix", "Utility/Analysis"},
    {"network", "Utility/Analysis"},
};

const char* group_for_label(const std::string& label) {
    for (const Rule& r : kRules) {
        if (label == r.label) return r.group;
    }
    return nullptr;
}

}  // namespace

const std::vector<std::string>& plugin_group_names() {
    static const std::vector<std::string> names = {
        "Dynamics", "EQ", "Distortion/Saturation", "Reverb", "Delay", "Modulation",
        "Utility/Analysis", "Instruments", "Other"};
    return names;
}

std::string group_of(const api::PluginInfo& p) {
    for (const std::string& c : p.categories) {
        if (const char* g = group_for_label(lower(c))) return g;
    }
    return "Other";
}

bool fits(const api::PluginInfo& p, uint32_t channels) {
    if (!p.usable) return false;
    return (p.inputs == channels && p.outputs == channels) || (channels == 1 && p.widen);
}

std::string channels_word(uint32_t n) {
    return n == 1 ? "mono" : n == 2 ? "stereo" : std::to_string(n) + "-channel";
}

}  // namespace sonora::ui
