// SPDX-License-Identifier: GPL-3.0-or-later
#include "separation_select.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "hpss_backend.h"
#include "model_backend.h"

namespace sonora::analyze {
namespace {

bool read_file_text(const std::string& path, std::string& text) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    text = ss.str();
    return true;
}

bool has_stem(const ManifestEntry& e, const char* name) {
    return std::find(e.stems.begin(), e.stems.end(), name) != e.stems.end();
}

// The policy refusal as a sentence, empty when the policy allows the model.
std::string policy_refusal(const ManifestEntry& e, const ModelPolicy& p) {
    if (e.weights_status == WeightsStatus::conditional && !p.allow_conditional_models)
        return e.name + ": conditional weights refused (allow_conditional_models is off)";
    if (e.weights_status == WeightsStatus::non_commercial && !p.allow_non_commercial_models)
        return e.name + ": non-commercial weights refused (allow_non_commercial_models is off)";
    return {};
}

// A non_commercial model must have its card, and the card must say so
// (plan §1.2 rule 1): an unlabelled NC model would leave the operator no way
// to tell where a result's sound came from.
bool check_nc_card(const ManifestEntry& e, const SeparationSelect& opt, std::string& error) {
    if (e.weights_status != WeightsStatus::non_commercial) return true;
    const std::string path = opt.cards_root.empty() ? e.card : opt.cards_root + "/" + e.card;
    std::string text;
    const bool ok = opt.read_text ? opt.read_text(path, text) : read_file_text(path, text);
    if (!ok) {
        error = e.name + ": non-commercial model without its card (" + path + " not found)";
        return false;
    }
    if (text.find(kNcCardLabel) == std::string::npos) {
        error = e.name + ": its card does not carry the label \"" + kNcCardLabel + "\"";
        return false;
    }
    return true;
}

}  // namespace

const ManifestEntry* pick_separation_entry(const Manifest& m, const SeparationSelect& opt) {
    if (!opt.model_name.empty()) return find_model(m, opt.model_name);
    for (const ManifestEntry& e : m.models)
        if (has_stem(e, "vocals")) return &e;
    return nullptr;
}

bool choose_separation(const Manifest& manifest, const SeparationSelect& opt, FileDigest& digest,
                       RunnerFactory& factory, SeparationChoice& out, std::string& error) {
    out = SeparationChoice{};
    if (opt.method == SeparationMethod::hpss) {
        out.backend = make_hpss_backend();
        return true;
    }
    // The classical path may stand in only when the operator did not name a
    // model: naming one is asking for exactly that one (ADR-0066 §1).
    const bool may_fall_back = opt.method == SeparationMethod::automatic && opt.model_name.empty();
    auto fall_back = [&](const std::string& why) {
        out.backend = make_hpss_backend();
        out.fallback_reason = why;
        return true;
    };
    auto refuse = [&](const std::string& why) {
        if (may_fall_back) return fall_back(why);
        error = why;
        return false;
    };

    const ManifestEntry* e = pick_separation_entry(manifest, opt);
    if (!e) {
        if (!opt.model_name.empty()) {
            error = opt.model_name + ": not in the manifest";
            return false;
        }
        return refuse("no separation model in the manifest");
    }
    if (e->stems.empty()) {
        error = e->name + ": not a separation model (the manifest entry has no `stems`)";
        return false;
    }
    if (const std::string why = policy_refusal(*e, opt.policy); !why.empty()) return refuse(why);
    const std::string path = opt.models_dir.empty() ? e->file : opt.models_dir + "/" + e->file;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return refuse(e->name + ": not installed on this machine (" + path + ")");
    // After "not installed": a build without ORT must still tell a missing file
    // from a missing runtime, the more actionable cause first.
    if (!opt.onnx_built) return refuse(e->name + ": " + kNoOnnxMessage);

    // Installed from here on: a bad digest, a missing card or a model that
    // fails to load is an error, not a reason to quietly use another path.
    if (!check_nc_card(*e, opt, error)) return false;
    std::unique_ptr<ModelRunner> runner = load_model(manifest, e->name, opt.models_dir, opt.policy, digest, factory, error);
    if (!runner) return false;
    out.backend = make_model_backend(std::move(runner), *e, error);
    if (!out.backend) return false;
    out.entry = *e;
    out.has_entry = true;
    return true;
}

}  // namespace sonora::analyze
