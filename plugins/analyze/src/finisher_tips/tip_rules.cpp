// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reads data/finisher_tips.json into TipRules. Strict (sonora/finisher/json_reader.h): a rule with a
// missing or mistyped field is an error naming it.
#include <cmath>

#include "sonora/finisher/json_reader.h"
#include "sonora/analyze/finisher_tips.h"

namespace sonora::analyze::finisher_tips {

namespace {

using finisher::detail::Reader;
using json::Value;

bool read_metric(Reader& r, const std::string& s, Metric& m) {
    if (s == "band_excess") m = Metric::BandExcess;
    else if (s == "open") m = Metric::Open;
    else if (s == "width") m = Metric::Width;
    else if (s == "balance") m = Metric::Balance;
    else if (s == "reduction") m = Metric::Reduction;
    else if (s == "saturation") m = Metric::Saturation;
    else return r.fail("unknown metric \"" + s + "\"");
    return true;
}

bool read_op(Reader& r, const std::string& s, Op& op) {
    if (s == "above") op = Op::Above;
    else if (s == "below") op = Op::Below;
    else if (s == "abs_above") op = Op::AbsAbove;
    else return r.fail("unknown op \"" + s + "\"");
    return true;
}

bool read_text(Reader& r, const Value& rule, const char* key, TipText& t) {
    const Value* o = r.object(rule, key);
    return o != nullptr && r.only(*o, {"en", "pt"}, key) && r.text(*o, "en", t.en) && r.text(*o, "pt", t.pt) &&
           (!t.en.empty() && !t.pt.empty() ? true : r.fail(std::string("\"") + key + "\" has an empty text"));
}

bool read_rule(Reader& r, const Value& v, TipRule& out) {
    if (!v.is_object()) return r.fail("a rule is not an object");
    if (!r.only(v, {"id", "scope", "metric", "op", "band_hz", "threshold", "weight", "fraction", "profiles", "text",
                    "text_master"},
                "rule"))
        return false;
    std::string scope, metric, op;
    if (!r.text(v, "id", out.id) || !r.text(v, "scope", scope) || !r.text(v, "metric", metric) ||
        !r.text(v, "op", op) || !read_metric(r, metric, out.metric) || !read_op(r, op, out.op))
        return false;
    if (scope != "master" && scope != "track") return r.fail("\"scope\" is master or track");
    out.scope = scope == "track" ? Scope::Track : Scope::Master;
    if (!r.number(v, "threshold", out.threshold) || !r.number(v, "weight", out.weight) ||
        !r.number(v, "fraction", out.fraction) || !r.strings(v, "profiles", out.profiles) ||
        !read_text(r, v, "text", out.text))
        return false;
    if (!(out.weight > 0.0) || !(out.fraction >= 0.0 && out.fraction <= 1.0))
        return r.fail("rule \"" + out.id + "\": weight > 0 and fraction in 0..1");
    if (out.metric == Metric::BandExcess) {
        std::vector<double> band;
        if (!r.numbers(v, "band_hz", band)) return false;
        if (band.size() != 2 || !(band[0] > 0.0) || !(band[1] > band[0]))
            return r.fail("rule \"" + out.id + "\": \"band_hz\" is [low, high]");
        out.lo_hz = band[0];
        out.hi_hz = band[1];
    } else if (v.find("band_hz") != nullptr) {
        return r.fail("rule \"" + out.id + "\": \"band_hz\" only belongs to band_excess");
    }
    if (v.find("text_master") != nullptr && !read_text(r, v, "text_master", out.text_master)) return false;
    return true;
}

// One positive number per metric, by the metric's name in the rules.
bool read_scale(Reader& r, const Value& root, TipRules& rules) {
    const char* const names[kMetricCount] = {"band_excess", "open", "width", "balance", "reduction", "saturation"};
    const Value* o = r.object(root, "severity_scale");
    if (o == nullptr ||
        !r.only(*o, {"band_excess", "open", "width", "balance", "reduction", "saturation"}, "severity_scale"))
        return false;
    for (std::size_t m = 0; m < kMetricCount; ++m) {
        if (!r.number(*o, names[m], rules.severity_scale[m])) return false;
        if (!(rules.severity_scale[m] > 0.0)) return r.fail(std::string("\"severity_scale\".") + names[m] + " must be positive");
    }
    return true;
}

TipRules parse_embedded() {
    TipRules rules;
    std::string error;
    if (!parse_tip_rules(embedded_tip_rules_json(), rules, error)) rules = TipRules{};
    return rules;
}

}  // namespace

bool parse_tip_rules(std::string_view text, TipRules& out, std::string& error) {
    Reader r("finisher tips");
    Value root;
    TipRules rules;
    double schema = 0.0, max_tips = 0.0;
    const Value* list = nullptr;
    if (r.parse(text, root) &&
        r.only(root, {"schema", "max_tips", "blame_min_db", "max_amount_db", "severity_scale", "rules"}, "document") &&
        r.number(root, "schema", schema) && r.number(root, "max_tips", max_tips) &&
        r.number(root, "blame_min_db", rules.blame_min_db) && r.number(root, "max_amount_db", rules.max_amount_db) &&
        read_scale(r, root, rules))
        list = r.array(root, "rules");
    if (list != nullptr) {
        if (schema != 1.0) r.fail("unsupported schema");
        if (!(max_tips >= 1.0 && max_tips <= 32.0)) r.fail("\"max_tips\" is 1..32");
        if (!(rules.max_amount_db > 0.0) || !(rules.blame_min_db > 0.0)) r.fail("amounts must be positive");
        for (const Value& v : list->items()) {
            if (!r.error.empty()) break;
            TipRule rule;
            if (!read_rule(r, v, rule)) break;
            for (const TipRule& o : rules.rules)
                if (o.id == rule.id) r.fail("duplicate rule id \"" + rule.id + "\"");
            rules.rules.push_back(std::move(rule));
        }
    }
    if (!r.error.empty()) {
        error = r.error;
        return false;
    }
    rules.max_tips = static_cast<std::size_t>(max_tips);
    out = std::move(rules);
    return true;
}

const TipRules& factory_tip_rules() {
    static const TipRules rules = parse_embedded();
    return rules;
}

}  // namespace sonora::analyze::finisher_tips
