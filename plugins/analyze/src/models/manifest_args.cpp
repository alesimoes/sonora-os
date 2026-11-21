// SPDX-License-Identifier: GPL-3.0-or-later
#include "manifest_args.h"

#include <cstdlib>
#include <filesystem>
#include <system_error>

namespace sonora::analyze {
namespace fs = std::filesystem;
namespace {

std::string env_or_empty(const char* name) {
    const char* v = std::getenv(name);
    return v ? v : "";
}

bool path_exists(const fs::path& p) {
    std::error_code ec;
    return fs::exists(p, ec);
}

}  // namespace

std::string guess_cards_root(const std::string& manifest_path) {
    const fs::path m = fs::path(manifest_path).lexically_normal();
    const fs::path models = m.parent_path();
    const fs::path native = models.parent_path();
    if (models.filename() == "models" && native.filename() == "native" && native.parent_path().filename() == "plugins")
        return native.parent_path().parent_path().string();
    return ".";
}

void resolve_manifest_args(ManifestArgs& a, const std::string& exe_dir) {
    if (a.manifest.empty()) a.manifest = env_or_empty("SONORA_MODELS_MANIFEST");
    if (a.manifest.empty() && !exe_dir.empty()) {
        // The build tree keeps it in data/models/ (like the mastering rules);
        // the install puts it in ../share/sonora/analyze/models/.
        const fs::path tree = fs::path(exe_dir) / "data" / "models" / "manifest.json";
        const fs::path installed = fs::path(exe_dir).parent_path() / "share" / "sonora" / "analyze" / "models" / "manifest.json";
        a.manifest = (path_exists(tree) ? tree : installed).string();
    }
    if (a.local_manifest.empty()) a.local_manifest = env_or_empty("SONORA_MODELS_LOCAL_MANIFEST");
    if (a.models_dir.empty()) a.models_dir = env_or_empty("SONORA_MODELS_DIR");
    if (a.models_dir.empty() && !a.manifest.empty()) a.models_dir = fs::path(a.manifest).parent_path().string();
    if (a.cards_root.empty()) a.cards_root = env_or_empty("SONORA_CARDS_ROOT");
    if (a.cards_root.empty()) a.cards_root = guess_cards_root(a.manifest);
}

bool load_manifests(const ManifestArgs& a, Manifest& out, std::string& error) {
    if (a.manifest.empty()) {
        error = "model manifest: not found; set --manifest or SONORA_MODELS_MANIFEST";
        return false;
    }
    Manifest base;
    if (!load_manifest_file(a.manifest, base, error)) return false;
    if (a.local_manifest.empty()) {
        out = std::move(base);
        return true;
    }
    Manifest local;
    if (!load_manifest_file(a.local_manifest, local, error)) return false;
    return merge_manifests(base, local, out, error);
}

}  // namespace sonora::analyze
