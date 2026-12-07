// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tips engine, without audio: snapshots in, prioritised text out.
//   1. the compiled-in rules are data/tips.json and parse; every rule has
//      both languages;
//   2. a mix on target gives no tips;
//   3. a master problem is pinned on the track that shows it ("the bass
//      dominates 60-150 Hz: reduce about 2 dB"), in Portuguese and English,
//      and falls back to a mix-level tip when no track explains it;
//   4. a track's own problems ("the guitar is muffled above 4 kHz");
//   5. width, balance, peaks and "at its limit";
//   6. tips are ordered by severity, capped, and not said twice;
//   7. a mono instance gets no stereo tips; a broken rule file is refused;
//   8. a snapshot is made from published telemetry;
//   9. `reduction` is the compressor's gain reduction alone (ADR-0356
//      decision 4), so each rule on it is set at 60 % of the deepest
//      reduction a profile of its scope can ask for: reachable.
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "sonora/analyze/finisher_tips.h"
#include "sonora/finisher/profile.h"
#include "sonora/tonaltrim/bands.h"

using namespace sonora::analyze::finisher_tips;

#define CHECK(cond)                                                               \
    do {                                                                          \
        if (!(cond)) {                                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                             \
        }                                                                         \
    } while (0)

namespace {

bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

void set_band(BandArray& curve, double lo, double hi, double db) {
    const BandArray hz = sonora::tonaltrim::band_centres();
    for (std::uint32_t b = 0; b < kBands; ++b)
        if (hz[b] >= lo && hz[b] <= hi) curve[b] = db;
}

Snapshot master_snapshot() {
    Snapshot s;
    s.profile = "balanced";
    s.width_db = -11.0;
    return s;
}

Snapshot track_snapshot(const char* name, const char* profile) {
    Snapshot s;
    s.name = name;
    s.profile = profile;
    s.master = false;
    s.width_db = -20.0;
    return s;
}

const Tip* find(const std::vector<Tip>& tips, const char* rule) {
    for (const Tip& t : tips)
        if (t.rule == rule) return &t;
    return nullptr;
}

void print(const char* what, const std::vector<Tip>& tips) {
    std::printf("%s:\n", what);
    for (const Tip& t : tips) std::printf("  [%.2f] %s\n", t.severity, t.text.c_str());
}

int test_rules_data() {
    std::ifstream f(std::string(FINISHER_TIPS_JSON), std::ios::binary);
    std::ostringstream disk;
    disk << f.rdbuf();
    CHECK(!disk.str().empty() && disk.str() == std::string(embedded_tip_rules_json()));
    const TipRules& rules = factory_tip_rules();
    CHECK(rules.rules.size() >= 20);
    CHECK(rules.max_tips == 6);
    for (const TipRule& r : rules.rules) {
        CHECK(!r.id.empty() && !r.text.en.empty() && !r.text.pt.empty());
        if (r.metric == Metric::BandExcess) CHECK(r.lo_hz > 0.0 && r.hi_hz > r.lo_hz);
        if (r.scope == Scope::Master && r.metric == Metric::BandExcess)
            CHECK(!r.text_master.en.empty() && !r.text_master.pt.empty());
    }
    return 0;
}

int test_clean_mix() {
    const TipRules& rules = factory_tip_rules();
    const std::vector<Snapshot> tracks = {track_snapshot("Baixo 1", "bass"), track_snapshot("Guitarra", "guitar_electric")};
    CHECK(make_tips(master_snapshot(), tracks, rules, Lang::Pt).empty());
    CHECK(make_tips(master_snapshot(), {}, rules, Lang::En).empty());
    return 0;
}

int test_blame() {
    const TipRules& rules = factory_tip_rules();
    Snapshot master = master_snapshot();
    set_band(master.excess_db, 60.0, 150.0, 2.7);
    Snapshot bass = track_snapshot("Baixo 1", "bass");
    set_band(bass.excess_db, 60.0, 150.0, 3.0);
    Snapshot guitar = track_snapshot("Guitarra", "guitar_electric");

    auto tips = make_tips(master, {guitar, bass}, rules, Lang::Pt);
    print("low end in excess, with a bass track that shows it (pt)", tips);
    const Tip* t = find(tips, "low_excess");
    CHECK(t != nullptr && t->target == "Baixo 1");
    CHECK(has(t->text, "Baixo 1 domina 60") && has(t->text, "150 Hz") && has(t->text, "reduza cerca de 2 dB"));
    CHECK(t->amount_db == 2.0);
    // Said once: the bass track's own "bass_heavy" rule would repeat it.
    CHECK(find(tips, "bass_heavy") == nullptr);
    CHECK(tips.front().rule == "low_excess");

    tips = make_tips(master, {guitar, bass}, rules, Lang::En);
    t = find(tips, "low_excess");
    CHECK(t != nullptr && has(t->text, "Baixo 1 dominates 60-150 Hz: reduce it about 2 dB"));

    // No track explains it: a tip about the mix, naming nobody.
    tips = make_tips(master, {guitar}, rules, Lang::Pt);
    print("the same with no track that explains it (pt)", tips);
    t = find(tips, "low_excess");
    CHECK(t != nullptr && t->target.empty() && has(t->text, "O grave (60") && has(t->text, "pesado demais"));
    tips = make_tips(master, {}, rules, Lang::En);
    t = find(tips, "low_excess");
    CHECK(t != nullptr && has(t->text, "The low end (60-150 Hz) is too heavy"));

    // A bass that is thin there is not the cause of an excess.
    Snapshot thin = bass;
    set_band(thin.excess_db, 60.0, 150.0, -3.0);
    tips = make_tips(master, {thin}, rules, Lang::Pt);
    t = find(tips, "low_excess");
    CHECK(t != nullptr && t->target.empty());

    // A track the rule does not suspect needs a stronger case (>= 1 dB).
    Snapshot vocal = track_snapshot("Voz", "vocal");
    set_band(vocal.excess_db, 60.0, 150.0, 0.8);
    CHECK(find(make_tips(master, {vocal}, rules, Lang::Pt), "low_excess")->target.empty());
    set_band(vocal.excess_db, 60.0, 150.0, 1.5);
    CHECK(find(make_tips(master, {vocal}, rules, Lang::Pt), "low_excess")->target == "Voz");
    return 0;
}

int test_track_tips() {
    const TipRules& rules = factory_tip_rules();
    Snapshot guitar = track_snapshot("Guitarra", "guitar_electric");
    set_band(guitar.excess_db, 4000.0, 12000.0, -2.7);
    auto tips = make_track_tips({guitar}, rules, Lang::Pt);
    print("a muffled guitar (pt)", tips);
    const Tip* t = find(tips, "track_muffled");
    CHECK(t != nullptr && t->target == "Guitarra");
    CHECK(has(t->text, "Guitarra está abafado acima de 4 kHz: abra cerca de 2 dB"));
    tips = make_track_tips({guitar}, rules, Lang::En);
    CHECK(has(find(tips, "track_muffled")->text, "Guitarra is muffled above 4 kHz: open it about 2 dB"));

    // The bass profile has no top end to open: the rule is not for it.
    Snapshot bass = track_snapshot("Baixo", "bass");
    set_band(bass.excess_db, 4000.0, 12000.0, -6.0);
    CHECK(find(make_track_tips({bass}, rules, Lang::Pt), "track_muffled") == nullptr);

    // Through the master: its "muffled" rule names the guitar, once.
    Snapshot master = master_snapshot();
    set_band(master.excess_db, 4000.0, 16000.0, -3.4);
    tips = make_tips(master, {guitar}, rules, Lang::Pt);
    print("a muffled mix whose guitar is muffled (pt)", tips);
    CHECK(find(tips, "muffled") != nullptr && find(tips, "muffled")->target == "Guitarra");
    CHECK(has(find(tips, "muffled")->text, "abra cerca de 2,5 dB"));  // decimal comma
    CHECK(find(tips, "track_muffled") == nullptr);

    Snapshot uneven = track_snapshot("Voz", "vocal");
    uneven.reduction_db = 5.2;
    tips = make_track_tips({uneven}, rules, Lang::Pt);
    CHECK(find(tips, "track_uneven") != nullptr && has(find(tips, "track_uneven")->text, "segura 5,2 dB"));
    return 0;
}

// The compressor alone never exceeds a profile's max_gr_db (6 dB at most), so
// a threshold taken from the old sum of compressor and ceiling (3 and 4 dB)
// left `peaky` and `track_uneven` out of reach of most profiles.
int test_reduction_reachable() {
    const TipRules& rules = factory_tip_rules();
    int checked = 0;
    for (const TipRule& r : rules.rules) {
        if (r.metric != Metric::Reduction) continue;
        const auto variant = r.scope == Scope::Master ? sonora::finisher::Variant::Master : sonora::finisher::Variant::Track;
        double deepest = 0.0;
        for (const auto& p : sonora::finisher::factory_profiles(variant)) deepest = std::fmax(deepest, p.rt.dynamics.max_gr_db);
        std::printf("rule %s: threshold %.2f dB, deepest profile reduction %.1f dB\n", r.id.c_str(), r.threshold, deepest);
        CHECK(r.threshold > 0.0 && r.threshold <= 0.6 * deepest + 1e-9);
        ++checked;
    }
    CHECK(checked == 2);  // peaky, track_uneven

    // A compressor-only reduction that the old thresholds ignored now speaks.
    Snapshot m = master_snapshot();
    m.reduction_db = 2.6;
    CHECK(find(make_tips(m, {}, rules, Lang::En), "peaky") != nullptr);
    m.reduction_db = 2.2;
    CHECK(find(make_tips(m, {}, rules, Lang::En), "peaky") == nullptr);
    Snapshot t = track_snapshot("Voz", "vocal");
    t.reduction_db = 3.8;
    CHECK(find(make_track_tips({t}, rules, Lang::En), "track_uneven") != nullptr);
    return 0;
}

int test_scalars() {
    const TipRules& rules = factory_tip_rules();
    Snapshot m = master_snapshot();
    m.width_db = -22.0;
    m.balance_db = 1.8;
    m.reduction_db = 4.0;
    m.sat_percent = 50.0;
    auto tips = make_tips(m, {}, rules, Lang::Pt);
    print("narrow, leaning, peaky, at the limit (pt)", tips);
    CHECK(find(tips, "narrow") != nullptr && has(find(tips, "narrow")->text, "estreita") &&
          has(find(tips, "narrow")->text, "abra o lateral"));
    CHECK(find(tips, "leans_left") != nullptr && has(find(tips, "leans_left")->text, "esquerda em 1,8 dB"));
    CHECK(find(tips, "leans_right") == nullptr);
    CHECK(find(tips, "peaky") != nullptr && find(tips, "at_limit") != nullptr);
    for (std::size_t i = 1; i < tips.size(); ++i) CHECK(tips[i - 1].severity >= tips[i].severity);

    m.balance_db = -1.8;
    m.width_db = -1.0;
    tips = make_tips(m, {}, rules, Lang::En);
    CHECK(find(tips, "leans_right") != nullptr && find(tips, "too_wide") != nullptr);

    // A mono instance: balance and width mean nothing.
    m.stereo = false;
    tips = make_tips(m, {}, rules, Lang::En);
    CHECK(find(tips, "leans_right") == nullptr && find(tips, "too_wide") == nullptr);
    return 0;
}

int test_cap_and_order() {
    const TipRules& rules = factory_tip_rules();
    Snapshot m = master_snapshot();
    set_band(m.excess_db, 30.0, 60.0, 5.0);
    set_band(m.excess_db, 60.0, 150.0, 6.0);
    set_band(m.excess_db, 180.0, 450.0, 4.0);
    set_band(m.excess_db, 2000.0, 5000.0, 3.0);
    set_band(m.excess_db, 6000.0, 16000.0, 5.0);
    m.width_db = -30.0;
    m.balance_db = 4.0;
    m.reduction_db = 5.0;
    m.sat_percent = 80.0;
    const auto tips = make_tips(m, {}, rules, Lang::En);
    CHECK(tips.size() == rules.max_tips);
    for (std::size_t i = 1; i < tips.size(); ++i) CHECK(tips[i - 1].severity >= tips[i].severity);
    for (const Tip& t : tips) {
        CHECK(!t.text.empty() && !has(t.text, "{") && !has(t.text, "}"));
        CHECK(t.amount_db <= rules.max_amount_db);
    }
    return 0;
}

int test_refusals() {
    TipRules rules;
    std::string error;
    const std::string good = std::string(embedded_tip_rules_json());
    CHECK(parse_tip_rules(good, rules, error));
    const std::pair<const char*, const char*> bad[] = {
        {"\"schema\": 1", "\"schema\": 3"},
        {"\"metric\": \"band_excess\"", "\"metric\": \"loudness\""},
        {"\"op\": \"above\"", "\"op\": \"over\""},
        {"\"max_tips\": 6", "\"max_tips\": 0"},
        {"\"weight\": 1.1,", ""},
        {"\"id\": \"low_excess\"", "\"id\": \"sub_excess\""},
        {"\"band_hz\": [30, 60]", "\"band_hz\": [60, 30]"},
        {"\"id\": \"narrow\",", "\"id\": \"narrow\", \"band_hz\": [30, 60],"},
    };
    for (const auto& b : bad) {
        std::string text = good;
        const auto at = text.find(b.first);
        CHECK(at != std::string::npos);
        text.replace(at, std::string(b.first).size(), b.second);
        TipRules out;
        error.clear();
        CHECK(!parse_tip_rules(text, out, error));
        CHECK(!error.empty() && out.rules.empty());
    }
    return 0;
}

int test_snapshot_from_telemetry() {
    float applied[kBands], excess[kBands];
    for (std::uint32_t b = 0; b < kBands; ++b) {
        applied[b] = 0.25f * static_cast<float>(b);
        excess[b] = -0.5f * static_cast<float>(b);
    }
    SnapshotInput in;
    in.name = "Bateria";
    in.master = false;
    in.profile_index = 4;  // Drums, by the track data file's order
    in.applied = applied;
    in.excess = excess;
    in.balance_db = -0.75;
    in.width_db = -9.0;
    in.open_db = -4.0;
    in.reduction_db = 1.5;
    in.sat_percent = 12.5;
    Snapshot s;
    CHECK(make_snapshot(in, s));
    CHECK(s.name == "Bateria" && s.profile == "drums" && !s.master && s.stereo);
    CHECK(s.reduction_db == 1.5 && s.balance_db == -0.75 && s.width_db == -9.0 && s.open_db == -4.0 &&
          s.sat_percent == 12.5);
    CHECK(s.applied_db[4] == 1.0 && s.excess_db[4] == -2.0);
    CHECK(band_mean(s.excess_db, 1.0, 30000.0) == -0.5 * 11.5);
    // The master has no name; an unknown profile index is an empty id; a
    // missing curve is refused; a NaN meter reads 0.
    in.master = true;
    in.profile_index = 0;
    in.open_db = std::nan("");
    CHECK(make_snapshot(in, s) && s.name.empty() && s.profile == "balanced" && s.open_db == 0.0);
    CHECK(profile_id(true, 99).empty() && profile_id(false, 3) == "bass");
    in.excess = nullptr;
    CHECK(!make_snapshot(in, s));
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    r = r != 0 ? r : test_rules_data();
    r = r != 0 ? r : test_clean_mix();
    r = r != 0 ? r : test_blame();
    r = r != 0 ? r : test_track_tips();
    r = r != 0 ? r : test_reduction_reachable();
    r = r != 0 ? r : test_scalars();
    r = r != 0 ? r : test_cap_and_order();
    r = r != 0 ? r : test_refusals();
    r = r != 0 ? r : test_snapshot_from_telemetry();
    if (r == 0) std::printf("test_analyze_finisher_tips: pass\n");
    return r;
}
