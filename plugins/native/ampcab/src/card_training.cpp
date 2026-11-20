// SPDX-License-Identifier: GPL-3.0-or-later
//
// The card's training block (card_training.h, ADR-0321). Off the audio path:
// allocation is fine, exceptions are not; every refusal is listed.
#include <charconv>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <tuple>
#include <utility>

#include "card_training_io.h"
#include "sonora/ampcab/capture_card.h"

namespace sonora::ampcab {
namespace {

using json::Value;
using Refusals = std::vector<std::string>;

// Plan ai.neural_models §3: the allow-list for distributable weights.
constexpr const char* kPermissive[] = {"CC0-1.0", "CC-BY-4.0", "MIT", "Apache-2.0",
                                       "own"};
// Owner 2026-11-20 (§1.2): allowed for personal weights only.
constexpr const char* kNonCommercial[] = {"CC-BY-NC-4.0", "CC-BY-NC-SA-4.0",
                                          "CC-BY-NC-ND-4.0", "research-only"};

bool lower_hex(const std::string& h, std::size_t n) {
    if (h.size() != n) return false;
    for (const char ch : h)
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
    return true;
}

bool blank(const std::string& s) {
    return s.find_first_not_of(" \t\r") == std::string::npos;
}

// The same contract as capture_card.cpp's reader: missing, mistyped and
// unknown keys are refusals, so a misspelt `seeed` never reads as "no seed".
class Reader {
public:
    Reader(const Value& v, std::string path, Refusals& r)
        : v_(v), path_(std::move(path)), r_(r) {}

    const Value* get(const char* key) {
        seen_.emplace_back(key);
        const Value* f = v_.find(key);
        if (!f) r_.push_back(where(key) + " is missing");
        return f;
    }
    void str(const char* key, std::string& out) {
        if (const Value* f = get(key)) {
            if (f->is_string()) out = f->text();
            else r_.push_back(where(key) + " must be a string");
        }
    }
    template <typename E>
    void enumeration(const char* key, std::initializer_list<std::pair<const char*, E>> names,
                     E& out) {
        std::string s;
        const std::size_t before = r_.size();
        str(key, s);
        if (r_.size() != before) return;
        std::string allowed;
        for (const auto& n : names) {
            if (s == n.first) {
                out = n.second;
                return;
            }
            allowed += (allowed.empty() ? "" : "|") + std::string(n.first);
        }
        r_.push_back(where(key) + " is \"" + s + "\"; expected " + allowed);
    }
    void no_unknown_keys() {
        for (const auto& m : v_.members()) {
            bool known = false;
            for (const auto& k : seen_) known = known || k == m.first;
            if (!known) r_.push_back(where(m.first) + " is not a card field");
        }
    }
    std::string where(const std::string& key) const { return path_ + "." + key; }

private:
    const Value& v_;
    std::string path_;
    Refusals& r_;
    std::vector<std::string> seen_;
};

void read_dataset(const Value& v, const std::string& path, TrainingDataset& d,
                  Refusals& r) {
    if (!v.is_object()) {
        r.push_back(path + " must be an object");
        return;
    }
    Reader o(v, path, r);
    o.str("id", d.id);
    o.str("sha256", d.sha256);
    o.str("licence", d.licence);
    o.enumeration("source",
                  {{"generated", DatasetSource::generated},
                   {"own", DatasetSource::own},
                   {"third_party", DatasetSource::third_party}},
                  d.source);
    o.no_unknown_keys();
}

void read_metric(Reader& top, TrainingMetric& m, Refusals& r) {
    const Value* v = top.get("metric");
    if (!v) return;
    if (!v->is_object()) {
        r.push_back("training.metric must be an object");
        return;
    }
    Reader o(*v, "training.metric", r);
    o.str("name", m.name);
    if (const Value* n = o.get("value")) {
        if (n->is_number() && n->to_double(m.value)) m.has_value = true;
        else r.push_back("training.metric.value must be a number");
    }
    o.str("test_set_sha256", m.test_set_sha256);
    o.no_unknown_keys();
}

const char* source_name(DatasetSource s) {
    switch (s) {
        case DatasetSource::own: return "own";
        case DatasetSource::third_party: return "third_party";
        default: return "generated";
    }
}

Value number_of(double d) {
    char buf[32];
    const auto res = std::to_chars(buf, buf + sizeof buf, d);
    return Value::number_lexeme(std::string(buf, res.ptr));
}

void validate_dataset(const TrainingDataset& d, std::size_t i, WeightsUse use,
                      Refusals& r) {
    const std::string at = "training.datasets[" + std::to_string(i) + "]";
    if (blank(d.id)) r.push_back(at + ".id is empty");
    if (!lower_hex(d.sha256, 64)) r.push_back(at + ".sha256 must be 64 lower-case hex digits");
    if (d.source != DatasetSource::third_party) {
        if (d.licence != "own")
            r.push_back(at + ".licence must be \"own\" for " + source_name(d.source) +
                        " data");
        return;
    }
    if (is_permissive_data_licence(d.licence) && d.licence != "own") return;
    if (is_non_commercial_licence(d.licence)) {
        if (use != WeightsUse::personal_non_commercial)
            r.push_back(at + ".licence " + d.licence +
                        " is non-commercial: training.use must be "
                        "personal_non_commercial (ADR-0321 §4)");
        return;
    }
    r.push_back(at + ".licence \"" + d.licence +
                "\" is not on the third-party allow-list (ADR-0321 §4)");
}

}  // namespace

bool is_permissive_data_licence(const std::string& licence) {
    for (const char* l : kPermissive)
        if (licence == l) return true;
    return false;
}

bool is_non_commercial_licence(const std::string& licence) {
    for (const char* l : kNonCommercial)
        if (licence == l) return true;
    return false;
}

std::vector<std::string> check_shippable(const CaptureCard& card) {
    Refusals r;
    if (card.training.present && card.training.use == WeightsUse::personal_non_commercial)
        r.push_back(card.id + " is personal / non-commercial: its weights are a "
                    "per-machine asset, never committed or shipped (ADR-0321 §5)");
    return r;
}

namespace detail {

void read_training(const Value& v, Training& t, Refusals& r) {
    t.present = true;
    if (!v.is_object()) {
        r.push_back("training must be an object");
        return;
    }
    Reader o(v, "training", r);
    o.str("pipeline", t.pipeline);
    o.str("pipeline_commit", t.pipeline_commit);
    o.str("config_sha256", t.config_sha256);
    if (const Value* d = o.get("datasets")) {
        if (!d->is_array()) {
            r.push_back("training.datasets must be an array");
        } else {
            for (std::size_t i = 0; i < d->items().size(); ++i) {
                t.datasets.emplace_back();
                read_dataset(d->items()[i],
                             "training.datasets[" + std::to_string(i) + "]",
                             t.datasets.back(), r);
            }
        }
    }
    if (const Value* s = o.get("seed")) {
        if (s->is_number() && s->to_int64(t.seed)) t.has_seed = true;
        else r.push_back("training.seed must be an integer");
    }
    o.str("framework", t.framework);
    read_metric(o, t.metric, r);
    o.str("weights_licence", t.weights_licence);
    o.enumeration("use",
                  {{"distributable", WeightsUse::distributable},
                   {"personal_non_commercial", WeightsUse::personal_non_commercial}},
                  t.use);
    o.no_unknown_keys();
}

void validate_training(const CaptureCard& c, Refusals& r) {
    const Training& t = c.training;
    if (c.source == CaptureSource::trained_by_sonora && !t.present)
        r.push_back("training is missing: a capture trained by Sonora records how "
                    "(ADR-0321 §3)");
    if (!t.present) return;
    if (c.kind == CardKind::ir) r.push_back("training is not a field of an ir card");
    if (t.pipeline.rfind("training/", 0) != 0 || t.pipeline.size() <= 9)
        r.push_back("training.pipeline must be \"training/<name>\"");
    if (!lower_hex(t.pipeline_commit, 40))
        r.push_back("training.pipeline_commit must be 40 lower-case hex digits");
    if (!lower_hex(t.config_sha256, 64))
        r.push_back("training.config_sha256 must be 64 lower-case hex digits");
    if (t.datasets.empty()) r.push_back("training.datasets is empty");
    for (std::size_t i = 0; i < t.datasets.size(); ++i)
        validate_dataset(t.datasets[i], i, t.use, r);
    if (!t.has_seed) r.push_back("training.seed is missing");
    if (blank(t.framework)) r.push_back("training.framework is empty");
    if (blank(t.metric.name)) r.push_back("training.metric.name is empty");
    if (!t.metric.has_value || !std::isfinite(t.metric.value) || t.metric.value < 0)
        r.push_back("training.metric.value must be a finite number >= 0");
    if (!lower_hex(t.metric.test_set_sha256, 64))
        r.push_back("training.metric.test_set_sha256 must be 64 lower-case hex digits");
    if (blank(t.weights_licence)) r.push_back("training.weights_licence is empty");
    else if (is_non_commercial_licence(t.weights_licence) &&
             t.use != WeightsUse::personal_non_commercial)
        r.push_back("training.weights_licence " + t.weights_licence +
                    " is non-commercial: training.use must be personal_non_commercial");
}

Value training_value(const Training& t) {
    Value v = Value::object();
    v.set("pipeline", Value::string(t.pipeline));
    v.set("pipeline_commit", Value::string(t.pipeline_commit));
    v.set("config_sha256", Value::string(t.config_sha256));
    Value ds = Value::array();
    for (const auto& d : t.datasets) {
        Value o = Value::object();
        o.set("id", Value::string(d.id));
        o.set("sha256", Value::string(d.sha256));
        o.set("licence", Value::string(d.licence));
        o.set("source", Value::string(source_name(d.source)));
        ds.push(std::move(o));
    }
    v.set("datasets", std::move(ds));
    if (t.has_seed) v.set("seed", Value::integer(t.seed));
    v.set("framework", Value::string(t.framework));
    Value m = Value::object();
    m.set("name", Value::string(t.metric.name));
    if (t.metric.has_value) m.set("value", number_of(t.metric.value));
    m.set("test_set_sha256", Value::string(t.metric.test_set_sha256));
    v.set("metric", std::move(m));
    v.set("weights_licence", Value::string(t.weights_licence));
    v.set("use", Value::string(t.use == WeightsUse::personal_non_commercial
                                   ? "personal_non_commercial"
                                   : "distributable"));
    return v;
}

bool training_equal(const Training& a, const Training& b) {
    const auto ds = [](const TrainingDataset& d) {
        return std::tie(d.id, d.sha256, d.licence, d.source);
    };
    if (a.datasets.size() != b.datasets.size()) return false;
    for (std::size_t i = 0; i < a.datasets.size(); ++i)
        if (ds(a.datasets[i]) != ds(b.datasets[i])) return false;
    const auto m = [](const TrainingMetric& x) {
        return std::tie(x.name, x.has_value, x.value, x.test_set_sha256);
    };
    return std::tie(a.present, a.pipeline, a.pipeline_commit, a.config_sha256, a.has_seed,
                    a.seed, a.framework, a.weights_licence, a.use) ==
               std::tie(b.present, b.pipeline, b.pipeline_commit, b.config_sha256,
                        b.has_seed, b.seed, b.framework, b.weights_licence, b.use) &&
           m(a.metric) == m(b.metric);
}

}  // namespace detail
}  // namespace sonora::ampcab
