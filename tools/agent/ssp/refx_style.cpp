// SPDX-License-Identifier: GPL-3.0-or-later
#include "refx_style.h"

#include <cmath>

namespace sonora::agent::ssp {
namespace {

using json::Value;

const char* const kRolePreference[] = {"vocal", "drums", "snare", "kick", "toms", "cymbals"};

bool is_reverb_step(const Value& step) {
    const Value* id = step.is_object() ? step.find("plugin_id") : nullptr;
    return id && id->is_string() && id->text() == "reverb";
}

bool step_role(const Value& step, const char* role) {
    const Value* r = step.find("role");
    return r && r->is_string() && r->text() == role;
}

const Value* pick_step(const Value& chain) {
    for (const char* role : kRolePreference)
        for (const Value& step : chain.items())
            if (is_reverb_step(step) && step_role(step, role)) return &step;
    for (const Value& step : chain.items())
        if (is_reverb_step(step)) return &step;
    return nullptr;
}

bool param(const Value& step, const char* id, double& out, std::string& why) {
    const Value* params = step.find("params");
    if (params && params->is_array())
        for (const Value& p : params->items()) {
            const Value* pid = p.is_object() ? p.find("id") : nullptr;
            const Value* v = p.is_object() ? p.find("value") : nullptr;
            if (!pid || !pid->is_string() || pid->text() != id) continue;
            if (v && v->is_number() && v->to_double(out) && std::isfinite(out)) return true;
            break;
        }
    why = std::string("the report's reverb step has no finite ") + id;
    return false;
}

}  // namespace

bool refx_style_from_report(const Value& report, const std::string& tag,
                            api::RefStyleRegistration& out, std::string& why) {
    const Value* chain = report.is_object() ? report.find("chain") : nullptr;
    const Value* step = chain && chain->is_array() ? pick_step(*chain) : nullptr;
    if (!step) {
        why = "the report has no reverb in its chain; there is no space to register";
        return false;
    }
    double size_pct = 0, width_pct = 0, mix_pct = 0;
    api::RefStyleRegistration r;
    r.tag = tag;
    if (!param(*step, "decay", r.decay_s, why) || !param(*step, "predelay", r.predelay_ms, why) ||
        !param(*step, "size", size_pct, why) || !param(*step, "low_cut", r.low_cut_hz, why) ||
        !param(*step, "high_cut", r.high_cut_hz, why) || !param(*step, "width", width_pct, why) ||
        !param(*step, "mix", mix_pct, why))
        return false;
    if (!(mix_pct > 0.0)) {
        why = "the report's reverb mix is 0 %; there is no send level to register";
        return false;
    }
    r.size = size_pct / 100.0;
    r.width = width_pct / 100.0;
    r.wet_db = 20.0 * std::log10(mix_pct / 100.0);
    out = r;
    return true;
}

}  // namespace sonora::agent::ssp
