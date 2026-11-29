// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/neural_apply.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>

#include "sonora/sha256.h"
#include "sonora/tonematch/plugin_state.h"

namespace sonora::ui_tone_match {

namespace fs = std::filesystem;

namespace {

class FolderStateWriter final : public StateWriter {
public:
    explicit FolderStateWriter(std::string dir) : dir_(std::move(dir)) {}

    bool write(const std::string& bytes, model::StateRef& ref, std::string& why) override {
        ref.sha256 = sha256_hex(bytes);
        ref.file = model::plugin_state_file(ref.sha256);
        ref.bytes = bytes.size();
        const fs::path p = fs::path(dir_) / ref.file;
        std::error_code ec;
        if (fs::exists(p, ec)) return true;
        fs::create_directories(p.parent_path(), ec);
        if (ec) {
            why = "Cannot create the session's plugin state folder.";
            return false;
        }
        fs::path tmp = p;
        tmp += ".partial";
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            f.flush();
            if (!f) {
                f.close();
                fs::remove(tmp, ec);
                why = "Cannot write the plugin state.";
                return false;
            }
        }
        fs::rename(tmp, p, ec);
        if (ec) {
            fs::remove(tmp, ec);
            why = "Cannot write the plugin state.";
            return false;
        }
        return true;
    }

private:
    std::string dir_;
};

}  // namespace

std::unique_ptr<StateWriter> make_folder_state_writer(const std::string& session_dir) {
    return std::make_unique<FolderStateWriter>(session_dir);
}

std::string neural_state_bytes(const tonematch::ToneModelAsset& asset, const ToneValues& values) {
    tonematch::PluginState s = tonematch::default_state();
    s.has_model = true;
    s.model = asset;
    for (std::size_t i = 0; i < tonematch::kParamCount; ++i) s.params[i] = values[i];
    return tonematch::format_state(s);
}

bool build_neural_apply_plan(const tonematch::ToneModelAsset& asset, const ToneValues& values,
                             PluginResolver& resolver, StateWriter& writer, model::Id track,
                             const std::vector<std::uint8_t>& free_slots,
                             const std::function<model::Id()>& reserve_id, ApplyPlan& out, std::string& why) {
    if (free_slots.empty()) {
        why = not_enough_slots_text(1, 0);
        return false;
    }
    if (const auto refusals = tonematch::validate_asset(asset); !refusals.empty()) {
        why = "The model is not usable: " + refusals.front();
        return false;
    }
    ResolvedPlugin rp;
    if (!resolver.resolve("tonematch", rp, why)) {
        // Only Apply is refused: the fit is not lost, and the operator is told where it is.
        why += " The fitted model is kept in the session folder (assets/tonematch).";
        return false;
    }

    model::AddInsert op;
    op.track = track;
    op.slot = free_slots.front();
    op.plugin = rp.ref;
    for (std::size_t i = 0; i < tonematch::kParamCount; ++i) {
        const std::string id = tonematch::param_specs()[i].id;
        if (std::find(rp.param_keys.begin(), rp.param_keys.end(), id) == rp.param_keys.end()) {
            why = "The Tone Match plugin has no parameter '" + id + "'; nothing was applied.";
            return false;
        }
        op.params.push_back({id, values[i]});
    }
    model::StateRef ref;
    // Written last, after every refusal above: a state file is only left
    // behind by an Apply that goes ahead.
    if (!writer.write(neural_state_bytes(asset, values), ref, why)) return false;
    op.insert = reserve_id();
    op.state = ref;

    ApplyPlan plan;
    plan.compound.label = kApplyLabel;
    plan.compound.ops.push_back(std::move(op));
    out = std::move(plan);
    return true;
}

}  // namespace sonora::ui_tone_match
