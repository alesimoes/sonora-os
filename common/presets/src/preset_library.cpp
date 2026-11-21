// SPDX-License-Identifier: GPL-3.0-or-later
//
// The two-tier library (ADR-0330 §4). Ids are parsed back into a tier, a
// family and a file name that must look exactly like one this code
// generates, so an id can never walk out of its folder.
#include <algorithm>

#include "sonora/presets/preset_library.h"
#include "sonora/sha256.h"

namespace sonora::presets {
namespace {

constexpr const char* kSuffix = ".preset.json";
constexpr std::size_t kSlugMax = 40;

const char* tier_word(Tier t) { return t == Tier::Factory ? "factory" : "user"; }

std::string slug(const std::string& name) {
    std::string s;
    for (unsigned char c : name) {
        if (s.size() >= kSlugMax) break;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) s += static_cast<char>(c);
        else if (c >= 'A' && c <= 'Z') s += static_cast<char>(c - 'A' + 'a');
        else if (!s.empty() && s.back() != '-') s += '-';
    }
    while (!s.empty() && s.back() == '-') s.pop_back();
    return s.empty() ? "preset" : s;
}

// What preset_file_name() can produce: [a-z0-9-]+ then "-" 8 hex, suffix.
bool generated_file_name(const std::string& f) {
    const std::string suffix = kSuffix;
    if (f.size() <= suffix.size() + 9 || f.size() > kSlugMax + 9 + suffix.size()) return false;
    if (f.compare(f.size() - suffix.size(), suffix.size(), suffix) != 0) return false;
    const std::string stem = f.substr(0, f.size() - suffix.size());
    const std::size_t dash = stem.size() - 9;
    if (stem[dash] != '-') return false;
    for (std::size_t i = 0; i < stem.size(); ++i) {
        const char c = stem[i];
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        const bool slug_char = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        if (i > dash ? !hex : (i == dash ? false : !slug_char)) return false;
    }
    return stem[0] != '-';
}

bool parse_id(const std::string& id, Tier& tier, Family& family, std::string& file) {
    const std::size_t a = id.find('/');
    if (a == std::string::npos) return false;
    const std::size_t b = id.find('/', a + 1);
    if (b == std::string::npos) return false;
    const std::string t = id.substr(0, a);
    if (t == "factory") tier = Tier::Factory;
    else if (t == "user") tier = Tier::User;
    else return false;
    if (!family_from(id.substr(a + 1, b - a - 1), family)) return false;
    file = id.substr(b + 1);
    return generated_file_name(file);
}

}  // namespace

std::string preset_file_name(Family family, const std::string& name) {
    const std::string h = sha256_hex(std::string(to_string(family)) + "\n" + name);
    return slug(name) + "-" + h.substr(0, 8) + kSuffix;
}

PresetLibrary::PresetLibrary(PresetDirs dirs, PresetFiles& files, const PluginCatalog& catalog)
    : dirs_(std::move(dirs)), files_(files), catalog_(catalog) {}

std::string PresetLibrary::folder(Tier tier, Family family) const {
    const std::string& root = tier == Tier::Factory ? dirs_.factory : dirs_.user;
    return root + "/" + to_string(family);
}

bool PresetLibrary::list_tier(Tier tier, Family family, std::vector<PresetEntry>& out,
                              std::string& error) const {
    if ((tier == Tier::Factory ? dirs_.factory : dirs_.user).empty()) return true;
    std::vector<std::string> names;
    if (!files_.list(folder(tier, family), names, error)) return false;
    for (const auto& n : names) {
        // Temp files of an interrupted write and anything foreign are not
        // presets; they are neither listed nor loaded.
        if (!generated_file_name(n)) continue;
        PresetEntry e;
        e.tier = tier;
        e.family = family;
        e.file = n;
        e.id = std::string(tier_word(tier)) + "/" + to_string(family) + "/" + n;
        Preset p;
        std::string why;
        if (get(e.id, p, why)) {
            e.valid = true;
            e.name = p.name;
        } else {
            e.reason = why;
        }
        out.push_back(std::move(e));
    }
    return true;
}

bool PresetLibrary::list(Family family, std::vector<PresetEntry>& out, std::string& error) const {
    std::vector<PresetEntry> factory, user;
    if (!list_tier(Tier::Factory, family, factory, error)) return false;
    if (!list_tier(Tier::User, family, user, error)) return false;
    const auto order = [](const PresetEntry& a, const PresetEntry& b) {
        return a.name != b.name ? a.name < b.name : a.file < b.file;
    };
    std::sort(user.begin(), user.end(), order);
    std::sort(factory.begin(), factory.end(), order);
    out.clear();
    for (auto& f : factory) {
        const bool shadowed = std::any_of(user.begin(), user.end(), [&](const PresetEntry& u) {
            return u.file == f.file;
        });
        if (!shadowed) out.push_back(std::move(f));
    }
    for (auto& u : user) out.push_back(std::move(u));
    return true;
}

bool PresetLibrary::get(const std::string& id, Preset& out, std::string& error) const {
    Tier tier;
    Family family;
    std::string file;
    if (!parse_id(id, tier, family, file)) {
        error = "not a preset id";
        return false;
    }
    if ((tier == Tier::Factory ? dirs_.factory : dirs_.user).empty()) {
        error = "no such tier on this machine";
        return false;
    }
    std::string bytes;
    if (!files_.read(folder(tier, family) + "/" + file, kMaxFileBytes, bytes, error))
        return false;
    Errors errors;
    Preset p;
    if (!load_preset(bytes, catalog_, p, errors)) {
        error = describe(errors);
        return false;
    }
    if (p.family != family) {
        error = "family does not match its folder";
        return false;
    }
    if (tier == Tier::Factory && p.provenance.source != Source::Factory) {
        error = "factory folder holds a non-factory preset";
        return false;
    }
    out = std::move(p);
    return true;
}

bool PresetLibrary::put(const Preset& p, std::string& id, std::string& error) {
    if (dirs_.user.empty()) {
        error = "no user preset folder on this machine";
        return false;
    }
    if (p.provenance.source == Source::Factory) {
        error = "a user preset cannot claim the factory source";
        return false;
    }
    Errors errors;
    std::string bytes;
    if (!validate(p, catalog_, errors) || !write_preset(p, bytes, errors)) {
        error = describe(errors);
        return false;
    }
    const std::string file = preset_file_name(p.family, p.name);
    if (!files_.write_atomic(folder(Tier::User, p.family), file, bytes, error)) return false;
    id = std::string("user/") + to_string(p.family) + "/" + file;
    return true;
}

bool PresetLibrary::remove(const std::string& id, std::string& error) {
    Tier tier;
    Family family;
    std::string file;
    if (!parse_id(id, tier, family, file)) {
        error = "not a preset id";
        return false;
    }
    if (tier != Tier::User || dirs_.user.empty()) {
        error = "factory presets are read-only";
        return false;
    }
    return files_.remove(folder(tier, family) + "/" + file, error);
}

}  // namespace sonora::presets
