// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/reference_store.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

#include "sonora/json/json.h"

namespace sonora::ui {

namespace {

constexpr const char* kSchema = "sonora.refcurves/1";

namespace fs = std::filesystem;

json::Value entry_value(const ReferenceEntry& e) {
    json::Value v = json::Value::object();
    v.set("name", json::Value::string(e.name));
    v.set("path", json::Value::string(e.path));
    v.set("enabled", json::Value::boolean(e.enabled));
    v.set("sample_rate", json::Value::number_float(static_cast<float>(e.sample_rate)));
    v.set("length_s", json::Value::number_float(static_cast<float>(e.length_s)));
    json::Value db = json::Value::array();
    // An entry with no curve is stored empty and measured again at load.
    if (e.has_curve()) {
        for (const double d : e.db) db.push(json::Value::number_float(static_cast<float>(d)));
    }
    v.set("db", std::move(db));
    return v;
}

bool number(const json::Value* v, double& out) {
    return v != nullptr && v->is_number() && v->to_double(out) && std::isfinite(out);
}

bool read_entry(const json::Value& v, ReferenceEntry& e) {
    const json::Value* name = v.find("name");
    const json::Value* path = v.find("path");
    const json::Value* enabled = v.find("enabled");
    const json::Value* db = v.find("db");
    if (name == nullptr || !name->is_string() || path == nullptr || !path->is_string() ||
        enabled == nullptr || !enabled->is_bool() || db == nullptr || !db->is_array() ||
        !number(v.find("sample_rate"), e.sample_rate) || !number(v.find("length_s"), e.length_s)) {
        return false;
    }
    e.name = name->text();
    e.path = path->text();
    e.enabled = enabled->as_bool();
    if (db->items().empty()) return true;
    if (db->items().size() != e.db.size()) return false;
    for (std::size_t i = 0; i < e.db.size(); ++i) {
        if (!number(&db->items()[i], e.db[i])) return false;
    }
    e.status = ReferenceEntry::Status::Ok;
    return true;
}

}  // namespace

std::string encode_references(const StoredReferences& stored) {
    json::Value root = json::Value::object();
    root.set("schema", json::Value::string(kSchema));
    root.set("view", json::Value::string(stored.view == 1 ? "reference" : "meters"));
    json::Value list = json::Value::array();
    for (const ReferenceEntry& e : stored.entries) {
        // A refused file is not kept: there is nothing of it to keep.
        if (e.status != ReferenceEntry::Status::Refused) list.push(entry_value(e));
    }
    root.set("references", std::move(list));
    std::string out, error;
    if (!json::write(root, out, error)) out.clear();
    return out;
}

bool decode_references(const std::string& text, StoredReferences& out, std::string& why) {
    json::Value root;
    json::Error error;
    if (!json::parse(text, root, error)) {
        why = "not readable: " + error.message;
        return false;
    }
    const json::Value* schema = root.find("schema");
    if (schema == nullptr || !schema->is_string() || schema->text() != kSchema) {
        why = "written in a form this version does not know";
        return false;
    }
    const json::Value* list = root.find("references");
    if (list == nullptr || !list->is_array()) {
        why = "the list of references is missing";
        return false;
    }
    StoredReferences stored;
    const json::Value* view = root.find("view");
    stored.view = view != nullptr && view->is_string() && view->text() == "reference" ? 1 : 0;
    for (const json::Value& v : list->items()) {
        ReferenceEntry e;
        if (!read_entry(v, e)) {
            why = "a reference in it has a missing or bad value";
            return false;
        }
        stored.entries.push_back(std::move(e));
    }
    out = std::move(stored);
    return true;
}

ReferenceLoad load_references(const std::string& folder, StoredReferences& out, std::string& why) {
    const fs::path file = fs::u8path(folder) / kReferenceFileName;
    std::error_code ec;
    if (!fs::exists(file, ec) && !ec) return ReferenceLoad::Absent;
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    if (in) text << in.rdbuf();
    if (!in) {
        why = "it cannot be opened";
        return ReferenceLoad::Refused;
    }
    return decode_references(text.str(), out, why) ? ReferenceLoad::Loaded : ReferenceLoad::Refused;
}

bool save_references(const std::string& folder, const StoredReferences& stored, std::string& why) {
    const std::string text = encode_references(stored);
    const fs::path file = fs::u8path(folder) / kReferenceFileName;
    const fs::path temporary = fs::u8path(folder) / (std::string(kReferenceFileName) + ".tmp");
    if (text.empty()) {
        why = "a curve holds a number that cannot be written";
        return false;
    }
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out << text;
        out.close();
        if (!out) {
            why = "the session folder cannot be written";
            return false;
        }
    }
    std::error_code ec;
    fs::rename(temporary, file, ec);
    if (ec) {
        why = ec.message();
        return false;
    }
    return true;
}

}  // namespace sonora::ui
