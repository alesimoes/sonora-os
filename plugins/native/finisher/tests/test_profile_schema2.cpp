// SPDX-License-Identifier: GPL-3.0-or-later
//
// Profile data schema 2 (ADR-0356 sections 11 and 14): the `modern` block's
// reader and rules, and the path factory's fake. A good block passes; each
// malformed one fails with the rule's name in the error.
#include <cstdio>
#include <string>

#include "check.h"
#include "fake_path_factory.h"
#include "sonora/finisher/modern/profile_schema2.h"
#include "sonora/finisher/modern/seed.h"

namespace m = sonora::finisher::modern;
namespace json = sonora::json;

namespace {

// A snare-like block: the 200 Hz body and the 4 kHz bell are in the
// target, a recording notch and a generic sub bell with its HPF.
const char* kGood = R"({"low_boost_max_db": 9, "hpf_hz": 25, "cut": [{"lo_hz": 20, "hi_hz": 30}],
  "taste": [{"kind": "notch", "hz": 800, "gain_db": -2.2, "q": 6, "origin": "recording", "lane": "taste_1"},
            {"kind": "bell", "hz": 64, "gain_db": 3, "q": 1.4, "origin": "generic"},
            {"kind": "low_shelf", "hz": 55, "gain_db": 4, "q": 0.7, "origin": "generic"}]})";

bool parse(const std::string& text, m::ModernTonal& t, std::string& err) {
    json::Value v;
    json::Error e;
    if (!json::parse(text, v, e)) {
        err = "json";
        return false;
    }
    return m::parse_modern_block(v, t, err);
}

m::ModernTonal good() {
    m::ModernTonal t;
    std::string err;
    parse(kGood, t, err);
    t.target = {{200.0, 6.0}, {4000.0, 4.0}, {25.0, -6.0}};
    return t;
}

bool fails_with(const m::ModernTonal& t, const char* rule) {
    std::string err;
    if (m::validate(t, err)) return false;
    std::fprintf(stderr, "  refused as expected: %s\n", err.c_str());
    return err.find(rule) != std::string::npos;
}

bool parse_fails_with(const std::string& text, const char* key) {
    m::ModernTonal t;
    std::string err;
    if (parse(text, t, err)) return false;
    return err.find(key) != std::string::npos;
}

int test_good_block() {
    m::ModernTonal t;
    std::string err;
    CHECK(parse(kGood, t, err));
    CHECK(t.taste.size() == 3 && t.taste[0].origin == m::TasteOrigin::Recording && t.taste[0].lane == "taste_1");
    CHECK(t.taste[2].kind == m::BandKind::LowShelf && t.cut.size() == 1);
    CHECK(m::validate(good(), err));
    return 0;
}

int test_rules() {
    m::ModernTonal t = good();
    t.target.push_back({25.0, 1.0});  // a gain in the 20-30 Hz cut band
    CHECK(fails_with(t, "cut band"));
    t = good();
    t.taste.push_back({m::BandKind::Bell, 3000.0, 2.0, 1.0, m::TasteOrigin::Generic, ""});
    t.cut.push_back({2500.0, 3500.0});
    CHECK(fails_with(t, "cut band"));
    t = good();
    t.hpf_hz = 0.0;  // the sub boosts lose their HPF
    CHECK(fails_with(t, "HPF"));
    t = good();
    t.hpf_hz = 30.0;  // above half of 55 Hz
    CHECK(fails_with(t, "HPF"));
    t = good();
    t.low_boost_max_db = 3.0;  // the 55 Hz shelf alone is +4 dB
    CHECK(fails_with(t, "low_boost_max_db"));
    t = good();
    t.low_boost_max_db = -1.0;
    CHECK(fails_with(t, "low_boost_max_db"));
    t = good();
    while (t.taste.size() <= m::kMaxTaste) t.taste.push_back(t.taste[0]);
    CHECK(fails_with(t, "more than 12"));
    t = good();
    t.taste[1].q = 0.0;
    CHECK(fails_with(t, "q"));
    t = good();
    t.cut[0] = {40.0, 30.0};
    CHECK(fails_with(t, "lo_hz < hi_hz"));
    // Cuts under 60 Hz need no HPF: only boosts are guarded.
    t = good();
    t.taste[1].gain_db = -3.0;
    t.taste[2].gain_db = -4.0;
    t.hpf_hz = 0.0;
    std::string err;
    CHECK(m::validate(t, err));
    return 0;
}

int test_reader_names_the_key() {
    CHECK(parse_fails_with(R"({"low_boost_max_db": 1, "hpf_hz": 0, "cut": [], "taste": [], "x": 1})", "unknown key"));
    CHECK(parse_fails_with(R"({"hpf_hz": 0, "cut": [], "taste": []})", "low_boost_max_db"));
    CHECK(parse_fails_with(R"({"low_boost_max_db": 1, "hpf_hz": 0, "cut": [],
        "taste": [{"kind": "bell", "hz": 1, "gain_db": 1, "q": 1, "origin": "song"}]})", "origin"));
    CHECK(parse_fails_with(R"({"low_boost_max_db": 1, "hpf_hz": 0, "cut": [],
        "taste": [{"kind": "comb", "hz": 1, "gain_db": 1, "q": 1, "origin": "generic"}]})", "kind"));
    CHECK(parse_fails_with(R"({"low_boost_max_db": 1, "hpf_hz": 0, "cut": [{"lo_hz": 1}], "taste": []})", "hi_hz"));
    return 0;
}

// Schema-1 data stays valid: the seed has no `modern` block and parses.
int test_schema1_stays_valid() {
    for (auto v : {sonora::finisher::Variant::Track, sonora::finisher::Variant::Master})
        CHECK(!m::seed_profiles(v).empty());
    return 0;
}

int test_fake_factory() {
    finisher_test::FakePathFactory f({"org.sonora.compressor", "org.sonora.saturator"});
    CHECK(f.knows("org.sonora.compressor") && !f.knows("org.sonora.unknown"));
    CHECK(f.create("org.sonora.unknown") == nullptr);
    auto p = f.create("org.sonora.saturator");
    CHECK(p != nullptr && p->prepare(48000.0, 64, 2) && p->latency() == 0);
    float a[4] = {1, 2, 3, 4}, b[4] = {};
    const float* in[1] = {a};
    float* out[1] = {b};
    p->process({in, out, nullptr, 1, 0, 4}, nullptr, 0, {});
    CHECK(b[3] == 4.0f && f.built.size() == 1 && f.built[0] == "org.sonora.saturator");
    return 0;
}

}  // namespace

int main() {
    int failed = test_good_block() + test_rules() + test_reader_names_the_key() + test_schema1_stays_valid() +
                 test_fake_factory();
    if (failed == 0) std::printf("test_native_finisher_profile_schema2: pass\n");
    return failed == 0 ? 0 : 1;
}
