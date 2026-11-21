// SPDX-License-Identifier: GPL-3.0-or-later
#include "separation_report.h"

namespace sonora::analyze {

json::Value make_separation_report(const SeparationChoice& choice, const SeparationOutput& out,
                                   const std::vector<std::string>& files) {
    using json::Value;
    const SeparationBackend& b = *choice.backend;
    Value r = Value::object();
    r.set("pass", Value::string("separate"));
    r.set("path", Value::string(b.path_id()));
    if (choice.has_entry) {
        const ManifestEntry& e = choice.entry;
        Value m = Value::object();
        m.set("name", Value::string(e.name));
        m.set("version", Value::string(e.version));
        m.set("sha256", Value::string(e.sha256));
        m.set("licence", Value::string(e.licence));
        m.set("weights_status", Value::string(weights_status_name(e.weights_status)));
        m.set("card", Value::string(e.card));
        r.set("model", std::move(m));
    } else {
        r.set("model", Value::null());
    }
    // The label and the list that drive it (plan §1.2 rule 2).
    Value used = Value::array();
    if (b.non_commercial()) used.push(Value::string(b.model_name()));
    r.set("non_commercial_models_used", std::move(used));
    r.set("label", b.non_commercial() ? Value::string(kNcModelLabel) : Value::null());
    r.set("fallback_reason", choice.fallback_reason.empty() ? Value::null() : Value::string(choice.fallback_reason));
    r.set("sample_rate", Value::number_float(static_cast<float>(out.sample_rate)));
    r.set("channels", Value::integer(out.channels));
    r.set("duration_s", Value::number_float(static_cast<float>(static_cast<double>(out.frames) / out.sample_rate)));
    Value stems = Value::array();
    for (std::size_t i = 0; i < out.stems.size(); ++i) {
        Value s = Value::object();
        s.set("name", Value::string(out.stems[i].name));
        s.set("file", Value::string(i < files.size() ? files[i] : std::string()));
        stems.push(std::move(s));
    }
    r.set("stems", std::move(stems));
    return r;
}

}  // namespace sonora::analyze
