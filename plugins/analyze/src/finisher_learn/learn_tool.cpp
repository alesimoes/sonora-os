// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <filesystem>

#include "sonora/analyze/finisher_learn.h"
#include "sonora/analyze/finisher_learn_tool.h"
#include "sonora/analyze/stored_target_profiler.h"
#include "sonora/json/json.h"

namespace sonora::analyze {

namespace {

using json::Value;
namespace mod = finisher::modern;

const mod::SeedProfile* find_role(const std::vector<mod::SeedProfile>& roles, const std::string& id) {
    for (const mod::SeedProfile& p : roles) {
        if (!p.role) continue;
        if (p.profile.id == id || p.profile.id == "role_" + id) return &p;
    }
    return nullptr;
}

// Classic is frozen, the Master has no learn slots, and a generic profile
// has no role knowledge to learn against: each is refused by name.
bool admit(const LearnManifestEntry& e, const std::vector<mod::SeedProfile>& roles,
           const mod::SeedProfile*& role, std::string& error) {
    const std::string who = "insert '" + e.insert_id + "': ";
    if (e.variant != "track") {
        error = who + "only the Track Finisher has Learn slots (variant '" + e.variant + "')";
        return false;
    }
    if (e.engine != "modern") {
        error = who + "engine '" + e.engine + "' is refused: Learn only writes Modern instances";
        return false;
    }
    role = find_role(roles, e.role);
    if (role == nullptr) {
        error = who + "'" + e.role + "' is not a role profile (a generic or unknown profile has no learn target)";
        return false;
    }
    return true;
}

// A stem names a file under the stems root and nothing else: a manifest is
// data from another tool, never a way to read arbitrary files.
bool stem_path(const LearnManifestEntry& e, const std::string& root, std::string& out, std::string& error) {
    if (root.empty()) {
        out = e.stem;
        return true;
    }
    std::string s = e.stem;
    for (char& c : s)
        if (c == '\\') c = '/';
    const std::filesystem::path p(s);
    bool up = false;
    for (const auto& part : p) up = up || part == "..";
    if (p.is_absolute() || p.has_root_name() || p.has_root_directory() || up) {
        error = "insert '" + e.insert_id + "': stem '" + e.stem + "' leaves the stems root";
        return false;
    }
    // The lexical checks do not see a symlink inside the root that points
    // outside it: compare the resolved paths too.
    std::error_code ec;
    const std::filesystem::path base = std::filesystem::weakly_canonical(root, ec);
    const std::filesystem::path full = ec ? std::filesystem::path() : std::filesystem::weakly_canonical(std::filesystem::path(root) / p, ec);
    const auto rel = ec ? std::filesystem::path("..") : full.lexically_relative(base);
    bool outside = rel.empty() || rel.is_absolute();
    for (const auto& part : rel) outside = outside || part == "..";
    if (outside) {
        error = "insert '" + e.insert_id + "': stem '" + e.stem + "' leaves the stems root";
        return false;
    }
    out = (std::filesystem::path(root) / p).string();
    return true;
}

Value number(double v) { return Value::number_float(static_cast<float>(v)); }

Value learn_object(const std::array<float, 6>& v) {
    Value o = Value::object();
    for (std::size_t i = 0; i < kLearnParamIds.size(); ++i) o.set(kLearnParamIds[i], number(v[i]));
    return o;
}

Value moves_json(const mod::LearnResult& r) {
    Value a = Value::array();
    for (const mod::LearnMove& m : r.moves) {
        Value o = Value::object();
        o.set("param", Value::string(kLearnParamIds[m.band]));
        o.set("hz", number(m.hz));
        o.set("gain_db", number(m.gain_db));
        o.set("q", number(m.q));
        a.push(std::move(o));
    }
    return a;
}

// Append-only (schema version 1 is unchanged): the key exists only when Learn
// dropped a boost for a reason the reader should see.
Value notes_json(const mod::LearnResult& r) {
    Value a = Value::array();
    for (std::size_t i = 0; i < r.inside_profile_cut.size(); ++i) {
        if (!r.inside_profile_cut[i]) continue;
        Value o = Value::object();
        o.set("param", Value::string(kLearnParamIds[i]));
        o.set("reason", Value::string(mod::kInsideProfileCut));
        a.push(std::move(o));
    }
    return a;
}

Value taste_json(const mod::LearnResult& r) {
    Value a = Value::array();
    for (const mod::TasteVerdict& t : r.taste) {
        Value o = Value::object();
        o.set("index", Value::integer(static_cast<std::int64_t>(t.index)));
        o.set("origin", Value::string(t.origin == mod::TasteOrigin::Generic ? "generic" : "recording"));
        o.set("applied", Value::boolean(t.applied));
        o.set("suggested", Value::boolean(t.suggested));
        o.set("found", Value::boolean(t.found));
        o.set("excess_db", number(t.excess_db));
        a.push(std::move(o));
    }
    return a;
}

bool learn_one(const LearnManifestEntry& e, const std::string& file, const mod::SeedProfile& role, StemLoader& stems,
               const LearnToolOptions& opt, Value& out, std::string& error) {
    const std::string who = "insert '" + e.insert_id + "': ";
    StemAudio audio;
    std::string why;
    if (!stems.load(file, audio, why) || audio.channels <= 0 || audio.sample_rate <= 0 ||
        audio.samples.empty()) {
        error = who + "cannot read stem '" + e.stem + "'" + (why.empty() ? "" : ": " + why);
        return false;
    }
    StoredTargetProfiler profiler(role.tonal.target);
    FinisherLearn learn(profiler);
    measure::RoleProfileRequest rq;
    rq.role = role.profile.id;
    rq.raw.source = e.insert_id;
    rq.raw.audio.samples = audio.samples.data();
    rq.raw.audio.channels = audio.channels;
    rq.raw.audio.frames = static_cast<long long>(audio.samples.size() / audio.channels);
    rq.raw.audio.sample_rate = audio.sample_rate;
    if (opt.has_section) rq.raw.sections.push_back({opt.start_s, opt.end_s});
    mod::LearnResult result;
    if (!learn.run(rq, role.tonal, result, nullptr, why)) {
        error = who + why;
        return false;
    }
    Value o = Value::object();
    o.set("role", Value::string(role.profile.id));
    o.set("at_target", Value::boolean(result.at_target));
    o.set("learn", learn_object(result.bias_db));
    o.set("before", learn_object(e.before));
    o.set("moves", moves_json(result));
    o.set("taste", taste_json(result));
    Value notes = notes_json(result);
    if (!notes.items().empty()) o.set("notes", std::move(notes));
    out = std::move(o);
    return true;
}

}  // namespace

bool run_finisher_learn(const std::vector<LearnManifestEntry>& manifest,
                        const std::vector<mod::SeedProfile>& roles, StemLoader& stems,
                        const LearnToolOptions& options, std::string& json_out, std::string& error) {
    if (manifest.empty()) {
        error = "manifest: no inserts";
        return false;
    }
    if (options.has_section && !(options.start_s >= 0.0 && options.end_s > options.start_s)) {
        error = "section: need 0 <= start < end";
        return false;
    }
    // Admit every entry before reading any audio: a refusal costs nothing.
    std::vector<const mod::SeedProfile*> picked;
    std::vector<std::string> files;
    for (const LearnManifestEntry& e : manifest) {
        const mod::SeedProfile* role = nullptr;
        if (!admit(e, roles, role, error)) return false;
        picked.push_back(role);
        files.emplace_back();
        if (!stem_path(e, options.stems_root, files.back(), error)) return false;
    }
    Value inserts = Value::object();
    for (std::size_t i = 0; i < manifest.size(); ++i) {
        Value one;
        if (!learn_one(manifest[i], files[i], *picked[i], stems, options, one, error)) return false;
        inserts.set(manifest[i].insert_id, std::move(one));
    }
    Value doc = Value::object();
    doc.set("schema", Value::string(kLearnOutputSchema));
    doc.set("version", Value::integer(kLearnToolVersion));
    doc.set("inserts", std::move(inserts));
    return json::write(doc, json_out, error);
}

bool write_new_file(const std::string& path, const std::string& text, std::string& error) {
    // "x": fail if it exists, atomically, so two runs never overwrite each other.
    std::FILE* f = std::fopen(path.c_str(), "wbx");
    if (f == nullptr) {
        error = "refusing to write " + path + " (it exists or cannot be created)";
        return false;
    }
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    const bool closed = std::fclose(f) == 0;
    if (!ok || !closed) {
        std::remove(path.c_str());   // only the file this call just created
        error = "cannot write " + path;
        return false;
    }
    return true;
}

}  // namespace sonora::analyze
