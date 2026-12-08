// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/pitch/tune_sidecar.h"

#include <utility>

#include "sonora/json/json.h"

namespace sonora::pitch {

namespace {

bool refuse(std::string& why, const std::string& reason) {
    why = "tune sidecar: " + reason;
    return false;
}

// A non-negative integer member, refused when missing, fractional or negative.
bool read_count(const json::Value& obj, const char* key, uint64_t& out, std::string& why) {
    const json::Value* v = obj.find(key);
    int64_t n = 0;
    if (v == nullptr || !v->is_number() || !v->to_int64(n) || n < 0) {
        return refuse(why, std::string("'") + key + "' is missing or not a whole number");
    }
    out = uint64_t(n);
    return true;
}

bool read_text(const json::Value& obj, const char* key, std::string& out, std::string& why) {
    const json::Value* v = obj.find(key);
    if (v == nullptr || !v->is_string() || v->text().empty()) {
        return refuse(why, std::string("'") + key + "' is missing or empty");
    }
    out = v->text();
    return true;
}

// The original lives in the session folder and is named from it: an absolute
// path or a step out would let a hand-edited sidecar make the editor read, and
// Remove Unused Audio keep, a file that is not the session's.
bool session_relative(const std::string& path) {
    if (path.empty() || path[0] == '/' || path[0] == '\\') return false;
    if (path.size() >= 2 && path[1] == ':') return false;
    std::size_t from = 0;
    while (from <= path.size()) {
        std::size_t to = path.find_first_of("/\\", from);
        if (to == std::string::npos) to = path.size();
        if (to - from == 2 && path.compare(from, 2, "..") == 0) return false;
        from = to + 1;
    }
    return true;
}

bool refuse_path(std::string& why, const std::string& path) {
    return refuse(why, "the original path '" + path + "' is not inside the session folder");
}

// Note frames count from `start`: they then stay put whatever the region
// playing the copy is trimmed or split to later.
bool notes_inside(const api::TuneSpec& spec, uint64_t length, std::string& why) {
    for (const api::TuneNote& n : spec.notes) {
        if (n.end > length) {
            return refuse(why, "a note ends at frame " + std::to_string(n.end) +
                                   ", past the original's " + std::to_string(length) + " frames");
        }
    }
    return true;
}

}  // namespace

bool tune_sidecar_path_ok(const std::string& path) { return session_relative(path); }

bool write_tune_sidecar(const TuneSidecar& sidecar, std::string& text, std::string& why) {
    if (sidecar.original_path.empty()) return refuse(why, "no original path");
    if (!session_relative(sidecar.original_path)) return refuse_path(why, sidecar.original_path);
    if (!json::valid_utf8(sidecar.original_path)) return refuse(why, "the original path is not UTF-8");
    if (sidecar.original_length == 0) return refuse(why, "the original has no frames");
    if (sidecar.original_start > uint64_t(INT64_MAX) || sidecar.original_length > uint64_t(INT64_MAX)) {
        return refuse(why, "the original's frames are out of range");
    }
    api::TuneSpec spec;
    if (!api::parse_tune_param(sidecar.notes, spec, why)) return false;
    if (!notes_inside(spec, sidecar.original_length, why)) return false;

    json::Value original = json::Value::object();
    original.set("path", json::Value::string(sidecar.original_path));
    original.set("start", json::Value::integer(int64_t(sidecar.original_start)));
    original.set("length", json::Value::integer(int64_t(sidecar.original_length)));
    json::Value root = json::Value::object();
    root.set("schema", json::Value::integer(kTuneSidecarSchema));
    root.set("original", std::move(original));
    root.set("notes", json::Value::string(sidecar.notes));
    std::string error;
    if (!json::write(root, text, error)) return refuse(why, error);
    return true;
}

bool read_tune_sidecar(const std::string& text, TuneSidecar& out, std::string& why) {
    json::Value root;
    json::Error error;
    if (!json::parse(text, root, error)) {
        return refuse(why, "not JSON (line " + std::to_string(error.line) + ": " + error.message + ")");
    }
    if (!root.is_object()) return refuse(why, "not a JSON object");
    uint64_t schema = 0;
    if (!read_count(root, "schema", schema, why)) return false;
    if (schema != uint64_t(kTuneSidecarSchema)) {
        return refuse(why, "schema " + std::to_string(schema) + " is not " +
                               std::to_string(kTuneSidecarSchema));
    }
    const json::Value* original = root.find("original");
    if (original == nullptr || !original->is_object()) return refuse(why, "'original' is missing");
    TuneSidecar got;
    got.schema = kTuneSidecarSchema;
    if (!read_text(*original, "path", got.original_path, why) ||
        !read_count(*original, "start", got.original_start, why) ||
        !read_count(*original, "length", got.original_length, why) ||
        !read_text(root, "notes", got.notes, why)) {
        return false;
    }
    if (got.original_length == 0) return refuse(why, "the original has no frames");
    if (!session_relative(got.original_path)) return refuse_path(why, got.original_path);
    std::string notes_why;
    if (!api::parse_tune_param(got.notes, got.spec, notes_why)) return refuse(why, notes_why);
    if (!notes_inside(got.spec, got.original_length, why)) return false;
    out = std::move(got);
    return true;
}

}  // namespace sonora::pitch
