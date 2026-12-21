// SPDX-License-Identifier: GPL-3.0-or-later
//
// Learn through the injected profiler (plan finisher.role_rack S3):
//   1. the fake's report resolves to bounded, broad, deterministic bias;
//   2. Learn twice from the same request is the same result;
//   3. a profiler failure, a plain measure, a report the validator refuses
//      (wrong tone band, non-finite, off-grid band, unknown version) and a
//      cut_here boost are rejected, and `out` is left as it was;
//   4. the report is handed back for "what Learn moved".
#include <cmath>
#include <cstdio>
#include <string>

#include "sonora/analyze/finisher_learn.h"
#include "sonora/analyze/measure/measure_fakes.h"

using namespace sonora::analyze;
using namespace sonora::analyze::measure;
namespace mod = sonora::finisher::modern;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

namespace {

// Returns the fake's report after a mutation, to break one rule at a time.
class MutatingProfiler final : public RoleProfiler {
public:
    explicit MutatingProfiler(void (*mutate)(MeasureReport&)) : mutate_(mutate) {}
    bool profile(const RoleProfileRequest& request, MeasureReport& out, std::string& error) override {
        FakeRoleProfiler fake;
        if (!fake.profile(request, out, error)) return false;
        mutate_(out);
        return true;
    }

private:
    void (*mutate_)(MeasureReport&);
};

class FailingProfiler final : public RoleProfiler {
public:
    bool profile(const RoleProfileRequest&, MeasureReport&, std::string& error) override {
        error = "no audio";
        return false;
    }
};

RoleProfileRequest request() {
    RoleProfileRequest r;
    r.role = "guitar_base";
    r.raw.source = "strip";
    return r;
}

mod::ModernTonal profile() {
    mod::ModernTonal p;
    p.low_boost_max_db = 4.0;
    p.hpf_hz = 15.0;
    p.taste.push_back({mod::BandKind::Notch, 3160.0, -10.7, 18.0, mod::TasteOrigin::Recording, ""});
    p.taste.push_back({mod::BandKind::Bell, 250.0, -2.0, 1.0, mod::TasteOrigin::Generic, ""});
    return p;
}

void test_fake_report_resolves() {
    FakeRoleProfiler fake;
    FinisherLearn learn(fake);
    mod::LearnResult r;
    MeasureReport rep;
    std::string err;
    CHECK(learn.run(request(), profile(), r, &rep, err));
    CHECK(rep.kind == ReportKind::RoleProfile && rep.role == "guitar_base");
    // The fake asks +6.8 on sub (the profile's budget is 4) and -8 on air
    // (an empty band: a cut, clamped to -6); the rest is on target.
    CHECK(r.bias_db[0] == 4.0f);
    CHECK(r.bias_db[5] == -6.0f);
    for (int i = 1; i < 5; ++i) CHECK(r.bias_db[i] == 0.0f);
    CHECK(!r.at_target && r.moves.size() == 2);
    for (const auto& m : r.moves) CHECK(m.q <= mod::kLearnMaxQ);
    CHECK(r.taste.size() == 2 && r.taste[0].suggested && !r.taste[0].found && r.taste[1].applied);
}

void test_twice_is_the_same() {
    FakeRoleProfiler fake;
    FinisherLearn learn(fake);
    mod::LearnResult a, b;
    std::string err;
    CHECK(learn.run(request(), profile(), a, nullptr, err));
    CHECK(learn.run(request(), profile(), b, nullptr, err));
    CHECK(a.bias_db == b.bias_db && a.moves.size() == b.moves.size() && a.at_target == b.at_target);
}

void test_rejections() {
    mod::LearnResult out;
    out.bias_db[2] = 3.0f;   // must survive a refusal untouched
    std::string err;

    FailingProfiler failing;
    CHECK(!FinisherLearn(failing).run(request(), profile(), out, nullptr, err) && err == "no audio");

    struct Case {
        const char* what;
        void (*mutate)(MeasureReport&);
    } cases[] = {
        {"plain measure", [](MeasureReport& r) { r.kind = ReportKind::Measure; r.tone.clear(); r.role.clear(); }},
        {"wrong tone band", [](MeasureReport& r) { r.tone[1].name = "mid"; }},
        {"missing tone band", [](MeasureReport& r) { r.tone.pop_back(); }},
        {"non-finite delta", [](MeasureReport& r) { r.tone[2].delta_db = std::nan(""); }},
        {"band off the grid", [](MeasureReport& r) { r.bands[4].center_hz *= 1.01; }},
        {"short grid", [](MeasureReport& r) { r.bands.pop_back(); }},
        {"unknown version", [](MeasureReport& r) { r.version = 99; }},
        {"boost in a cut_here band", [](MeasureReport& r) { r.bands[0].gain_db = 3.0; }},
        {"role profile without role", [](MeasureReport& r) { r.role.clear(); }},
        {"no sections", [](MeasureReport& r) { r.sections.clear(); }},
    };
    for (const Case& c : cases) {
        MutatingProfiler p(c.mutate);
        err.clear();
        const bool ok = FinisherLearn(p).run(request(), profile(), out, nullptr, err);
        if (ok || err.empty()) std::fprintf(stderr, "not rejected: %s\n", c.what);
        CHECK(!ok && !err.empty());
        CHECK(out.bias_db[2] == 3.0f);
    }
}

}  // namespace

int main() {
    test_fake_report_resolves();
    test_twice_is_the_same();
    test_rejections();
    if (failures == 0) std::printf("test_analyze_finisher_learn: pass\n");
    return failures == 0 ? 0 : 1;
}
