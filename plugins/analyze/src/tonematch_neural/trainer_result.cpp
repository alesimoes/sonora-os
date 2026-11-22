// SPDX-License-Identifier: GPL-3.0-or-later
#include <filesystem>
#include <fstream>
#include <sstream>

#include "trainer_runner.h"

namespace sonora::analyze::neural {
namespace {

namespace fs = std::filesystem;
using json::Value;

bool string_field(const Value& o, const char* key, std::string& out, bool required, std::string& error) {
    const Value* v = o.find(key);
    if (v == nullptr) {
        if (required) error = std::string("trainer result: missing ") + key;
        return !required;
    }
    if (!v->is_string()) {
        error = std::string("trainer result: ") + key + " is not a string";
        return false;
    }
    out = v->text();
    return true;
}

// A file name inside out_dir: no separator, no "..", so a hostile result
// cannot point the copy at another file.
bool plain_name(const std::string& n) {
    return !n.empty() && n.find('/') == std::string::npos && n.find('\\') == std::string::npos && n != "." && n != "..";
}

bool model_file(const fs::path& dir, const std::string& name, std::string& out, std::string& error) {
    if (!plain_name(name)) {
        error = "trainer result: '" + name + "' is not a file name inside the output folder";
        return false;
    }
    std::error_code ec;
    const fs::path p = dir / name;
    if (!fs::is_regular_file(p, ec)) {
        error = "trainer result: " + name + " is not there";
        return false;
    }
    out = p.string();
    return true;
}

}  // namespace

bool read_trainer_result(const std::string& out_dir, TrainerResult& out, bool& absent, std::string& error) {
    namespace tm = sonora::tonematch;
    absent = false;
    const fs::path dir(out_dir);
    std::ifstream f(dir / kResultFile, std::ios::binary);
    if (!f) {
        absent = true;
        return true;
    }
    std::stringstream ss;
    ss << f.rdbuf();
    Value root;
    json::Error perr;
    if (!json::parse(ss.str(), root, perr) || !root.is_object()) {
        error = "trainer result: not a JSON object";
        return false;
    }
    std::string schema, stop, model, eco, arch, weights;
    TrainerResult r;
    if (!string_field(root, "schema", schema, true, error) || !string_field(root, "stop", stop, true, error) ||
        !string_field(root, "model", model, true, error) || !string_field(root, "eco", eco, false, error) ||
        !string_field(root, "architecture", arch, true, error) ||
        !string_field(root, "base_model_id", r.base_model_id, true, error) ||
        !string_field(root, "weights_use", weights, true, error))
        return false;
    if (schema != kResultSchema) {
        error = "trainer result: schema " + schema + " is not " + kResultSchema;
        return false;
    }
    if (!parse_fit_stop(stop, r.stop) || !tm::parse_architecture(arch, r.architecture) ||
        !tm::parse_licence_label(weights, r.weights_use)) {
        error = "trainer result: unknown stop, architecture or weights_use";
        return false;
    }
    if (r.base_model_id.empty()) {
        error = "trainer result: base_model_id is empty";
        return false;
    }
    const Value* training = root.find("training");
    if (training == nullptr || !training->is_object()) {
        error = "trainer result: training is missing or not an object";
        return false;
    }
    r.training = *training;
    if (!model_file(dir, model, r.model_path, error)) return false;
    if (!eco.empty() && !model_file(dir, eco, r.eco_path, error)) return false;
    out = std::move(r);
    return true;
}

}  // namespace sonora::analyze::neural
