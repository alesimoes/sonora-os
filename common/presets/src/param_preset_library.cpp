// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/presets/param_preset_library.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include "sonora/sha256.h"

namespace sonora::presets {
namespace {

constexpr const char* kFactory = "factory:";
constexpr const char* kUser = "user:";
constexpr const char* kSuffix = ".json";
constexpr std::size_t kHashDigits = 16;

std::string file_name(const std::string& preset_name) {
    return sha256_hex(preset_name).substr(0, kHashDigits) + kSuffix;
}

// What file_name() can produce, and so the only names an id may carry.
bool generated(const std::string& file) {
    const std::string suffix = kSuffix;
    return file.size() == kHashDigits + suffix.size() &&
           file.compare(kHashDigits, suffix.size(), suffix) == 0 &&
           std::all_of(file.begin(), file.begin() + kHashDigits, [](char c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
           });
}

}  // namespace

ParamPresetLibrary::ParamPresetLibrary(FactorySource factory, std::string user_root, PresetFiles& files)
    : factory_(std::move(factory)), user_root_(std::move(user_root)), files_(files) {}

std::string ParamPresetLibrary::folder(const std::string& native) const {
    return user_root_ + "/" + native;
}

void ParamPresetLibrary::list_factory(const std::string& native, ParamPresetList& out) const {
    std::string bytes, error;
    if (!factory_ || !factory_(native, bytes)) return;
    ParamPresetFile file;
    if (!parse_param_presets(bytes, file, error)) {
        out.problems.push_back("factory presets: " + error);
        return;
    }
    if (file.plugin != native) {
        out.problems.push_back("factory presets: made for \"" + file.plugin + "\"");
        return;
    }
    out.keep = std::move(file.keep);
    for (ParamPreset& p : file.presets) {
        std::string id = kFactory + p.name;
        out.entries.push_back({std::move(id), false, std::move(p)});
    }
}

void ParamPresetLibrary::list_user(const std::string& native, ParamPresetList& out) const {
    if (user_root_.empty()) return;
    std::vector<std::string> names;
    std::string error;
    if (!files_.list(folder(native), names, error)) {
        out.problems.push_back("your presets: " + error);
        return;
    }
    std::vector<ParamPresetEntry> found;
    for (const std::string& name : names) {
        // A temporary of an interrupted save, or something foreign.
        if (!generated(name)) continue;
        std::string bytes, why;
        ParamPresetFile file;
        if (files_.read(folder(native) + "/" + name, kMaxParamPresetBytes, bytes, why) &&
            parse_param_presets(bytes, file, why)) {
            if (file.plugin != native) why = "made for \"" + file.plugin + "\"";
            else if (file.presets.size() != 1) why = "does not hold one preset";
        }
        if (!why.empty()) {
            out.problems.push_back(name + ": " + why);
            continue;
        }
        found.push_back({kUser + name, true, std::move(file.presets.front())});
    }
    std::sort(found.begin(), found.end(), [](const ParamPresetEntry& a, const ParamPresetEntry& b) {
        return a.preset.name != b.preset.name ? a.preset.name < b.preset.name : a.id < b.id;
    });
    std::move(found.begin(), found.end(), std::back_inserter(out.entries));
}

ParamPresetList ParamPresetLibrary::list(const std::string& native) const {
    ParamPresetList out;
    if (!valid_native_name(native)) return out;
    list_factory(native, out);
    list_user(native, out);
    return out;
}

bool ParamPresetLibrary::save(const std::string& native, const ParamPreset& preset, bool replace,
                              std::string& id, bool& taken, std::string& error) {
    taken = false;
    if (!valid_native_name(native)) {
        error = "this plug-in has no presets";
        return false;
    }
    if (user_root_.empty()) {
        error = "no folder is known for your presets on this machine";
        return false;
    }
    if (const std::string why = preset_name_problem(preset.name); !why.empty()) {
        error = "the name " + why;
        return false;
    }
    std::string file = file_name(preset.name);
    for (const ParamPresetEntry& e : list(native).entries) {
        if (e.preset.name != preset.name) continue;
        if (!e.user) {
            error = "\"" + preset.name + "\" is a factory preset; choose another name";
            return false;
        }
        if (!replace) {
            taken = true;
            error = "you already have a preset named \"" + preset.name + "\"";
            return false;
        }
        file = e.id.substr(std::string(kUser).size());
    }
    ParamPresetFile doc;
    doc.plugin = native;
    doc.presets.push_back(preset);
    std::string bytes;
    if (!write_param_presets(doc, bytes, error)) return false;
    if (!files_.write_atomic(folder(native), file, bytes, error)) return false;
    id = kUser + file;
    return true;
}

bool ParamPresetLibrary::remove(const std::string& native, const std::string& id, std::string& error) {
    const std::string prefix = kUser;
    const std::string file = id.rfind(prefix, 0) == 0 ? id.substr(prefix.size()) : std::string();
    if (!valid_native_name(native) || user_root_.empty() || !generated(file)) {
        error = "only your own presets can be deleted";
        return false;
    }
    return files_.remove(folder(native) + "/" + file, error);
}

}  // namespace sonora::presets
