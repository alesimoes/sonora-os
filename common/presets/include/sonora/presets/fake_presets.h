// SPDX-License-Identifier: GPL-3.0-or-later
//
// In-memory fakes for the preset seams (ADR-0330 §6): a file tree and a
// plugin catalog. Header-only, for tests and for UI work before the native
// registry is bound.
#pragma once

#include <map>
#include <string>
#include <utility>

#include "sonora/presets/preset_files.h"
#include "sonora/presets/preset_validate.h"

namespace sonora::presets {

class FakePresetFiles : public PresetFiles {
public:
    // path -> bytes; directories are implied by the paths.
    std::map<std::string, std::string> files;
    int writes = 0;
    bool fail_writes = false;

    bool list(const std::string& dir, std::vector<std::string>& names,
              std::string&) const override {
        const std::string prefix = dir + "/";
        for (const auto& kv : files) {
            if (kv.first.compare(0, prefix.size(), prefix) != 0) continue;
            const std::string rest = kv.first.substr(prefix.size());
            if (rest.find('/') == std::string::npos) names.push_back(rest);
        }
        return true;
    }
    bool read(const std::string& path, std::size_t max_bytes, std::string& out,
              std::string& error) const override {
        const auto it = files.find(path);
        if (it == files.end()) {
            error = "no such file";
            return false;
        }
        if (it->second.size() > max_bytes) {
            error = "file larger than " + std::to_string(max_bytes) + " bytes";
            return false;
        }
        out = it->second;
        return true;
    }
    bool write_atomic(const std::string& dir, const std::string& name,
                      std::string_view bytes, std::string& error) override {
        if (fail_writes) {
            error = "write refused (fake)";
            return false;
        }
        ++writes;
        files[dir + "/" + name] = std::string(bytes);
        return true;
    }
    bool remove(const std::string& path, std::string& error) override {
        if (files.erase(path) == 0) {
            error = "no such file";
            return false;
        }
        return true;
    }
};

class FakePluginCatalog : public PluginCatalog {
public:
    // plugin id -> param id -> range
    std::map<std::string, std::map<std::string, ParamRange>> plugins;

    void add(const std::string& plugin, const std::string& param, float lo, float hi) {
        plugins[plugin][param] = ParamRange{lo, hi};
    }
    bool has_plugin(std::string_view id) const override {
        return plugins.count(std::string(id)) != 0;
    }
    bool param_range(std::string_view plugin, std::string_view param,
                     ParamRange& out) const override {
        const auto p = plugins.find(std::string(plugin));
        if (p == plugins.end()) return false;
        const auto r = p->second.find(std::string(param));
        if (r == p->second.end()) return false;
        out = r->second;
        return true;
    }
};

}  // namespace sonora::presets
