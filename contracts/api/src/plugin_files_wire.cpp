// SPDX-License-Identifier: GPL-3.0-or-later
//
// plugin.file.set's argument and the insert.info reply (ADR-0345,
// protocol 113).
#include "sonora/api/plugin_files.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace sonora::api {

namespace {

constexpr const char* kSetKey = "plugin.file.set";
constexpr const char* kInfoKey = "insert.info";

bool parse_u64(std::string_view s, uint64_t& out) {
    if (s.empty() || s.size() > 20) return false;
    uint64_t v = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return false;
        const uint64_t d = static_cast<uint64_t>(c - '0');
        if (v > (UINT64_MAX - d) / 10) return false;
        v = v * 10 + d;
    }
    out = v;
    return true;
}

std::string text_refusal(const char* what, std::string_view value, std::size_t cap,
                         bool required) {
    if (value.empty()) return required ? std::string(what) + " is empty" : std::string();
    if (value.size() > cap) {
        return std::string(what) + " of " + std::to_string(value.size()) +
               " bytes is over the cap of " + std::to_string(cap);
    }
    for (const char c : value) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7F) {
            return std::string(what) + " holds byte " + std::to_string(u) +
                   ", which the text cannot carry";
        }
    }
    return {};
}

std::string path_refusal(std::string_view path) {
    if (std::string why = text_refusal("path", path, kMaxFilePathBytes, false); !why.empty()) {
        return why;
    }
    if (!path.empty() && !is_absolute_file_path(path)) return "path is not absolute";
    return {};
}

std::string slot_id_refusal(std::string_view id) {
    if (std::string why = text_refusal("slot", id, kMaxFileSlotIdBytes, true); !why.empty()) {
        return why;
    }
    for (const char c : id)
        if (c == '=' || c == ',') return "slot holds '=' or ','";
    return {};
}

std::string extension_refusal(const std::string& e) {
    if (e.empty() || e.size() > kMaxFileExtensionBytes) return "an empty or too long extension";
    for (const char c : e)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) {
            return "extension \"" + e + "\" is not lower-case letters and digits";
        }
    return {};
}

std::string slot_refusal(const PluginFileSlotInfo& s) {
    if (std::string why = slot_id_refusal(s.id); !why.empty()) return why;
    if (std::string why = text_refusal("name", s.name, kMaxFileSlotNameBytes, true); !why.empty()) {
        return "slot " + s.id + ": " + why;
    }
    if (s.extensions.size() > kMaxFileExtensions) return "slot " + s.id + " has too many extensions";
    for (const std::string& e : s.extensions)
        if (std::string why = extension_refusal(e); !why.empty()) return "slot " + s.id + ": " + why;
    if (std::string why = path_refusal(s.path); !why.empty()) return "slot " + s.id + ": " + why;
    return {};
}

std::vector<std::string_view> split(std::string_view s, char sep) {
    std::vector<std::string_view> out;
    std::size_t pos = 0;
    for (;;) {
        const std::size_t end = s.find(sep, pos);
        out.push_back(s.substr(pos, end == std::string_view::npos ? s.size() - pos : end - pos));
        if (end == std::string_view::npos) return out;
        pos = end + 1;
    }
}

bool parse_slot(std::string_view value, PluginFileSlotInfo& s) {
    const std::vector<std::string_view> f = split(value, '\t');
    if (f.size() != 4) return false;
    s.id = std::string(f[0]);
    s.name = std::string(f[1]);
    if (!f[2].empty())
        for (std::string_view e : split(f[2], ',')) s.extensions.emplace_back(e);
    s.path = std::string(f[3]);
    return true;
}

// Calls `field(key, value)` for each line after the format line; it returns
// false with `why` set to stop.
template <class Field>
bool for_each_line(std::string_view text, const char* format_key, std::string& why, Field field) {
    if (text.size() > kMaxPluginFilesTextBytes) {
        why = std::string(format_key) + " of " + std::to_string(text.size()) +
              " bytes is over the cap";
        return false;
    }
    bool first = true;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) end = text.size();
        const std::string_view line = text.substr(pos, end - pos);
        pos = end + 1;
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            why = std::string(format_key) + " line \"" + std::string(line) + "\" has no '='";
            return false;
        }
        const std::string_view key = line.substr(0, eq);
        const std::string_view value = line.substr(eq + 1);
        if (first) {
            uint64_t format = 0;
            if (key != format_key || !parse_u64(value, format) || format < 1) {
                why = std::string(format_key) + " does not start with \"" + format_key +
                      "=<format>\"";
                return false;
            }
            first = false;
            continue;
        }
        if (!field(key, value)) return false;
    }
    if (first) {
        why = std::string(format_key) + " is empty";
        return false;
    }
    return true;
}

bool once(bool& seen, std::string_view key, const char* format_key, std::string& why) {
    if (seen) why = std::string(format_key) + " names " + std::string(key) + " twice";
    seen = true;
    return why.empty();
}

}  // namespace

bool is_absolute_file_path(std::string_view p) {
    if (!p.empty() && p[0] == '/') return true;
    const bool letter = p.size() >= 3 && ((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z'));
    return letter && p[1] == ':' && (p[2] == '/' || p[2] == '\\');
}

bool file_fits_slot(const PluginFileSlotInfo& slot, std::string_view path) {
    if (slot.extensions.empty()) return true;
    const std::size_t dot = path.rfind('.');
    const std::size_t sep = path.find_last_of("/\\");
    if (dot == std::string_view::npos || (sep != std::string_view::npos && dot < sep)) return false;
    std::string ext(path.substr(dot + 1));
    for (char& c : ext)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    for (const std::string& e : slot.extensions)
        if (e == ext) return true;
    return false;
}

std::string encode_plugin_file_set(const PluginFileSet& m) {
    return std::string(kSetKey) + "=" + std::to_string(kPluginFileSetFormat) + "\ninsert=" +
           std::to_string(m.insert) + "\nslot=" + m.slot + "\npath=" + m.path + "\n";
}

std::string encode_insert_info(const InsertInfo& info) {
    std::string out = std::string(kInfoKey) + "=" + std::to_string(kInsertInfoFormat) +
                      "\ninsert=" + std::to_string(info.insert) + "\n";
    for (const PluginFileSlotInfo& s : info.files) {
        out += "file=" + s.id + "\t" + s.name + "\t";
        for (std::size_t i = 0; i < s.extensions.size(); ++i) {
            if (i) out += ',';
            out += s.extensions[i];
        }
        out += "\t" + s.path + "\n";
    }
    return out;
}

std::string validate_plugin_file_set(const PluginFileSet& m) {
    if (m.insert == 0) return "insert is 0";
    if (std::string why = slot_id_refusal(m.slot); !why.empty()) return why;
    return path_refusal(m.path);
}

std::string validate_insert_info(const InsertInfo& info) {
    if (info.insert == 0) return "insert is 0";
    if (info.files.size() > kMaxFileSlots) {
        return std::to_string(info.files.size()) + " file slots, over the cap of " +
               std::to_string(kMaxFileSlots);
    }
    for (std::size_t i = 0; i < info.files.size(); ++i) {
        if (std::string why = slot_refusal(info.files[i]); !why.empty()) return why;
        for (std::size_t k = 0; k < i; ++k)
            if (info.files[k].id == info.files[i].id) return "slot " + info.files[i].id + " twice";
    }
    return {};
}

bool decode_plugin_file_set(std::string_view text, PluginFileSet& out, std::string& why) {
    out = PluginFileSet{};
    why.clear();
    bool seen_insert = false, seen_slot = false, seen_path = false;
    const bool lines = for_each_line(text, kSetKey, why, [&](std::string_view k, std::string_view v) {
        if (k == "insert") {
            if (!once(seen_insert, k, kSetKey, why)) return false;
            if (parse_u64(v, out.insert)) return true;
            why = "insert \"" + std::string(v) + "\" is not a number";
            return false;
        }
        if (k == "slot") {
            out.slot = std::string(v);
            return once(seen_slot, k, kSetKey, why);
        }
        if (k == "path") {
            out.path = std::string(v);
            return once(seen_path, k, kSetKey, why);
        }
        return true;
    });
    if (!lines) return false;
    if (!seen_insert || !seen_slot || !seen_path) {
        why = std::string(kSetKey) + " has no " + (!seen_insert ? "insert" : !seen_slot ? "slot" : "path");
        return false;
    }
    why = validate_plugin_file_set(out);
    return why.empty();
}

bool decode_insert_info(std::string_view text, InsertInfo& out, std::string& why) {
    out = InsertInfo{};
    why.clear();
    bool seen_insert = false;
    const bool lines = for_each_line(text, kInfoKey, why, [&](std::string_view k, std::string_view v) {
        if (k == "insert") {
            if (!once(seen_insert, k, kInfoKey, why)) return false;
            if (parse_u64(v, out.insert)) return true;
            why = "insert \"" + std::string(v) + "\" is not a number";
            return false;
        }
        if (k != "file") return true;
        if (out.files.size() == kMaxFileSlots) {
            why = "insert.info has more than " + std::to_string(kMaxFileSlots) + " file slots";
            return false;
        }
        PluginFileSlotInfo s;
        if (!parse_slot(v, s)) {
            why = "insert.info file line does not have four tab-separated fields";
            return false;
        }
        out.files.push_back(std::move(s));
        return true;
    });
    if (!lines) return false;
    if (!seen_insert) {
        why = "insert.info has no insert";
        return false;
    }
    why = validate_insert_info(out);
    return why.empty();
}

}  // namespace sonora::api
