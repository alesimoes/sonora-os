// SPDX-License-Identifier: GPL-3.0-or-later
#include "mb_targets.h"

#include <fstream>
#include <sstream>

#include "mb_extractor.h"
#include "sonora/analyze/tonematch_json.h"

namespace sonora::analyze::mixbalance {

bool load_mix_targets_file(const std::string& path, MixTargetTable& out, std::string& error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error = "mix targets: cannot open " + path;
        return false;
    }
    std::ostringstream text;
    text << f.rdbuf();
    json::Value root;
    return tonematch_json::parse_root(text.str(), root, "mix targets", error) && parse_mix_targets(root, out, error);
}

bool reference_target(const MonoBuffer& reference, const std::string& name, MixTarget& out, std::string& error) {
    MixFeatures f;
    Spectrogram spec;
    if (!extract_bus_features(reference, f, spec, error)) {
        error = "reference " + name + ": " + error;
        return false;
    }
    if (!f.bus_spectrum.valid || !f.bus_dynamics.valid || !f.crest_valid) {
        error = "reference " + name + ": too short to measure its balance (about 5 seconds are needed)";
        return false;
    }
    out = MixTarget{};
    out.reference = true;
    out.reference_path = name;
    out.provisional = false;  // the operator's own file is data, not a placeholder
    out.curve.genre = MixGenre::Flat;
    out.curve.spectrum_db = f.bus_spectrum.db;
    out.curve.dynamics_db = f.bus_dynamics.db;
    out.curve.crest_db = f.crest_db;
    return true;
}

}  // namespace sonora::analyze::mixbalance
