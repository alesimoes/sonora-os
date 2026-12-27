// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/insert_start.h"

#include <string>

#include "sonora/model/key_follow.h"

namespace sonora::model {

namespace {

constexpr const char* kNative = "urn:sonora:native:";
constexpr const char* kMonoSuffix = "-mono";

struct Start {
    const char* name;  // the processor's directory under plugins/native
    const char* symbol;
    float value;
};

// Each line exists because the default was measured on real stems to jump the
// level or to do harm on insert (planning/reviews/2026-12-27-usability-*.md).
const Start kStarts[] = {
    // -20 dB at 4:1 took 2 to 8 dB off a stem recorded near full scale. Half of
    // that over the threshold at 2:1 reduces about 5 dB at full scale, and the
    // measured make-up gives the level back.
    {"compressor", "threshold", -10.0f},
    {"compressor", "ratio", 2.0f},
    {"compressor", "auto_makeup", 1.0f},
    // Input and output are the only level controls; 12 dB less in and the same
    // more out leaves a quiet track where it was and a full-scale one 4 to 5 dB
    // down, not 10.
    {"fet", "input", -12.0f},
    {"fet", "output", 12.0f},
    // At -20 it reduced at every level, 5 to 11 dB down on insert. With these a
    // full-scale peak is 2 dB down and a quiet track 1.5 dB up.
    {"varimu", "threshold", -6.0f},
    {"varimu", "output", 1.5f},
    // Drive without a level match turns the track down.
    {"saturator", "drive", 6.0f},
    {"saturator", "level_match", 1.0f},
    {"tube", "level_match", 1.0f},
    {"transient", "level_match", 1.0f},
    // The gapped core, driven enough to be heard on bass.
    {"transformer", "drive", 12.0f},
    {"transformer", "knee", 1.0f},
    // The instant limiter then watches between the samples too.
    {"limiter", "true_peak", 1.0f},
};

}  // namespace

std::vector<ParamValue> insert_start_params(const PluginRef& plugin) {
    std::vector<ParamValue> out;
    if (plugin.format != PluginFormat::Lv2) return out;
    for (const Start& s : kStarts) {
        const std::string uri = std::string(kNative) + s.name;
        if (plugin.id == uri || plugin.id == uri + kMonoSuffix) out.push_back({s.symbol, s.value});
    }
    return out;
}

std::vector<ParamValue> new_insert_params(const PluginRef& plugin, const SessionKey& key) {
    std::vector<ParamValue> out = insert_start_params(plugin);
    const std::vector<ParamValue> tuner = tuner_key_params(plugin, key);
    out.insert(out.end(), tuner.begin(), tuner.end());
    return out;
}

}  // namespace sonora::model
