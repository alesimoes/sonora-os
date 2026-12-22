// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora-analyze finisher-learn`'s library (plan finisher.role_rack, L1) on
// synthetic stems built here (seeded pink noise through known filters; no
// recorded audio):
//   1. a stem equal to the profile's target gives zeros and at_target;
//   2. a known tone error gives a bias of its sign, within the 6 dB limit,
//      and an absurd error is clamped to exactly +-6;
//   3. the sub boost needs hpf <= 17.3 Hz and stays within low_boost_max_db;
//   4. an empty band is never boosted (cut_here);
//   5. learning twice from the same stems is the same bytes, and the output
//      schema is closed and stable, `before` passed through untouched;
//   6. Classic, Master, generic and unknown roles, an unreadable stem and a
//      bad section are refused by name, as are malformed manifests;
//   7. write_new_file never overwrites.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <map>

#include "measure_synth.h"
#include "sonora/analyze/finisher_learn_tool.h"
#include "sonora/analyze/measure/spectral_measurer.h"
#include "sonora/finisher/modern/seed.h"
#include "sonora/json/json.h"

namespace a = sonora::analyze;
namespace mod = sonora::finisher::modern;
using mt::check;

namespace {

constexpr int kRate = 48000;

class MemoryStems final : public a::StemLoader {
public:
    std::map<std::string, std::vector<float>> files;
    bool load(const std::string& path, a::StemAudio& out, std::string& error) override {
        const auto it = files.find(path);
        if (it == files.end()) return error = "no such stem", false;
        out.samples = it->second;
        out.channels = 1;
        out.sample_rate = kRate;
        return true;
    }
};

std::vector<float> base_pink() { return mt::pink(mt::noise_seconds(), kRate, 7, 0.1); }

std::vector<float> one_pole_low(std::vector<float> x, double hz, int passes) {
    const double k = std::exp(-2.0 * M_PI * hz / kRate);
    for (int p = 0; p < passes; ++p) {
        double y = 0.0;
        for (float& v : x) v = static_cast<float>(y = (1.0 - k) * v + k * y);
    }
    return x;
}

std::vector<float> hp(std::vector<float> x, double hz) {
    return mt::through(mt::through(std::move(x), mt::Biquad::highpass(kRate, hz, 0.7)),
                       mt::Biquad::highpass(kRate, hz, 0.7));
}

// A role whose target is the base stem's own measured shape: the pink stem is
// "at target" by construction, every other stem differs by what was done to it.
mod::SeedProfile role_of_pink(double hpf_hz, double low_boost_max_db) {
    const std::vector<float> x = base_pink();
    a::measure::SpectralMeasurer m;
    a::measure::MeasureReport r;
    std::string error;
    check(m.measure(mt::request(x, 1, kRate, "t"), r, error), "target measures " + error);
    mod::SeedProfile p;
    p.role = true;
    p.profile.id = "role_test";
    p.tonal.hpf_hz = hpf_hz;
    p.tonal.low_boost_max_db = low_boost_max_db;
    for (const auto& b : r.bands) p.tonal.target.push_back({b.center_hz, b.level_db});
    return p;
}

a::LearnManifestEntry entry(const std::string& id, const std::string& stem) {
    a::LearnManifestEntry e;
    e.insert_id = id;
    e.role = "test";
    e.engine = "modern";
    e.variant = "track";
    e.stem = stem;
    e.before = {0.5f, -1.0f, 0.0f, 2.0f, 0.0f, -0.5f};
    return e;
}

bool run(const std::vector<a::LearnManifestEntry>& m, const std::vector<mod::SeedProfile>& roles,
         MemoryStems& stems, std::string& json, std::string& error, const a::LearnToolOptions& o = {}) {
    return a::run_finisher_learn(m, roles, stems, o, json, error);
}

// learn_* of one insert from the output text.
std::array<double, 6> learned(const std::string& text, const std::string& id) {
    sonora::json::Value doc;
    sonora::json::Error err;
    std::array<double, 6> v{};
    check(sonora::json::parse(text, doc, err), "output parses");
    const auto* ins = doc.find("inserts");
    const auto* one = ins ? ins->find(id) : nullptr;
    const auto* l = one ? one->find("learn") : nullptr;
    check(l != nullptr, "insert " + id + " has learn");
    if (!l) return v;
    for (std::size_t i = 0; i < 6; ++i) l->find(a::kLearnParamIds[i])->to_double(v[i]);
    return v;
}

std::array<double, 6> learn_stem(const std::vector<float>& stem, const mod::SeedProfile& role,
                                 const std::string& what) {
    MemoryStems stems;
    stems.files["s"] = stem;
    std::string json, error;
    const bool ok = run({entry("i", "s")}, {role}, stems, json, error);
    check(ok, what + ": learns (" + error + ")");
    return ok ? learned(json, "i") : std::array<double, 6>{};
}

void test_at_target_and_bias() {
    const mod::SeedProfile role = role_of_pink(15.0, 4.0);
    const auto at = learn_stem(base_pink(), role, "at target");
    for (double v : at) check(v == 0.0, "at target: every learn_* is zero");

    const auto cut8 = learn_stem(mt::through(base_pink(), mt::Biquad::peaking(kRate, 900, 0.7, -8)), role, "mid cut 8");
    check(cut8[3] >= 3.0 && cut8[3] <= 6.0, "mid cut: boost of the mid band, <= 6 dB");
    check(cut8[0] == 0.0 && cut8[5] == 0.0, "mid cut: sub and air untouched");

    const auto cut4 = learn_stem(mt::through(base_pink(), mt::Biquad::peaking(kRate, 900, 0.7, -4)), role, "mid cut 4");
    check(cut4[3] > 0.0 && cut4[3] < cut8[3], "a smaller error asks for a smaller move");

    const auto big = learn_stem(mt::through(base_pink(), mt::Biquad::peaking(kRate, 900, 0.7, -24)), role, "mid cut 24");
    check(big[3] == 6.0, "an absurd error is clamped to exactly +6");
    const auto up = learn_stem(mt::through(base_pink(), mt::Biquad::peaking(kRate, 900, 0.7, 24)), role, "mid boost 24");
    // The goal share of the mid band bounds how far it can be too loud (about -5.5 dB).
    check(up[3] <= -4.5 && up[3] >= -6.0, "an absurd excess asks for a cut, never beyond -6");
    for (double v : up) check(std::fabs(v) <= 6.0, "no value beyond 6 dB");
}

void test_sub_rule() {
    const std::vector<float> thin = hp(base_pink(), 60.0);
    const auto allowed = learn_stem(thin, role_of_pink(15.0, 4.0), "sub allowed");
    check(allowed[0] == 4.0, "sub boost: hpf 15 Hz, capped by low_boost_max_db");
    const auto high_hpf = learn_stem(thin, role_of_pink(20.0, 4.0), "sub hpf 20");
    check(high_hpf[0] == 0.0, "sub boost refused: hpf above 17.3 Hz");
    const auto no_budget = learn_stem(thin, role_of_pink(15.0, 0.0), "sub no budget");
    check(no_budget[0] == 0.0, "sub boost refused: no low_boost_max_db");
}

void test_cut_here_never_boosts() {
    const auto r = learn_stem(one_pole_low(base_pink(), 1000.0, 6), role_of_pink(15.0, 4.0), "empty air");
    check(r[5] == 0.0, "an empty band is never boosted");
}

void test_idempotent_and_schema() {
    const mod::SeedProfile role = role_of_pink(15.0, 4.0);
    const std::vector<float> stem = mt::through(base_pink(), mt::Biquad::peaking(kRate, 900, 0.7, -8));
    MemoryStems stems;
    stems.files["a"] = stem;
    stems.files["b"] = base_pink();
    const std::vector<a::LearnManifestEntry> m = {entry("first", "a"), entry("second", "b")};
    std::string one, two, error;
    check(run(m, {role}, stems, one, error), "first run " + error);
    check(run(m, {role}, stems, two, error), "second run " + error);
    check(!one.empty() && one == two, "learn twice from the same stems is the same bytes");

    sonora::json::Value doc;
    sonora::json::Error err;
    check(sonora::json::parse(one, doc, err), "output is JSON");
    check(doc.members().size() == 3 && doc.find("schema") && doc.find("schema")->text() == a::kLearnOutputSchema &&
              doc.find("version") && doc.find("inserts"),
          "top level: schema, version, inserts");
    const auto& ins = doc.find("inserts")->members();
    check(ins.size() == 2 && ins[0].first == "first" && ins[1].first == "second", "inserts keep manifest order");
    const char* keys[] = {"role", "at_target", "learn", "before", "moves", "taste"};
    for (const auto& i : ins) {
        check(i.second.members().size() == 6, "insert has exactly six keys");
        for (std::size_t k = 0; k < 6; ++k)
            check(i.second.members()[k].first == keys[k], std::string("insert key order: ") + keys[k]);
        const auto& l = i.second.find("learn")->members();
        check(l.size() == 6, "six learn values");
        for (std::size_t k = 0; k < 6; ++k) check(l[k].first == a::kLearnParamIds[k], "learn key order");
    }
    double v = 0.0;
    ins[0].second.find("before")->find("learn_mid")->to_double(v);
    check(v == 2.0, "before values pass through unchanged");
    check(ins[1].second.find("at_target")->as_bool(), "the at-target stem says so");
    check(!ins[0].second.find("at_target")->as_bool(), "the off-target stem says so");
}

void test_real_profiles_run() {
    const auto& roles = mod::seed_entries(sonora::finisher::Variant::Track);
    check(!roles.empty(), "built-in profiles present");
    MemoryStems stems;
    stems.files["s"] = base_pink();
    a::LearnManifestEntry e = entry("g", "s");
    e.role = "guitar_base";
    std::string one, two, error;
    check(run({e}, roles, stems, one, error), "a real role profile learns " + error);
    check(run({e}, roles, stems, two, error) && one == two, "deterministic on the built-in profile");
    e.role = "vocal";   // a generic profile: no role knowledge
    check(!run({e}, roles, stems, one, error) && error.find("'g'") != std::string::npos, "generic profile refused by insert");
}

void test_refusals() {
    const mod::SeedProfile role = role_of_pink(15.0, 4.0);
    MemoryStems stems;
    stems.files["s"] = base_pink();
    std::string json, error;
    a::LearnManifestEntry e = entry("c1", "s");
    e.engine = "classic";
    check(!run({e}, {role}, stems, json, error) && error.find("c1") != std::string::npos &&
              error.find("classic") != std::string::npos, "Classic refused by name");
    e = entry("m1", "s");
    e.variant = "master";
    check(!run({e}, {role}, stems, json, error) && error.find("m1") != std::string::npos, "Master refused by name");
    e = entry("n1", "s");
    e.role = "nonexistent";
    check(!run({e}, {role}, stems, json, error) && error.find("n1") != std::string::npos, "unknown role refused");
    e = entry("x1", "missing.wav");
    check(!run({e}, {role}, stems, json, error) && error.find("x1") != std::string::npos &&
              error.find("missing.wav") != std::string::npos, "unreadable stem refused by name");
    check(json.empty(), "no output on a refusal");
    // One refused entry refuses the run: no partial answer.
    e = entry("ok", "s");
    a::LearnManifestEntry bad = entry("bad", "s");
    bad.engine = "classic";
    json.clear();
    check(!run({e, bad}, {role}, stems, json, error) && json.empty(), "a mixed manifest is refused whole");
    a::LearnToolOptions inverted;
    inverted.has_section = true;
    inverted.start_s = 5.0;
    inverted.end_s = 2.0;
    check(!run({e}, {role}, stems, json, error, inverted), "an inverted section is refused");
    check(!run({}, {role}, stems, json, error), "an empty manifest is refused");
}

void test_signal_edge_cases() {
    const mod::SeedProfile role = role_of_pink(15.0, 4.0);
    MemoryStems stems;
    std::string json, error;
    stems.files["silent"] = std::vector<float>(static_cast<std::size_t>(kRate) * 4, 0.0f);
    check(!run({entry("quiet", "silent")}, {role}, stems, json, error) && error.find("quiet") != std::string::npos &&
              error.find("silent") != std::string::npos && json.empty(), "a silent stem is refused by insert");
    // Which layer refuses: the measurer accepts digital silence (it reports
    // -200 LUFS), so the refusal above can only come from the profiler's guard.
    {
        a::measure::SpectralMeasurer m;
        a::measure::MeasureReport r;
        std::string why;
        check(m.measure(mt::request(stems.files["silent"], 1, kRate, "z"), r, why) &&
                  r.loudness.integrated_lufs <= -150.0, "the measurer itself accepts silence (our guard refuses it)");
    }
    // Silent only inside the analysed window: the loud part is outside it.
    std::vector<float> half = base_pink();
    std::fill(half.begin() + static_cast<long>(half.size() / 2), half.end(), 0.0f);
    stems.files["half"] = half;
    a::LearnToolOptions tail;
    tail.has_section = true;
    tail.start_s = mt::noise_seconds() * 0.6;
    tail.end_s = mt::noise_seconds() * 0.95;
    check(!run({entry("tail", "half")}, {role}, stems, json, error, tail) && error.find("silent") != std::string::npos,
          "a stem silent inside the window is refused");
    check(run({entry("head", "half")}, {role}, stems, json, error), "the same stem over its loud part learns " + error);
    std::vector<float> nan = base_pink();
    nan[1000] = std::nanf("");
    stems.files["nan"] = nan;
    check(!run({entry("bad", "nan")}, {role}, stems, json, error) && error.find("bad") != std::string::npos,
          "a NaN sample is refused (by the measurer's finite check)");
    stems.files["short"] = std::vector<float>(1000, 0.1f);
    check(!run({entry("brief", "short")}, {role}, stems, json, error) && error.find("brief") != std::string::npos,
          "a stem shorter than the measurable window is refused");
    // Another sample rate is measured on the same Hz grids, so it is handled
    // (the loader in this test always says 48 kHz, so use a rate-aware one).
    struct Rate44 final : a::StemLoader {
        std::vector<float> x = mt::pink(mt::noise_seconds(), 44100, 7, 0.1);
        bool load(const std::string&, a::StemAudio& o, std::string&) override {
            o.samples = x;
            o.channels = 1;
            o.sample_rate = 44100;
            return true;
        }
    } r44;
    check(a::run_finisher_learn({entry("r", "x")}, {role}, r44, {}, json, error), "44.1 kHz stem learns " + error);
    const auto v = learned(json, "r");
    check(v[3] == 0.0, "44.1 kHz pink: mid on target");
    for (double d : v) check(std::fabs(d) <= 6.0, "44.1 kHz: within the limit");
    // The bands are Hz: a 1 kHz tone lands in the same grid band at 44.1 and 48 kHz.
    for (int rate : {44100, 48000}) {
        const std::vector<float> tone = mt::sine(2.0, rate, 1000.0, 0.1);
        a::measure::SpectralMeasurer m;
        a::measure::MeasureReport r;
        std::string why;
        check(m.measure(mt::request(tone, 1, rate, "t"), r, why), "tone measures " + why);
        const double c = r.bands[mt::strongest_band(r)].center_hz;
        check(std::fabs(std::log2(c / 1000.0)) < 1.0 / 12.0, "1 kHz tone sits in the 1 kHz band at " + std::to_string(rate));
    }
    // Stereo (identical channels) reads like the mono it came from.
    struct Stereo final : a::StemLoader {
        std::vector<float> m = base_pink();
        bool load(const std::string&, a::StemAudio& o, std::string&) override {
            o.samples = mt::interleave(m, m);
            o.channels = 2;
            o.sample_rate = kRate;
            return true;
        }
    } st;
    check(a::run_finisher_learn({entry("s", "x")}, {role}, st, {}, json, error), "stereo stem learns " + error);
    for (double d : learned(json, "s")) check(d == 0.0, "stereo at target: zeros");
}

void test_stems_root() {
    const mod::SeedProfile role = role_of_pink(15.0, 4.0);
    MemoryStems stems;
    stems.files["root/ok.wav"] = base_pink();
    a::LearnToolOptions o;
    o.stems_root = "root";
    std::string json, error;
    check(run({entry("i", "ok.wav")}, {role}, stems, json, error, o), "a stem under the root reads " + error);
    // A symlink inside the root that points outside it.
    const auto dir = std::filesystem::temp_directory_path() / "sonora_learn_root_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "root");
    std::filesystem::create_directories(dir / "outside");
    std::error_code ec;
    std::filesystem::create_directory_symlink(dir / "outside", dir / "root" / "link", ec);
    if (!ec) {
        a::LearnToolOptions lo;
        lo.stems_root = (dir / "root").string();
        stems.files[(dir / "root" / "link" / "x.wav").string()] = base_pink();
        check(!run({entry("l", "link/x.wav")}, {role}, stems, json, error, lo) &&
                  error.find("stems root") != std::string::npos, "a symlink out of the root is refused");
        stems.files[(dir / "root" / "plain.wav").string()] = base_pink();
        check(run({entry("p", "plain.wav")}, {role}, stems, json, error, lo), "a plain file under a real root reads " + error);
    }
    std::filesystem::remove_all(dir);
    for (const char* bad : {"../x.wav", "sub/../../x.wav", "/etc/passwd", "..\\x.wav"}) {
        stems.files[bad] = base_pink();
        json.clear();
        check(!run({entry("e", bad)}, {role}, stems, json, error, o) && error.find("stems root") != std::string::npos &&
                  json.empty(), std::string("refused outside the root: ") + bad);
    }
}

std::string manifest_text(const std::string& inserts, const std::string& schema = "sonora.finisher_learn_manifest",
                          const std::string& version = "1") {
    return "{\"schema\":\"" + schema + "\",\"version\":" + version + ",\"inserts\":" + inserts + "}";
}

const char* kBefore = "{\"learn_sub\":0,\"learn_bass\":0,\"learn_lowmid\":0,\"learn_mid\":0,\"learn_pres\":0,\"learn_air\":0}";

std::string one_insert(const std::string& extra_key = "", const std::string& before = kBefore) {
    return std::string("[{\"insert_id\":\"i\",\"role\":\"bass\",\"engine\":\"modern\",\"variant\":\"track\",") +
           "\"stem\":\"s.wav\",\"before\":" + before + extra_key + "}]";
}

void test_manifest() {
    std::vector<a::LearnManifestEntry> out;
    std::string error;
    check(a::parse_learn_manifest(manifest_text(one_insert()), out, error) && out.size() == 1 &&
              out[0].insert_id == "i" && out[0].stem == "s.wav", "a good manifest parses " + error);
    const auto bad = [&](const std::string& text, const std::string& what) {
        std::vector<a::LearnManifestEntry> o;
        std::string e;
        check(!a::parse_learn_manifest(text, o, e) && !e.empty() && o.empty(), "rejected: " + what);
    };
    bad("not json", "not JSON");
    bad("[]", "not an object");
    bad(manifest_text(one_insert(), "other.schema"), "wrong schema");
    bad(manifest_text(one_insert(), "sonora.finisher_learn_manifest", "2"), "unknown version");
    bad(manifest_text("[]"), "no inserts");
    bad(manifest_text("{}"), "inserts not an array");
    bad(manifest_text(one_insert(",\"extra\":1")), "unknown key");
    bad(manifest_text("[{\"insert_id\":\"i\"}]"), "missing keys");
    bad(manifest_text(one_insert("", "{\"learn_sub\":0}")), "before missing keys");
    bad(manifest_text(one_insert("", "{\"learn_sub\":9,\"learn_bass\":0,\"learn_lowmid\":0,\"learn_mid\":0,"
                                      "\"learn_pres\":0,\"learn_air\":0}")), "before beyond 6 dB");
    bad(manifest_text(one_insert("", "{\"learn_sub\":\"0\",\"learn_bass\":0,\"learn_lowmid\":0,\"learn_mid\":0,"
                                      "\"learn_pres\":0,\"learn_air\":0}")), "before not a number");
    std::string two = one_insert();
    two.pop_back();
    two += "," + one_insert().substr(1);
    bad(manifest_text(two), "duplicate insert_id");
    bad(manifest_text("[{\"insert_id\":\"\",\"role\":\"bass\",\"engine\":\"modern\",\"variant\":\"track\",\"stem\":\"s\","
                      "\"before\":" + std::string(kBefore) + "}]"), "empty insert_id");
}

void test_no_overwrite() {
    const std::filesystem::path p = std::filesystem::temp_directory_path() / "sonora_finisher_learn_tool_test.json";
    std::filesystem::remove(p);
    std::string error;
    check(a::write_new_file(p.string(), "first", error), "creates a new file " + error);
    check(!a::write_new_file(p.string(), "second", error) && !error.empty(), "refuses to overwrite");
    std::ifstream f(p, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    check(text == "first", "the existing file is untouched");
    f.close();
    std::filesystem::remove(p);
}

std::vector<std::string> note_params(const sonora::json::Value& doc, const std::string& id) {
    std::vector<std::string> out;
    const auto* notes = doc.find("inserts")->find(id)->find("notes");
    if (notes == nullptr) return out;
    for (const auto& n : notes->items()) {
        out.push_back(n.find("param")->text());
        check(n.find("reason")->text() == "band inside profile cut", "the reason says 'band inside profile cut'");
    }
    return out;
}

// Lever 4: a band behind the role's own HPF is not boosted, and the output
// says why (optional "notes", version unchanged). A role has no low-pass: air
// is never dropped for the profile.
void test_profile_cut_bands() {
    const std::vector<float> weak = mt::through(
        mt::through(base_pink(), mt::Biquad::peaking(kRate, 90, 0.5, -8)), mt::Biquad::peaking(kRate, 10000, 0.5, -8));
    const auto o = learn_stem(weak, role_of_pink(15.0, 4.0), "weak bass and air, open role");
    check(o[1] > 0.0 && o[5] > 0.0, "without a cut the weak bands are boosted");

    MemoryStems stems;
    stems.files["s"] = weak;
    std::string json, error;
    check(run({entry("i", "s")}, {role_of_pink(120.0, 4.0)}, stems, json, error), "filtered role learns " + error);
    const auto f = learned(json, "i");
    check(f[1] == 0.0 && f[5] > 0.0, "bass behind the HPF is not boosted, air still is");
    sonora::json::Value doc;
    sonora::json::Error err;
    check(sonora::json::parse(json, doc, err), "output parses");
    const auto n = note_params(doc, "i");
    check(n.size() == 1 && n[0] == "learn_bass", "one note: learn_bass");
    std::int64_t ver = 0;
    check(doc.find("version")->to_int64(ver) && ver == 1, "schema version unchanged");
}

// The built-in roles (profiles_track.json): no low-pass exists, so learn_air
// is never noted. Roles whose HPF/cut covers 60-150 Hz (keys, hats,
// guitar_clean, vocal_backs) must drop a boost of learn_bass and say so; the
// note exists only when the measured bass delta was above tolerance, so it
// proves the drop was exercised. bass and guitar_riff do not cover the bass
// band; guitar_riff's HPF 50 + cut 20-32 covers 83 % of the sub band, so
// learn_sub may be noted for it and is the only note allowed.
void test_real_roles_cut_bands() {
    const auto& roles = mod::seed_entries(sonora::finisher::Variant::Track);
    // A wide -22 dB hole at the bass (vocal_backs' own target is already low
    // there, so a shallower one is within tolerance) and -15 dB at the air;
    // not an empty band (that would be cut_here by the 30 dB rule).
    const std::vector<float> weak = mt::through(
        mt::through(base_pink(), mt::Biquad::peaking(kRate, 90, 0.3, -22)), mt::Biquad::peaking(kRate, 10000, 0.3, -15));
    const char* covered[] = {"keys", "hats", "guitar_clean", "vocal_backs"};
    for (const char* role : {"keys", "hats", "guitar_clean", "vocal_backs", "bass", "guitar_riff"}) {
        MemoryStems stems;
        stems.files["s"] = weak;
        a::LearnManifestEntry e = entry("r", "s");
        e.role = role;
        std::string json, error;
        check(run({e}, roles, stems, json, error), std::string(role) + " learns " + error);
        sonora::json::Value doc;
        sonora::json::Error err;
        check(sonora::json::parse(json, doc, err), "output parses");
        const auto notes = note_params(doc, "r");
        const auto v = learned(json, "r");
        for (const auto& n : notes) check(n != "learn_air", std::string(role) + ": learn_air is never noted");
        bool is_covered = false;
        for (const char* c : covered) is_covered = is_covered || std::string(c) == role;
        if (is_covered) {
            check(std::find(notes.begin(), notes.end(), "learn_bass") != notes.end(),
                  std::string(role) + ": learn_bass is noted");
            check(v[1] == 0.0, std::string(role) + ": learn_bass is 0 behind the HPF/cut");
        } else {
            for (const auto& n : notes)
                check(n == "learn_sub" && std::string(role) == "guitar_riff",
                      std::string(role) + ": unexpected note " + n);
            check(v[1] >= 0.0, std::string(role) + ": bass not cut");
        }
    }
}

}  // namespace

int main() {
    test_manifest();
    test_no_overwrite();
    test_signal_edge_cases();
    test_stems_root();
    test_at_target_and_bias();
    test_sub_rule();
    test_cut_here_never_boosts();
    test_profile_cut_bands();
    test_real_roles_cut_bands();
    test_idempotent_and_schema();
    test_real_profiles_run();
    test_refusals();
    if (mt::failures() != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", mt::failures());
        return 1;
    }
    std::puts("finisher-learn tool: ok");
    return 0;
}
