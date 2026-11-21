// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference FX contract (ADR-0339): `sonora.refx/1` round-trips through
// strict JSON; the parser refuses a wrong format, unknown keys and enums, a
// bad sha256 and an Exact grade; the JSON schema names the same keys as the
// writer and no path or audio field; the agent payload gate refuses such a
// field at any depth; and the fakes run the pipeline end to end.
#include <atomic>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "sonora/analyze/refx_fakes.h"
#include "sonora/analyze/refx_report_json.h"
#include "sonora/analyze/separation_fakes.h"

using namespace sonora::analyze;

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}

std::string replace(std::string text, const std::string& from, const std::string& to) {
    const std::size_t at = text.find(from);
    if (at != std::string::npos) text.replace(at, from.size(), to);
    return text;
}

// Quarter steps: exact in float, so round trips compare exactly.
RefxReport sample_report() {
    RefxReport r;
    r.reference = {std::string(64, 'a'), 30.0, 48000.0, 120.0};
    r.separation.model = "sep-4";
    r.separation.non_commercial = true;
    r.separation.stems = {{"drums", -12.0, 0.75}, {"vocals", -18.5, 0.5}};
    RefxEffect rev{RefxKind::Reverb, {{"decay_s_1k", 1.75}, {"predelay_ms", 20.0}}, RefxGrade::Matched,
                   "every band in tolerance", RefxMethod::Search};
    RefxEffect width{RefxKind::Width, {{"correlation", 0.25}}, RefxGrade::Approximate, "within 2x",
                     RefxMethod::Dsp};
    r.stems = {{RefxRole::Vocal, {rev, width}}, {RefxRole::Drums, {}}};
    r.chain = {{RefxRole::Vocal, "space", {{"decay", 1.75}, {"mix", -12.0}}}};
    r.search = {0.5, 120, 4.25, 828};
    r.unreached = {"not reachable with the native chain: missing plate below 0.4 s"};
    return r;
}

bool same(const RefxReport& a, const RefxReport& b) {
    std::string ta, tb, e;
    return write_refx_report(a, ta, e) && write_refx_report(b, tb, e) && ta == tb;
}

void test_round_trip() {
    const RefxReport r = sample_report();
    std::string text, error;
    check(write_refx_report(r, text, error), "write");
    RefxReport back;
    check(parse_refx_report(text, back, error), "parse own output");
    check(same(r, back), "round trip is identical");
    check(back.stems.size() == 2 && back.stems[0].effects[0].kind == RefxKind::Reverb, "stems kept");
    check(back.search.seed == 828 && back.search.iterations == 120, "search kept");
}

void test_refusals() {
    std::string text, error;
    write_refx_report(sample_report(), text, error);
    RefxReport out;
    const std::vector<std::pair<std::string, std::string>> bad = {
        {"\"sonora.refx/1\"", "\"sonora.refx/2\""},
        {"\"format\"", "\"path\": \"x\", \"format\""},
        {"\"role\": \"vocal\"", "\"role\": \"singer\""},
        {"\"kind\": \"reverb\"", "\"kind\": \"phaser\""},
        {"\"grade\": \"matched\"", "\"grade\": \"exact\""},
        {"\"method\": \"search\"", "\"method\": \"magic\""},
        {std::string(64, 'a'), std::string(63, 'a') + "G"},
        {"\"confidence\": 0.75", "\"confidence\": 1.5"},
        {"\"plugin_id\": \"space\"", "\"plugin_id\": \"\""},
    };
    for (const auto& b : bad) {
        const std::string mutated = replace(text, b.first, b.second);
        check(mutated != text, "mutation applies");
        check(!parse_refx_report(mutated, out, error), b.second.c_str());
    }
}

void test_privacy_gate() {
    std::string out, error;
    const auto report = refx_report_json(sample_report());
    check(build_refx_agent_payload(report, out, error), "a report is a valid payload");
    for (const char* key : {"path", "audio", "file", "samples"}) {
        auto v = report;
        auto nested = sonora::json::Value::object();
        nested.set(key, sonora::json::Value::string("x"));
        v.set("extra", std::move(nested));
        check(!build_refx_agent_payload(v, out, error), key);
    }
}

// Every object in the schema: `properties` names no forbidden key, and the
// root's `required` equals what the writer emits.
bool schema_clean(const sonora::json::Value& v) {
    if (v.is_object()) {
        for (const auto& m : v.members()) {
            if (m.first == "properties" && m.second.is_object())
                for (const auto& p : m.second.members())
                    if (refx_payload_key_forbidden(p.first)) return false;
            if (!schema_clean(m.second)) return false;
        }
    } else if (v.is_array()) {
        for (const auto& i : v.items())
            if (!schema_clean(i)) return false;
    }
    return true;
}

void test_schema() {
    std::ifstream f(REFX_SCHEMA);
    std::stringstream ss;
    ss << f.rdbuf();
    sonora::json::Value schema;
    std::string error;
    check(tonematch_json::parse_root(ss.str(), schema, "schema", error), "schema parses");
    check(schema_clean(schema), "schema has no path or audio property");
    const auto* req = schema.find("required");
    const auto report = refx_report_json(sample_report());
    bool keys_match = req && req->is_array() && req->items().size() == report.members().size();
    for (std::size_t i = 0; keys_match && i < report.members().size(); ++i)
        keys_match = report.find(req->items()[i].text()) != nullptr;
    check(keys_match, "schema required keys equal the writer's");
}

void test_pipeline_fakes(bool with_estimator) {
    std::vector<float> in(2 * 4800);
    for (std::size_t i = 0; i < 4800; ++i) {
        in[2 * i] = float((i % 100) / 100.0);
        in[2 * i + 1] = 0.5f * in[2 * i];
    }
    FakeSeparationBackend sep("model", "sep-4", false, {{"drums", 0.5f}, {"vocals", 0.5f}, {"bass", 0.0f}});
    FakeWidthDescriptor width;
    FakeRefxEstimator est(with_estimator);
    FakeRefxRenderer renderer;
    FakeRefxSearcher searcher;
    ReferenceFxAnalyzer a(sep, {&width}, &est, renderer, searcher);
    RefxInput input;
    input.audio = {in.data(), 2, 4800, 48000.0};
    input.sha256 = std::string(64, 'b');
    input.roles = {RefxRole::Drums, RefxRole::Vocal, RefxRole::Bass};
    input.seed = 7;
    RunOptions run;
    RefxReport report;
    std::string error, text;
    check(a.analyze(input, run, report, error), "pipeline runs on fakes");
    check(report.stems.size() == 3 && report.stems[1].role == RefxRole::Vocal, "vocals maps to vocal");
    check(report.stems[2].effects[0].grade == RefxGrade::NotReached, "silent stem is not reached");
    check(searcher.last_seed == 7 && renderer.renders == 3, "seed and renders");
    check(with_estimator == (est.calls == 3) && with_estimator == !report.unreached.empty(),
          "estimator only when available; its effect is honestly unreached");
    check(write_refx_report(report, text, error), "pipeline report writes");
    RefxReport back;
    check(parse_refx_report(text, back, error), "pipeline report parses");
    RefxReport again;
    FakeSeparationBackend sep2("model", "sep-4", false, {{"drums", 0.5f}, {"vocals", 0.5f}, {"bass", 0.0f}});
    ReferenceFxAnalyzer b(sep2, {&width}, &est, renderer, searcher);
    check(b.analyze(input, run, again, error) && same(report, again), "same input and seed: same report");

    std::atomic<bool> cancel{true};
    run.cancel = &cancel;
    check(!a.analyze(input, run, report, error) && error == "cancelled", "cancel is honoured");
}

// PR-1 hardening (ADR-0339 amendment): keys match per token, case-blind;
// string values that are paths or URLs are refused; and the writer refuses
// what the parser or the gate would.
void test_privacy_gate_hardened() {
    for (const char* key : {"Path", "FILE", "filePath", "sourceURL", "Audio_Data", "pcm", "file_name", "Samples",
                            "output-directory", "Uri"}) {
        check(refx_payload_key_forbidden(key), key);
    }
    for (const char* key : {"profile", "sample_rate", "plugin_id", "decay_s_1k", "tempo_bpm", "pathology"})
        check(!refx_payload_key_forbidden(key), key);

    for (const char* text : {"/home/me/song.wav", "see /tmp/x/y", "C:\\Users\\me\\a.wav", "c:/a/b", "~/Music/a.wav",
                             "\\\\server\\share", "https://example.org/a", "file:///a/b", "(/var/cache/x/stem.wav)"})
        check(refx_payload_value_forbidden(text), text);
    for (const char* text : {"1/3-octave", "and/or", "not reachable with the native chain: missing plate", "a / b",
                             "within 2x", ""})
        check(!refx_payload_value_forbidden(text), text);

    std::string out, error;
    auto v = refx_report_json(sample_report());
    auto leak = sonora::json::Value::object();
    leak.set("note", sonora::json::Value::string("measured on /home/me/ref.wav"));
    v.set("extra", std::move(leak));
    check(!build_refx_agent_payload(v, out, error), "a path in a string value is refused");
    auto upper = sonora::json::Value::object();
    upper.set("FilePath", sonora::json::Value::string("x"));
    auto v2 = refx_report_json(sample_report());
    v2.set("extra", std::move(upper));
    check(!build_refx_agent_payload(v2, out, error), "a camel-case path key is refused");
}

void test_writer_validates() {
    std::string out, error;
    RefxReport r = sample_report();
    check(write_refx_report(r, out, error), "a good report writes");
    RefxReport exact = sample_report();
    exact.stems[0].effects[0].grade = RefxGrade::Exact;
    check(!write_refx_report(exact, out, error) && !error.empty(), "the writer refuses Exact like the parser");
    RefxReport sha = sample_report();
    sha.reference.sha256 = "not-a-hash";
    check(!write_refx_report(sha, out, error), "the writer refuses a bad sha256");
    RefxReport leak = sample_report();
    leak.stems[0].effects[0].reason = "estimated from /home/me/ref.wav";
    check(!write_refx_report(leak, out, error), "the writer refuses a path in a reason");
    RefxReport range = sample_report();
    range.separation.stems[0].leak_db = 3.0;
    check(!write_refx_report(range, out, error), "the writer refuses leak_db above 0");
}

}  // namespace

int main() {
    test_round_trip();
    test_refusals();
    test_privacy_gate();
    test_privacy_gate_hardened();
    test_writer_validates();
    test_schema();
    test_pipeline_fakes(false);
    test_pipeline_fakes(true);
    if (g_failures) return 1;
    std::puts("refx contract: ok");
    return 0;
}
