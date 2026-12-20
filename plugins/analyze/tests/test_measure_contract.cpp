// SPDX-License-Identifier: GPL-3.0-or-later
//
// The measurement contract (plan finisher.role_rack, S0b), without audio:
//   1. a report round-trips through JSON to the same bytes;
//   2. the validator refuses a missing field, a wrong type, an unknown
//      version or kind, an out-of-range value, bands that are not 1/6
//      octave, and any boost in a band flagged cut_here;
//   3. the fakes satisfy the interfaces and return valid, deterministic
//      reports.
#include <cstdio>
#include <functional>
#include <string>

#include "sonora/analyze/measure/measure_fakes.h"
#include "sonora/analyze/measure/measure_report.h"

using namespace sonora::analyze::measure;
using sonora::json::Value;

static int failures = 0;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, \
                         #cond);                                          \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

static Value valid_doc() {
    MeasureReport r = canned_report(ReportKind::Measure, "strip 1");
    return to_json(r);
}

// Mutates a valid document and expects the validator to refuse it with an
// error naming `field`.
static void expect_refused(const char* field, const std::function<void(Value&)>& mutate) {
    Value doc = valid_doc();
    mutate(doc);
    std::string error;
    const bool ok = validate(doc, error);
    if (ok || error.find(field) == std::string::npos) {
        std::fprintf(stderr, "not refused on %s (error: '%s')\n", field, error.c_str());
        ++failures;
    }
}

static void test_round_trip() {
    FakeRoleProfiler profiler;
    RoleProfileRequest req;
    req.role = "guitar_base";
    MeasureReport r;
    std::string error;
    CHECK(profiler.profile(req, r, error));
    std::string text;
    CHECK(write_report(r, text, error));
    MeasureReport back;
    CHECK(read_report(text, back, error));
    CHECK(back.kind == ReportKind::RoleProfile);
    CHECK(back.source == "guitar_base");
    CHECK(back.bands.size() == r.bands.size());
    CHECK(back.bands[0].cut_here);
    std::string again;
    CHECK(write_report(back, again, error));
    CHECK(again == text);
}

static void test_validator_refusals() {
    CHECK([] { std::string e; return validate(valid_doc(), e); }());
    expect_refused("schema", [](Value& d) { *d.find("schema") = Value::string("x"); });
    expect_refused("version", [](Value& d) { *d.find("version") = Value::integer(2); });
    expect_refused("kind", [](Value& d) { *d.find("kind") = Value::string("guess"); });
    expect_refused("source", [](Value& d) { *d.find("source") = Value::string(""); });
    expect_refused("sample_rate", [](Value& d) { *d.find("sample_rate") = Value::string("48k"); });
    expect_refused("loudness", [](Value& d) {
        auto& m = d.members();
        for (auto it = m.begin(); it != m.end(); ++it)
            if (it->first == "loudness") { m.erase(it); break; }
    });
    expect_refused("loudness.crest_db", [](Value& d) {
        auto& m = d.find("loudness")->members();
        m.pop_back();
    });
    expect_refused("stereo.correlation", [](Value& d) {
        *d.find("stereo")->find("correlation") = Value::number_float(1.5f);
    });
    expect_refused("tolerances.band_db", [](Value& d) {
        *d.find("tolerances")->find("band_db") = Value::number_float(-1.0f);
    });
    expect_refused("bands", [](Value& d) { d.find("bands")->items().clear(); });
    expect_refused("bands[3].center_hz", [](Value& d) {
        *d.find("bands")->items()[3].find("center_hz") = Value::number_float(1000.0f);
    });
    expect_refused("bands[2].cut_here", [](Value& d) {
        *d.find("bands")->items()[2].find("cut_here") = Value::integer(1);
    });
    expect_refused("gain_db", [](Value& d) {
        Value& b = d.find("bands")->items()[5];
        *b.find("cut_here") = Value::boolean(true);
        *b.find("gain_db") = Value::number_float(0.5f);
    });
    // A cut in a cut-only band is the allowed shape.
    Value cut = valid_doc();
    Value& b = cut.find("bands")->items()[5];
    *b.find("cut_here") = Value::boolean(true);
    *b.find("gain_db") = Value::number_float(-3.0f);
    std::string e;
    CHECK(validate(cut, e));

    // A struct that breaks the schema is never written.
    MeasureReport bad = canned_report(ReportKind::Compare, "a vs b");
    bad.bands[0].cut_here = true;
    bad.bands[0].gain_db = 2.0;
    std::string out;
    CHECK(!write_report(bad, out, e));
    CHECK(out.empty());
    CHECK(!read_report("{", bad, e));
}

static void check_valid(const MeasureReport& r) {
    std::string e;
    CHECK(validate(to_json(r), e));
}

static void test_fakes() {
    FakeMeasurer fake;
    Measurer& m = fake;
    MeasureRequest a;
    a.source = "a";
    MeasureRequest b;
    b.source = "b";
    MeasureReport r1, r2;
    std::string e;
    CHECK(m.measure(a, r1, e));
    CHECK(m.measure(a, r2, e));
    CHECK(r1.kind == ReportKind::Measure);
    check_valid(r1);
    std::string t1, t2;
    CHECK(write_report(r1, t1, e) && write_report(r2, t2, e) && t1 == t2);
    CHECK(m.compare(a, b, r1, e));
    CHECK(r1.kind == ReportKind::Compare);
    check_valid(r1);
    CHECK(!m.measure(MeasureRequest{}, r1, e));
    CHECK(fake.calls == 4);

    FakeRoleProfiler fp;
    RoleProfiler& p = fp;
    CHECK(!p.profile(RoleProfileRequest{}, r1, e));
    RoleProfileRequest req;
    req.role = "kick";
    CHECK(p.profile(req, r1, e));
    check_valid(r1);
}

int main() {
    test_round_trip();
    test_validator_refusals();
    test_fakes();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("measure contract: ok");
    return 0;
}
