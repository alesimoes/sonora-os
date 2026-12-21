// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>
#include <set>

#include "sonora/analyze/finisher_learn_tool.h"
#include "sonora/finisher/modern/learn.h"
#include "sonora/json/json.h"

namespace sonora::analyze {

namespace {

using json::Value;

bool fail(std::string& error, const std::string& why) {
    error = "manifest: " + why;
    return false;
}

bool closed(const Value& o, std::initializer_list<const char*> keys, const std::string& where,
            std::string& error) {
    if (!o.is_object()) return fail(error, where + " is not an object");
    for (const auto& m : o.members()) {
        bool known = false;
        for (const char* k : keys) known = known || m.first == k;
        if (!known) return fail(error, where + ": unknown key '" + m.first + "'");
    }
    for (const char* k : keys)
        if (o.find(k) == nullptr) return fail(error, where + ": missing key '" + k + "'");
    return true;
}

bool text_of(const Value& o, const char* key, const std::string& where, std::string& out,
             std::string& error) {
    const Value* v = o.find(key);
    if (!v->is_string() || v->text().empty())
        return fail(error, where + "." + key + " must be a non-empty string");
    out = v->text();
    return true;
}

bool read_before(const Value& b, const std::string& where, std::array<float, 6>& out,
                 std::string& error) {
    if (!closed(b, {"learn_sub", "learn_bass", "learn_lowmid", "learn_mid", "learn_pres", "learn_air"},
                where, error))
        return false;
    for (std::size_t i = 0; i < kLearnParamIds.size(); ++i) {
        double v = 0.0;
        const Value* n = b.find(kLearnParamIds[i]);
        if (!n->is_number() || !n->to_double(v) || !std::isfinite(v) ||
            std::fabs(v) > finisher::modern::kLearnMaxDb)
            return fail(error, where + "." + kLearnParamIds[i] + " must be a number within +-6 dB");
        out[i] = static_cast<float>(v);
    }
    return true;
}

}  // namespace

bool parse_learn_manifest(const std::string& text, std::vector<LearnManifestEntry>& out,
                          std::string& error) {
    Value doc;
    json::Error perr;
    if (!json::parse(text, doc, perr)) return fail(error, "not valid JSON");
    if (!closed(doc, {"schema", "version", "inserts"}, "document", error)) return false;
    std::int64_t version = 0;
    if (!doc.find("schema")->is_string() || doc.find("schema")->text() != kLearnManifestSchema)
        return fail(error, std::string("schema must be ") + kLearnManifestSchema);
    if (!doc.find("version")->to_int64(version) || version != kLearnToolVersion)
        return fail(error, "unknown version");
    const Value& list = *doc.find("inserts");
    if (!list.is_array() || list.items().empty()) return fail(error, "inserts must be a non-empty array");
    std::vector<LearnManifestEntry> entries;
    std::set<std::string> seen;
    for (std::size_t i = 0; i < list.items().size(); ++i) {
        const Value& e = list.items()[i];
        const std::string where = "inserts[" + std::to_string(i) + "]";
        LearnManifestEntry m;
        if (!closed(e, {"insert_id", "role", "engine", "variant", "stem", "before"}, where, error) ||
            !text_of(e, "insert_id", where, m.insert_id, error) || !text_of(e, "role", where, m.role, error) ||
            !text_of(e, "engine", where, m.engine, error) || !text_of(e, "variant", where, m.variant, error) ||
            !text_of(e, "stem", where, m.stem, error) || !read_before(*e.find("before"), where + ".before", m.before, error))
            return false;
        if (!seen.insert(m.insert_id).second) return fail(error, where + ": duplicate insert_id '" + m.insert_id + "'");
        entries.push_back(std::move(m));
    }
    out = std::move(entries);
    return true;
}

}  // namespace sonora::analyze
