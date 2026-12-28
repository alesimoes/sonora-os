// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdint>
#include <limits>
#include <utility>

#include "json_fields.h"
#include "sonora/drumkit/hit_doc.h"

namespace sonora::drumkit {

using json::Value;

namespace {

constexpr const char* kVerdictWords[] = {"good", "usable", "poor"};
constexpr const char* kStateWords[] = {"none", "suggested", "accepted", "rejected"};
constexpr const char* kModeWords[] = {"none", "single", "composite", "set"};
constexpr const char* kReasonWords[] = {"next_hit",         "other_instruments", "cymbal_tail", "not_quiet_before",
                                        "clipped",          "unlike_its_class",  "no_separator"};
constexpr std::int64_t kMaxFrame = std::int64_t{1} << 48;
constexpr std::int64_t kMaxId = std::numeric_limits<std::uint32_t>::max();
constexpr std::size_t kMaxPathBytes = 4096;
constexpr float kDb = 400.0f;
constexpr float kBig = 1e9f;

template <class Enum, std::size_t N>
Value word(Enum e, const char* const (&words)[N]) {
    return Value::string(words[static_cast<std::size_t>(e)]);
}

Value hit_value(const Hit& h) {
    Value o = Value::object();
    o.set("id", Value::integer(h.id));
    o.set("drum", word(h.drum, kDrumWords));
    o.set("onset_frame", Value::integer(h.onset_frame));
    o.set("clean_frames", Value::integer(h.clean_frames));
    o.set("score", Value::number_float(h.score));
    o.set("verdict", word(h.verdict, kVerdictWords));
    Value m = Value::object();
    m.set("free_ms", Value::number_float(h.measures.free_ms));
    m.set("before_db", Value::number_float(h.measures.before_db));
    m.set("other_db", Value::number_float(h.measures.other_db));
    m.set("cymbal_db", Value::number_float(h.measures.cymbal_db));
    m.set("clipped_run", Value::integer(h.measures.clipped_run));
    m.set("likeness", Value::number_float(h.measures.likeness));
    o.set("measures", std::move(m));
    Value reasons = Value::array();
    for (const Reason& r : h.reasons) {
        Value one = Value::object();
        one.set("code", word(r.code, kReasonWords));
        one.set("value", Value::number_float(r.value));
        reasons.push(std::move(one));
    }
    o.set("reasons", std::move(reasons));
    o.set("peak_db", Value::number_float(h.peak_db));
    o.set("state", word(h.state, kStateWords));
    return o;
}

Value choice_value(const PieceChoice& c) {
    Value o = Value::object();
    o.set("mode", word(c.mode, kModeWords));
    o.set("hit_id", Value::integer(c.hit_id));
    return o;
}

bool read_hit(const Value& v, std::size_t place, Hit& h, std::string& error) {
    const std::string where = "hit " + std::to_string(place + 1) + " of the list";
    Fields f(v, where, error);
    f.integer("id", h.id, 0, kMaxId);
    f.word("drum", h.drum, kDrumWords);
    f.integer("onset_frame", h.onset_frame, 0, kMaxFrame);
    f.integer("clean_frames", h.clean_frames, 0, kMaxFrame);
    f.number("score", h.score, 0.0f, 100.0f);
    f.word("verdict", h.verdict, kVerdictWords);
    const Value* measures = f.get("measures");
    const std::vector<Value>* reasons = f.array("reasons", 16);
    f.number("peak_db", h.peak_db, -kDb, kDb);
    f.word("state", h.state, kStateWords);
    if (!f.done()) return false;

    Fields m(*measures, where + ", its measures", error);
    m.number("free_ms", h.measures.free_ms, 0.0f, kBig);
    m.number("before_db", h.measures.before_db, -kDb, kDb);
    m.number("other_db", h.measures.other_db, -kDb, kDb);
    m.number("cymbal_db", h.measures.cymbal_db, -kDb, kDb);
    m.integer("clipped_run", h.measures.clipped_run, 0, kMaxId);
    m.number("likeness", h.measures.likeness, 0.0f, 1.0f);
    if (!m.done()) return false;

    for (const Value& r : *reasons) {
        Fields one(r, where + ", a reason", error);
        Reason reason;
        one.word("code", reason.code, kReasonWords);
        one.number("value", reason.value, -kBig, kBig);
        if (!one.done()) return false;
        h.reasons.push_back(reason);
    }
    return true;
}

bool read_choice(const Value& v, const std::string& where, PieceChoice& c, std::string& error) {
    Fields f(v, where, error);
    f.word("mode", c.mode, kModeWords);
    f.integer("hit_id", c.hit_id, 0, kMaxId);
    return f.done();
}

bool read_source(const Value& v, HitSource& s, std::string& error) {
    Fields f(v, "the source", error);
    f.text("path", s.path, kMaxPathBytes);
    f.word("kind", s.kind, kKindWords);
    f.integer("rate", s.rate, 1, 768000);
    f.integer("region_start", s.region_start, 0, kMaxFrame);
    f.integer("region_end", s.region_end, 1, kMaxFrame);
    return f.done();
}

bool read_separation(const Value& v, SeparationUsed& s, std::string& error) {
    Fields f(v, "the separation", error);
    f.boolean("used", s.used);
    f.text("stem_path", s.stem_path, kMaxPathBytes);
    f.text("model", s.model, 256);
    f.text("licence_label", s.licence_label, 256);
    return f.done();
}

bool read_composite(const Value& v, Composite& c, std::string& error) {
    Fields f(v, "a composite", error);
    f.word("drum", c.drum, kDrumWords);
    const std::vector<Value>* ids = f.array("hit_ids", kMaxHits);
    if (!f.done()) return false;
    for (const Value& id : *ids) {
        std::int64_t n = 0;
        if (!id.is_number() || !id.to_int64(n) || n < 0 || n > kMaxId) {
            error = "a composite has a hit number that is not valid";
            return false;
        }
        c.hit_ids.push_back(static_cast<std::uint32_t>(n));
    }
    return true;
}

}  // namespace

bool hit_doc_to_json(const HitDoc& doc, std::string& text, std::string& error) {
    if (!check_hit_doc(doc, error)) return false;
    Value root = Value::object();
    root.set("schema", Value::string(kHitDocSchema));
    Value source = Value::object();
    source.set("path", Value::string(doc.source.path));
    source.set("kind", word(doc.source.kind, kKindWords));
    source.set("rate", Value::integer(doc.source.rate));
    source.set("region_start", Value::integer(doc.source.region_start));
    source.set("region_end", Value::integer(doc.source.region_end));
    root.set("source", std::move(source));
    Value separation = Value::object();
    separation.set("used", Value::boolean(doc.separation.used));
    separation.set("stem_path", Value::string(doc.separation.stem_path));
    separation.set("model", Value::string(doc.separation.model));
    separation.set("licence_label", Value::string(doc.separation.licence_label));
    root.set("separation", std::move(separation));
    Value hits = Value::array();
    for (const Hit& h : doc.hits) hits.push(hit_value(h));
    root.set("hits", std::move(hits));
    Value composites = Value::array();
    for (const Composite& c : doc.composites) {
        Value o = Value::object();
        o.set("drum", word(c.drum, kDrumWords));
        Value ids = Value::array();
        for (std::uint32_t id : c.hit_ids) ids.push(Value::integer(id));
        o.set("hit_ids", std::move(ids));
        composites.push(std::move(o));
    }
    root.set("composites", std::move(composites));
    for (const Drum d : kAllDrums) root.set(drum_word(d), choice_value(doc.choice(d)));
    return json::write(root, text, error);
}

bool hit_doc_from_json(const std::string& text, HitDoc& doc, std::string& error) {
    Value root;
    json::Error bad;
    if (!json::parse(text, root, bad)) {
        error = "the list of hits is damaged: " + bad.message;
        return false;
    }
    Fields f(root, "the list of hits", error);
    std::string schema;
    if (!f.text("schema", schema, 64)) return false;
    if (schema != kHitDocSchema) {
        error = "the list of hits was made by another version of Sonora (" + schema + ")";
        return false;
    }
    const Value* source = f.get("source");
    const Value* separation = f.get("separation");
    const std::vector<Value>* hits = f.array("hits", kMaxHits);
    const std::vector<Value>* composites = f.array("composites", kDrumCount);
    const Value* choices[kDrumCount] = {};
    for (const Drum d : kAllDrums) choices[drum_index(d)] = f.get(drum_word(d));
    if (!f.done()) return false;

    HitDoc out;
    if (!read_source(*source, out.source, error) || !read_separation(*separation, out.separation, error)) return false;
    for (std::size_t i = 0; i < hits->size(); ++i) {
        Hit h;
        if (!read_hit((*hits)[i], i, h, error)) return false;
        out.hits.push_back(std::move(h));
    }
    for (const Value& v : *composites) {
        Composite c;
        if (!read_composite(v, c, error)) return false;
        out.composites.push_back(std::move(c));
    }
    for (const Drum d : kAllDrums) {
        const std::string where = std::string("the ") + drum_name(d) + "'s choice";
        if (!read_choice(*choices[drum_index(d)], where, out.choice(d), error)) return false;
    }
    if (!check_hit_doc(out, error)) return false;
    doc = std::move(out);
    return true;
}

}  // namespace sonora::drumkit
