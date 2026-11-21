// SPDX-License-Identifier: GPL-3.0-or-later
//
// The card's `tonematch` block (card_tonematch.h, ADR-0323 §4). Off the
// audio path: allocation is fine, exceptions are not; every refusal is listed.
#include "sonora/tonematch/card_tonematch.h"

#include <cmath>
#include <initializer_list>

#include "sonora/ampcab/card_training.h"
#include "sonora/tonematch/model_asset.h"

namespace sonora::tonematch {
namespace {

using json::Value;
using Refusals = std::vector<std::string>;

constexpr const char* kKeys[] = {"mode",          "reference_sha256",   "di_take_id",
                                 "region",        "base_model_id",      "separator_id",
                                 "separator_licence", "baseline_score", "scores",
                                 "tier",          "eco_variant_sha256", "licence_label"};

bool known_key(const std::string& k) {
    for (const char* key : kKeys)
        if (k == key) return true;
    return false;
}

void read_string(const Value& o, const char* key, std::string& out, Refusals& r, bool required) {
    const Value* v = o.find(key);
    if (v == nullptr) {
        if (required) r.push_back(std::string("tonematch: missing ") + key);
        return;
    }
    if (!v->is_string()) r.push_back(std::string("tonematch: ") + key + " is not a string");
    else out = v->text();
}

bool read_float(const Value& v, float& out) {
    return v.is_number() && v.to_float(out) && std::isfinite(out);
}

void read_number(const Value& o, const char* key, float& out, Refusals& r) {
    const Value* v = o.find(key);
    if (v == nullptr) r.push_back(std::string("tonematch: missing ") + key);
    else if (!read_float(*v, out)) r.push_back(std::string("tonematch: ") + key + " is not a finite number");
}

void read_region(const Value& o, TonematchBlock& out, Refusals& r) {
    const Value* v = o.find("region");
    if (v == nullptr) {
        r.push_back("tonematch: missing region");
        return;
    }
    if (!v->is_object()) {
        r.push_back("tonematch: region is not an object");
        return;
    }
    for (const auto& kv : v->members())
        if (kv.first != "start_s" && kv.first != "end_s") r.push_back("tonematch: region: unknown key " + kv.first);
    read_number(*v, "start_s", out.region_start_s, r);
    read_number(*v, "end_s", out.region_end_s, r);
}

void read_scores(const Value& o, TonematchBlock& out, Refusals& r) {
    const Value* v = o.find("scores");
    if (v == nullptr) {
        r.push_back("tonematch: missing scores");
        return;
    }
    if (!v->is_object()) {
        r.push_back("tonematch: scores is not an object");
        return;
    }
    for (const auto& kv : v->members()) {
        float f = 0.0f;
        if (!read_float(kv.second, f)) r.push_back("tonematch: scores: " + kv.first + " is not a finite number");
        else out.scores.emplace_back(kv.first, f);
    }
}

template <class E>
void read_enum(const Value& o, const char* key, E& out, bool (*parse)(std::string_view, E&) noexcept,
               Refusals& r) {
    std::string s;
    const std::size_t before = r.size();
    read_string(o, key, s, r, true);
    if (r.size() == before && !parse(s, out)) r.push_back(std::string("tonematch: unknown ") + key + " " + s);
}

}  // namespace

const char* mode_name(Mode m) noexcept {
    switch (m) {
    case Mode::Capture: return "capture";
    case Mode::Isolated: return "isolated";
    case Mode::Mix: return "mix";
    }
    return "isolated";
}

bool parse_mode(std::string_view s, Mode& out) noexcept {
    for (Mode m : {Mode::Capture, Mode::Isolated, Mode::Mix})
        if (s == mode_name(m)) {
            out = m;
            return true;
        }
    return false;
}

const char* tier_name(Tier t) noexcept {
    switch (t) {
    case Tier::Exact: return "exact";
    case Tier::Matched: return "matched";
    case Tier::Approximate: return "approximate";
    case Tier::NotReached: return "not_reached";
    }
    return "not_reached";
}

bool parse_tier(std::string_view s, Tier& out) noexcept {
    for (Tier t : {Tier::Exact, Tier::Matched, Tier::Approximate, Tier::NotReached})
        if (s == tier_name(t)) {
            out = t;
            return true;
        }
    return false;
}

const char* licence_label_name(LicenceLabel l) noexcept {
    return l == LicenceLabel::PersonalNonCommercial ? "personal_non_commercial" : "distributable";
}

bool parse_licence_label(std::string_view s, LicenceLabel& out) noexcept {
    for (LicenceLabel l : {LicenceLabel::Distributable, LicenceLabel::PersonalNonCommercial})
        if (s == licence_label_name(l)) {
            out = l;
            return true;
        }
    return false;
}

Tier ceiling(Mode m) noexcept {
    switch (m) {
    case Mode::Capture: return Tier::Exact;
    case Mode::Isolated: return Tier::Matched;
    case Mode::Mix: return Tier::Approximate;
    }
    return Tier::Approximate;
}

// The enum is declared best first, so "at most" is "not before".
bool tier_within(Tier t, Tier c) noexcept { return static_cast<int>(t) >= static_cast<int>(c); }

std::vector<std::string> read_tonematch(const Value& v, TonematchBlock& out) {
    Refusals r;
    out = TonematchBlock{};
    if (!v.is_object()) {
        r.push_back("tonematch is not an object");
        return r;
    }
    for (const auto& kv : v.members())
        if (!known_key(kv.first)) r.push_back("tonematch: unknown key " + kv.first);
    read_enum(v, "mode", out.mode, &parse_mode, r);
    read_string(v, "reference_sha256", out.reference_sha256, r, true);
    read_string(v, "di_take_id", out.di_take_id, r, true);
    read_region(v, out, r);
    read_string(v, "base_model_id", out.base_model_id, r, true);
    read_string(v, "separator_id", out.separator_id, r, false);
    read_string(v, "separator_licence", out.separator_licence, r, false);
    read_number(v, "baseline_score", out.baseline_score, r);
    read_scores(v, out, r);
    read_enum(v, "tier", out.tier, &parse_tier, r);
    read_string(v, "eco_variant_sha256", out.eco_variant_sha256, r, false);
    read_enum(v, "licence_label", out.licence_label, &parse_licence_label, r);
    return r;
}

std::vector<std::string> validate_tonematch(const TonematchBlock& b) {
    Refusals r;
    if (!is_sha256(b.reference_sha256)) r.push_back("tonematch: reference_sha256 is not 64 lower-case hex");
    if (b.di_take_id.empty()) r.push_back("tonematch: di_take_id is empty");
    if (b.base_model_id.empty()) r.push_back("tonematch: base_model_id is empty");
    const float len = b.region_end_s - b.region_start_s;
    if (b.region_start_s < 0.0f || len < kRegionMinS || len > kRegionMaxS)
        r.push_back("tonematch: region must be 5-30 s");
    if (!tier_within(b.tier, ceiling(b.mode)))
        r.push_back(std::string("tonematch: tier ") + tier_name(b.tier) + " is beyond what mode " +
                    mode_name(b.mode) + " can reach");
    const bool sep = !b.separator_id.empty() || !b.separator_licence.empty();
    if (b.mode == Mode::Mix && (b.separator_id.empty() || b.separator_licence.empty()))
        r.push_back("tonematch: mix mode needs separator_id and separator_licence");
    if (b.mode != Mode::Mix && sep) r.push_back("tonematch: a separator is only recorded in mix mode");
    if (ampcab::is_non_commercial_licence(b.separator_licence) &&
        b.licence_label != LicenceLabel::PersonalNonCommercial)
        r.push_back("tonematch: separator licence " + b.separator_licence +
                    " makes the model personal_non_commercial");
    if (!b.eco_variant_sha256.empty() && !is_sha256(b.eco_variant_sha256))
        r.push_back("tonematch: eco_variant_sha256 is not 64 lower-case hex");
    if (b.scores.empty()) r.push_back("tonematch: scores is empty");
    if (b.baseline_score < 0.0f) r.push_back("tonematch: baseline_score is negative");
    return r;
}

Value tonematch_value(const TonematchBlock& b) {
    Value o = Value::object();
    o.set("mode", Value::string(mode_name(b.mode)));
    o.set("reference_sha256", Value::string(b.reference_sha256));
    o.set("di_take_id", Value::string(b.di_take_id));
    Value region = Value::object();
    region.set("start_s", Value::number_float(b.region_start_s));
    region.set("end_s", Value::number_float(b.region_end_s));
    o.set("region", std::move(region));
    o.set("base_model_id", Value::string(b.base_model_id));
    if (!b.separator_id.empty()) o.set("separator_id", Value::string(b.separator_id));
    if (!b.separator_licence.empty()) o.set("separator_licence", Value::string(b.separator_licence));
    o.set("baseline_score", Value::number_float(b.baseline_score));
    Value scores = Value::object();
    for (const auto& s : b.scores) scores.set(s.first, Value::number_float(s.second));
    o.set("scores", std::move(scores));
    o.set("tier", Value::string(tier_name(b.tier)));
    if (!b.eco_variant_sha256.empty()) o.set("eco_variant_sha256", Value::string(b.eco_variant_sha256));
    o.set("licence_label", Value::string(licence_label_name(b.licence_label)));
    return o;
}

bool operator==(const TonematchBlock& a, const TonematchBlock& b) {
    return a.mode == b.mode && a.reference_sha256 == b.reference_sha256 && a.di_take_id == b.di_take_id &&
           a.region_start_s == b.region_start_s && a.region_end_s == b.region_end_s &&
           a.base_model_id == b.base_model_id && a.separator_id == b.separator_id &&
           a.separator_licence == b.separator_licence && a.baseline_score == b.baseline_score &&
           a.scores == b.scores && a.tier == b.tier && a.eco_variant_sha256 == b.eco_variant_sha256 &&
           a.licence_label == b.licence_label;
}

}  // namespace sonora::tonematch
