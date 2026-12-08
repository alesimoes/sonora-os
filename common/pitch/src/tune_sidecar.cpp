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

}  // namespace

bool write_tune_sidecar(const TuneSidecar& sidecar, std::string& text, std::string& why) {
    if (sidecar.original_path.empty()) return refuse(why, "no original path");
    if (!json::valid_utf8(sidecar.original_path)) return refuse(why, "the original path is not UTF-8");
    if (sidecar.original_length == 0) return refuse(why, "the original has no frames");
    if (sidecar.original_start > uint64_t(INT64_MAX) || sidecar.original_length > uint64_t(INT64_MAX)) {
        return refuse(why, "the original's frames are out of range");
    }
    api::TuneSpec spec;
    if (!api::parse_tune_param(sidecar.notes, spec, why)) return false;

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
    std::string notes_why;
    if (!api::parse_tune_param(got.notes, got.spec, notes_why)) return refuse(why, notes_why);
    out = std::move(got);
    return true;
}

}  // namespace sonora::pitch
