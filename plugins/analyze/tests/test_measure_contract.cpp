// SPDX-License-Identifier: GPL-3.0-or-later
//
// The measurement contract (plan finisher.role_rack, S0b), without audio:
//   1. a report round-trips through JSON to the same bytes, as doubles;
//   2. the validator refuses missing, unknown, mistyped or out-of-range
//      fields, an unknown version or kind, a role profile without a role,
//      bands off the 58-band 1/6-octave grid, a cut_here flag that
//      disagrees with the rule, any boost in a cut_here band, stereo and
//      tone bands off their grids, inconsistent sections;
//   3. a negative or inverted section is refused, never read as "to the
//      end";
//   4. the fakes satisfy the interfaces and return valid, deterministic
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

static Value role_doc() {
    FakeRoleProfiler p;
    RoleProfileRequest req;
    req.role = "guitar_base";
    MeasureReport r;
    std::string e;
    p.profile(req, r, e);
    return to_json(r);
}

static Value measure_doc() { return to_json(canned_report(ReportKind::Measure, "strip 1")); }

static void expect_refused(const char* field, const Value& base,
                           const std::function<void(Value&)>& mutate) {
    Value doc = base;
    mutate(doc);
    std::string error;
    const bool ok = validate(doc, error);
    if (ok || error.find(field) == std::string::npos) {
        std::fprintf(stderr, "not refused on %s (error: '%s')\n", field, error.c_str());
        ++failures;
    }
}

static void erase_key(Value& obj, const char* key) {
    auto& m = obj.members();
    for (auto it = m.begin(); it != m.end(); ++it)
        if (it->first == key) { m.erase(it); return; }
}

static Value& band(Value& d, int i) { return d.find("bands")->items()[i]; }

static void test_round_trip() {
    MeasureReport r;
    std::string e, text, again;
    CHECK(from_json(role_doc(), r, e));
    r.loudness.crest400_db = 12.345678901234;  // a double, not a float
    CHECK(write_report(r, text, e));
    MeasureReport back;
    CHECK(read_report(text, back, e));
    CHECK(back.kind == ReportKind::RoleProfile);
    CHECK(back.role == "guitar_base");
    CHECK(back.loudness.crest400_db == 12.345678901234);
    CHECK(back.bands.size() == 58u && back.bands[0].cut_here && !back.bands[1].cut_here);
    CHECK(back.paths.size() == 2u && back.paths[0].priority == PathPriority::Essential);
    CHECK(back.role_targets.crest400_db.raw == 12.4);
    CHECK(write_report(back, again, e));
    CHECK(again == text);
}

static void test_header_refusals() {
    std::string e;
    CHECK(validate(measure_doc(), e));
    CHECK(validate(role_doc(), e));
    const Value m = measure_doc(), r = role_doc();
    expect_refused("schema", m, [](Value& d) { *d.find("schema") = Value::string("x"); });
    expect_refused("version", m, [](Value& d) { *d.find("version") = Value::integer(2); });
    expect_refused("kind", m, [](Value& d) { *d.find("kind") = Value::string("guess"); });
    expect_refused("source", m, [](Value& d) { *d.find("source") = Value::string(""); });
    expect_refused("sample_rate", m, [](Value& d) { *d.find("sample_rate") = Value::string("48k"); });
    expect_refused("extra", m, [](Value& d) { d.set("extra", Value::integer(1)); });
    expect_refused("tone", m, [](Value& d) { d.set("tone", Value::array()); });
    expect_refused("role", r, [](Value& d) { erase_key(d, "role"); });
    expect_refused("role", r, [](Value& d) { *d.find("role") = Value::string(""); });
    expect_refused("role_targets", r, [](Value& d) { erase_key(d, "role_targets"); });
    expect_refused("role_targets.crest400_db.target", r, [](Value& d) {
        erase_key(*d.find("role_targets")->find("crest400_db"), "target");
    });
    expect_refused("paths[0].priority", r, [](Value& d) {
        *d.find("paths")->items()[0].find("priority") = Value::string("vital");
    });
    expect_refused("paths[1].estimated", r, [](Value& d) {
        erase_key(d.find("paths")->items()[1], "estimated");
    });
}

static void test_body_refusals() {
    const Value m = measure_doc(), r = role_doc();
    expect_refused("loudness", m, [](Value& d) { erase_key(d, "loudness"); });
    expect_refused("loudness.crest400_db", m, [](Value& d) { erase_key(*d.find("loudness"), "crest400_db"); });
    expect_refused("loudness.level_re_mix_lu", m, [](Value& d) { erase_key(*d.find("loudness"), "level_re_mix_lu"); });
    expect_refused("stereo.correlation", m, [](Value& d) {
        *d.find("stereo")->find("correlation") = Value::integer(2);
    });
    expect_refused("stereo.bands", m, [](Value& d) { d.find("stereo")->find("bands")->items().pop_back(); });
    expect_refused("stereo.bands[2].name", m, [](Value& d) {
        *d.find("stereo")->find("bands")->items()[2].find("name") = Value::string("mid");
    });
    expect_refused("tolerances.crest400_db", m, [](Value& d) { erase_key(*d.find("tolerances"), "crest400_db"); });
    expect_refused("stereo.side_mid_db", m, [](Value& d) { erase_key(*d.find("stereo"), "side_mid_db"); });
    expect_refused("tone[2].cut_here", r, [](Value& d) { erase_key(d.find("tone")->items()[2], "cut_here"); });
    expect_refused("tone[5].target_db", r, [](Value& d) {
        *d.find("tone")->items()[5].find("target_db") = Value::number_lexeme("1");
    });
    expect_refused("tolerances.side_mid_db", m, [](Value& d) { erase_key(*d.find("tolerances"), "side_mid_db"); });
    expect_refused("tolerances.level_re_mix_lu", m, [](Value& d) {
        *d.find("tolerances")->find("level_re_mix_lu") = Value::integer(-1);
    });
    expect_refused("bands", m, [](Value& d) { d.find("bands")->items().pop_back(); });
    expect_refused("bands[3].center_hz", m, [](Value& d) {
        *band(d, 3).find("center_hz") = Value::number_lexeme("31.25");
    });
    expect_refused("bands[2].cut_here", m, [](Value& d) { *band(d, 2).find("cut_here") = Value::integer(1); });
    expect_refused("bands[5].cut_here", m, [](Value& d) { *band(d, 5).find("cut_here") = Value::boolean(true); });
    expect_refused("bands[0].gain_db", r, [](Value& d) { *band(d, 0).find("gain_db") = Value::number_lexeme("0.5"); });
    expect_refused("reference_db", m, [](Value& d) {
        *d.find("cut_here_rule")->find("reference_db") = Value::number_lexeme("-3");
    });
    expect_refused("tone[1].name", r, [](Value& d) {
        *d.find("tone")->items()[1].find("name") = Value::string("low");
    });
    expect_refused("sections", m, [](Value& d) { d.find("sections")->items().clear(); });
    expect_refused("sections[0].start_s", m, [](Value& d) {
        *d.find("sections")->items()[0].find("start_s") = Value::number_lexeme("-1");
    });
    expect_refused("sections[0].end_s", m, [](Value& d) {
        *d.find("sections")->items()[0].find("end_s") = Value::number_lexeme("0");
    });
    expect_refused("sections[0].frames", m, [](Value& d) {
        *d.find("sections")->items()[0].find("frames") = Value::integer(100);
    });
    // A cut in a cut_here band is the allowed shape.
    Value cut = r;
    *band(cut, 0).find("gain_db") = Value::number_lexeme("-3");
    std::string e;
    CHECK(validate(cut, e));
    MeasureReport bad;
    CHECK(from_json(r, bad, e));
    bad.bands[0].gain_db = 2.0;
    std::string out;
    CHECK(!write_report(bad, out, e) && out.empty());
    CHECK(!read_report("{", bad, e));
}

// The defaults are the plan's acceptance tolerances (finisher.role_rack 0b).
static void test_tolerance_defaults() {
    const Tolerances t;
    CHECK(t.level_re_mix_lu == 1.0 && t.tone_band_db == 1.5 && t.crest400_db == 1.0);
    CHECK(t.lra_lu == 1.0 && t.correlation == 0.05 && t.side_mid_db == 1.5);
}

static void test_sections() {
    SectionRecord rec;
    std::string e;
    CHECK(record_section(Section{1.0, 3.5}, 48000, 10.0, rec, e));
    CHECK(rec.duration_s == 2.5 && rec.frames == 120000);
    CHECK(!record_section(Section{-1.0, 3.0}, 48000, 10.0, rec, e) && e.find("negative") != std::string::npos);
    CHECK(!record_section(Section{5.0, 0.0}, 48000, 10.0, rec, e) && e.find("end not after") != std::string::npos);
    CHECK(!record_section(Section{5.0, 5.0}, 48000, 10.0, rec, e));
    CHECK(!record_section(Section{5.0, 11.0}, 48000, 10.0, rec, e));
    FakeMeasurer fake;
    MeasureRequest req;
    req.source = "a";
    req.sections = {Section{2.0, 0.0}};
    MeasureReport r;
    CHECK(!fake.measure(req, r, e));
    req.sections = {Section{0.0, 1.0}, Section{2.0, 4.0}};
    CHECK(fake.measure(req, r, e));
    CHECK(r.sections.size() == 2u && r.sections[1].frames == 96000);
}

static void check_valid(const MeasureReport& r) {
    std::string e;
    if (!validate(to_json(r), e)) {
        std::fprintf(stderr, "fake report invalid: %s\n", e.c_str());
        ++failures;
    }
}

static void test_fakes() {
    FakeMeasurer fake;
    Measurer& m = fake;
    MeasureRequest a, b;
    a.source = "a";
    b.source = "b";
    MeasureReport r1, r2;
    std::string e, t1, t2;
    CHECK(m.measure(a, r1, e) && m.measure(a, r2, e));
    CHECK(r1.kind == ReportKind::Measure);
    check_valid(r1);
    CHECK(write_report(r1, t1, e) && write_report(r2, t2, e) && t1 == t2);
    CHECK(m.compare(a, b, r1, e) && r1.kind == ReportKind::Compare);
    check_valid(r1);
    CHECK(!m.measure(MeasureRequest{}, r1, e));
    CHECK(fake.calls == 4);
    FakeRoleProfiler fp;
    RoleProfiler& p = fp;
    CHECK(!p.profile(RoleProfileRequest{}, r1, e));
    RoleProfileRequest req;
    req.role = "kick";
    CHECK(p.profile(req, r1, e) && r1.role == "kick");
    check_valid(r1);
    for (int i = 0; i < kGridBands; ++i) CHECK(on_grid(i, r1.bands[i].center_hz));
    CHECK(r1.bands[57].center_hz > 14000.0 && r1.bands[57].center_hz < 15000.0);
}

int main() {
    test_round_trip();
    test_header_refusals();
    test_body_refusals();
    test_sections();
    test_tolerance_defaults();
    test_fakes();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("measure contract: ok");
    return 0;
}
