// SPDX-License-Identifier: GPL-3.0-or-later
//
// latency.report (protocol 129, plan engine.bounce_realtime_lead B1): a
// fake state block published with known numbers comes back in the report
// as those numbers, a short track carries the header's shortfall, and the
// report's JSON, the schema's examples and the request are checked against
// docs/protocol/ssp/v1.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "sonora/api/fake_latency_report.h"
#include "sonora/api/latency_report.h"
#include "sonora/api/messages.h"
#include "sonora/json/json.h"

namespace fs = std::filesystem;
using namespace sonora::api;
using sonora::api::testing::FakeLatencyState;
using sonora::json::Value;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

bool parse_text(const std::string& text, Value& out) {
    sonora::json::Error error;
    return sonora::json::parse(text, out, error);
}

bool load(const fs::path& p, Value& out) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    if (!in || !parse_text(ss.str(), out)) {
        std::fprintf(stderr, "cannot parse %s\n", p.string().c_str());
        return false;
    }
    return true;
}

double number(const Value& v) {
    double d = 0;
    v.to_double(d);
    return d;
}

bool type_is(const Value& v, const std::string& t) {
    if (t == "object") return v.is_object();
    if (t == "array") return v.is_array();
    if (t == "string") return v.is_string();
    if (t == "boolean") return v.is_bool();
    if (t == "integer") return v.is_number() && v.is_integer_lexeme();
    return v.is_number();
}

// The keywords these two schemas use, and no more: a keyword this test does
// not know fails the schema rather than passing anything.
bool valid(const Value& s, const Value& v) {
    static const char* const kKnown[] = {"$schema", "$id", "title", "description", "type",
                                         "properties", "required", "additionalProperties",
                                         "enum", "minimum", "maximum", "maxLength", "items",
                                         "maxItems", "x-ssp-kind", "x-ssp-runs", "x-ssp-status", "annotations"};
    for (const auto& kv : s.members()) {
        if (std::none_of(std::begin(kKnown), std::end(kKnown),
                         [&](const char* k) { return kv.first == k; })) {
            std::fprintf(stderr, "unknown schema keyword %s\n", kv.first.c_str());
            return false;
        }
    }
    if (const Value* t = s.find("type"); t && !type_is(v, t->text())) return false;
    if (const Value* e = s.find("enum")) {
        if (std::none_of(e->items().begin(), e->items().end(),
                         [&](const Value& x) { return x == v; })) {
            return false;
        }
    }
    if (v.is_number()) {
        if (const Value* m = s.find("minimum"); m && number(v) < number(*m)) return false;
        if (const Value* m = s.find("maximum"); m && number(v) > number(*m)) return false;
    }
    if (const Value* m = s.find("maxLength"); m && v.is_string() && v.text().size() > number(*m)) {
        return false;
    }
    if (v.is_array()) {
        if (const Value* m = s.find("maxItems"); m && v.items().size() > number(*m)) return false;
        if (const Value* i = s.find("items")) {
            for (const Value& x : v.items()) {
                if (!valid(*i, x)) return false;
            }
        }
    }
    if (v.is_object()) {
        const Value* props = s.find("properties");
        if (const Value* r = s.find("required")) {
            for (const Value& k : r->items()) {
                if (v.find(k.text()) == nullptr) return false;
            }
        }
        for (const auto& kv : v.members()) {
            const Value* p = props ? props->find(kv.first) : nullptr;
            if (p == nullptr) {
                const Value* extra = s.find("additionalProperties");
                if (extra && extra->is_bool() && !extra->as_bool()) return false;
                continue;
            }
            if (!valid(*p, kv.second)) return false;
        }
    }
    return true;
}

void version() { CHECK(kProtocolVersion == 129); }

InsertFields insert(uint32_t flags, uint32_t latency) {
    InsertFields f;
    f.flags = kInsertPresent | kInsertActive | flags;
    f.latency_frames = latency;
    return f;
}

LatencyReport known_report() {
    FakeLatencyState fake(2, 1);
    CHECK(fake.ok());
    TransportFields t;
    t.compensation_frames = 1024;
    t.compensation_shortfall_frames = 300;
    std::vector<TrackFields> tracks(2);
    tracks[0].latency_frames = 1024;
    tracks[0].inserts[0] = insert(0, 1024);
    tracks[0].inserts[2] = insert(kInsertBypassed, 64);
    tracks[1].flags = kTrackCompensationShort;
    tracks[1].latency_frames = 1324;
    tracks[1].inserts[1] = insert(0, 1324);
    BusFields bus;
    bus.inserts[0] = insert(0, 32);
    MixBusFields mix;
    mix.bus_count = 1;
    mix.buses = &bus;
    mix.master_latency_frames = 128;
    mix.master_inserts[3] = insert(0, 128);
    const std::vector<LatencyStripIdentity> who = {
        {LatencyStripKind::Track, "t1", "Bass \"DI\"", {"AS Track Finisher", "", "AS Tape"}},
        {LatencyStripKind::Track, "t2", "Lead", {"", "AS Lookahead"}},
        {LatencyStripKind::Bus, "b1", "Verb", {"AS Echo"}},
        {LatencyStripKind::Master, "master", "Master", {"", "", "", "AS Loudness"}},
    };
    return fake.report(t, tracks, mix, 48000, who);
}

void numbers_come_back() {
    const LatencyReport r = known_report();
    CHECK(r.sample_rate == 48000);
    CHECK(r.compensation_frames == 1024);
    CHECK(r.compensation_shortfall_frames == 300);
    CHECK(r.master_latency_frames == 128);
    CHECK(r.strips.size() == 4);
    if (r.strips.size() != 4) return;
    const LatencyStrip& bass = r.strips[0];
    CHECK(bass.id == "t1" && bass.shortfall_frames == 0 && bass.inserts.size() == 2);
    if (bass.inserts.size() == 2) {
        CHECK(bass.inserts[0].slot == 0 && bass.inserts[0].latency_frames == 1024);
        CHECK(bass.inserts[0].plugin == "AS Track Finisher" && !bass.inserts[0].bypassed);
        CHECK(bass.inserts[1].slot == 2 && bass.inserts[1].latency_frames == 64);
        CHECK(bass.inserts[1].plugin == "AS Tape" && bass.inserts[1].bypassed);
    }
    // A short track reports the shortfall as is, never hidden.
    CHECK(r.strips[1].shortfall_frames == 300);
    CHECK(r.strips[1].inserts.size() == 1 && r.strips[1].inserts[0].latency_frames == 1324);
    CHECK(r.strips[2].kind == LatencyStripKind::Bus && r.strips[2].inserts.size() == 1 &&
          r.strips[2].inserts[0].latency_frames == 32 && r.strips[2].shortfall_frames == 0);
    CHECK(r.strips[3].kind == LatencyStripKind::Master && r.strips[3].inserts.size() == 1 &&
          r.strips[3].inserts[0].slot == 3 && r.strips[3].inserts[0].plugin == "AS Loudness");
}

void json_matches_schema(const fs::path& dir) {
    Value schema, doc;
    CHECK(load(dir / "resource.latency_report.schema.json", schema));
    const std::string text = latency_report_json(known_report());
    CHECK(parse_text(text, doc));
    CHECK(valid(schema, doc));
    CHECK(doc.find("compensation_shortfall_frames") &&
          number(*doc.find("compensation_shortfall_frames")) == 300);
    const Value* strips = doc.find("strips");
    CHECK(strips && strips->items().size() == 4);
    if (strips && strips->items().size() == 4) {
        CHECK(strips->items()[0].find("name")->text() == "Bass \"DI\"");
        CHECK(strips->items()[3].find("kind")->text() == "master");
    }
    // An empty session is still a whole answer.
    CHECK(parse_text(latency_report_json(LatencyReport{}), doc) && valid(schema, doc));
}

void examples(const fs::path& dir) {
    for (const char* stem : {"latency.report", "resource.latency_report"}) {
        Value schema, good, bad;
        CHECK(load(dir / (std::string(stem) + ".schema.json"), schema));
        CHECK(load(dir / "examples" / (std::string(stem) + ".valid.json"), good));
        CHECK(load(dir / "examples" / (std::string(stem) + ".invalid.json"), bad));
        CHECK(valid(schema, good));
        CHECK(!valid(schema, bad));
    }
    Value request;
    CHECK(load(dir / "latency.report.schema.json", request));
    const Value* kind = request.find("x-ssp-kind");
    CHECK(kind && kind->text() == "action");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: test_api_latency_report <docs/protocol/ssp/v1>\n");
        return 2;
    }
    const fs::path dir = argv[1];
    version();
    numbers_come_back();
    json_matches_schema(dir);
    examples(dir);
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
