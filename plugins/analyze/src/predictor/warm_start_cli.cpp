// SPDX-License-Identifier: GPL-3.0-or-later
#include "warm_start_cli.h"

#include <filesystem>
#include <system_error>

namespace sonora::analyze {

bool parse_warm_start_arg(const std::string& value, WarmStartChoice& out) {
    if (value == "off") {
        out = {WarmStartMode::Off, ""};
        return true;
    }
    if (value == "auto") {
        out = {WarmStartMode::Auto, ""};
        return true;
    }
    if (!manifest_detail::is_model_name(value)) return false;
    out = {WarmStartMode::Auto, value};
    return true;
}

std::unique_ptr<ParamPredictor> make_warm_start_predictor(const WarmStartChoice& choice,
                                                          const InstrumentProfile& profile,
                                                          const ChainProposal& base_seed, const ManifestArgs& paths,
                                                          RunnerFactory& factory) {
    if (choice.mode == WarmStartMode::Off) return nullptr;
    std::string name = choice.model;
    if (name.empty()) {
        PredictorHead head;
        if (!head_for(profile, head)) return nullptr;
        name = predictor_model_name(head);
    }
    Manifest manifest;
    std::string error;
    if (!load_manifests(paths, manifest, error)) return std::make_unique<UnavailablePredictor>(error);
    if (!find_model(manifest, name))
        return std::make_unique<UnavailablePredictor>(choice.model.empty() ? "no model" : "model '" + name +
                                                                                              "' is not in the manifest");
    const ModelPolicy policy;  // cleared weights only
    auto predictor = load_param_predictor(manifest, name, paths.models_dir, policy, factory, profile, base_seed, error);
    if (!predictor) return std::make_unique<UnavailablePredictor>(error);
    return predictor;
}

std::string running_exe_directory() {
    std::error_code ec;
    const std::filesystem::path exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::string() : exe.parent_path().string();
}

}  // namespace sonora::analyze
