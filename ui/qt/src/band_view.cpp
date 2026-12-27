// SPDX-License-Identifier: GPL-3.0-or-later
#include "band_view.h"

#include <QString>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <utility>

#include "band_text.h"
#include "insert_controller.h"
#include "sonora/api/plugin_band_layout.h"

namespace sonora::ui {

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }
QString k(const char* s) { return QString::fromLatin1(s); }

const api::PluginParam* find_param(const api::PluginInfo& p, const std::string& key) {
    for (const api::PluginParam& each : p.params)
        if (each.key == key) return &each;
    return nullptr;
}

// What is active now: how many bands, and the parameter of each active
// crossover. count 0: not drawable.
struct Plan {
    int count = 0;
    std::vector<const api::PluginParam*> crossovers;
};

Plan plan_of(const api::PluginInfo& p, const BandValueOf& value_of) {
    Plan plan;
    if (!band_layout_usable(p)) return plan;
    const api::PluginBandLayout& l = p.layout;
    int count = static_cast<int>(l.prefixes.size());
    if (!l.count_param.empty()) {
        const api::PluginParam* c = find_param(p, l.count_param);
        if (c == nullptr) return plan;
        count = static_cast<int>(l.count_base) + std::max(0, param_step(*c, value_of(*c)));
    }
    if (count < 1 || count > static_cast<int>(l.prefixes.size()) ||
        l.crossovers.size() + 1 < static_cast<std::size_t>(count))
        return plan;
    for (int i = 0; i + 1 < count; ++i) {
        const api::PluginParam* x = find_param(p, l.crossovers[static_cast<std::size_t>(i)]);
        if (x == nullptr) return plan;
        plan.crossovers.push_back(x);
    }
    plan.count = count;
    return plan;
}

std::vector<double> values_of(const Plan& plan, const BandValueOf& value_of) {
    std::vector<double> now;
    for (const api::PluginParam* x : plan.crossovers) now.push_back(static_cast<double>(value_of(*x)));
    return ordered_crossovers(std::move(now));
}

std::vector<HzRange> ranges_of(const Plan& plan) {
    std::vector<HzRange> own;
    for (const api::PluginParam* x : plan.crossovers) own.push_back({static_cast<double>(x->min), static_cast<double>(x->max)});
    return own;
}

double fraction(double hz) {
    const double f = std::log(std::max(hz, kBandAxisLo) / kBandAxisLo) / std::log(kBandAxisHi / kBandAxisLo);
    return std::clamp(f, 0.0, 1.0);
}

// The suffix of a band parameter key ("b1_threshold" -> "threshold").
std::string suffix_of(const std::string& key, const std::string& prefix) {
    return key.compare(0, prefix.size() + 1, prefix + "_") == 0 ? key.substr(prefix.size() + 1) : std::string();
}

int knob_rank(const std::string& suffix) {
    static const char* const order[] = {"threshold", "ratio", "attack", "release", "makeup"};
    for (int i = 0; i < 5; ++i)
        if (suffix == order[i]) return i;
    return suffix == "thr" ? 0 : suffix == "gain" ? 4 : 10;
}

std::string knob_label(const std::string& suffix) {
    if (suffix == "thr" || suffix == "threshold") return "THRESH";
    if (suffix == "makeup" || suffix == "gain") return "GAIN";
    std::string s = suffix;
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

QVariantMap param_entry(const QVariantList& panel_params, const std::string& key) {
    for (const QVariant& v : panel_params) {
        const QVariantMap m = v.toMap();
        if (m.value(k("key")).toString() == q(key)) return m;
    }
    return {};
}

struct Column {
    QVariantList knobs;
    QVariantMap solo, bypass;
    std::set<std::string> taken;
};

// The band's parameters, sorted into knobs and the two buttons. A parameter
// of another kind is left to the global section, so nothing disappears.
Column column_params(const api::PluginInfo& p, const QVariantList& panel_params, const BandValueOf& value_of,
                     const std::string& prefix) {
    Column c;
    struct Knob {
        int rank;
        QVariantMap map;
    };
    std::vector<Knob> knobs;
    for (const api::PluginParam& each : p.params) {
        const std::string suffix = suffix_of(each.key, prefix);
        if (suffix.empty()) continue;
        const QVariantMap entry = param_entry(panel_params, each.key);
        if (entry.isEmpty()) continue;
        const QString control = entry.value(k("control")).toString();
        if ((suffix == "solo" || suffix == "bypass") && control == QLatin1String("toggle")) {
            QVariantMap b;
            b.insert(k("key"), q(each.key));
            b.insert(k("name"), q(each.name));
            b.insert(k("on"), param_step(each, value_of(each)) == 1);
            (suffix == "solo" ? c.solo : c.bypass) = b;
        } else if (control == QLatin1String("knob") || control == QLatin1String("fader")) {
            QVariantMap m;
            m.insert(k("label"), q(knob_label(suffix)));
            m.insert(k("name"), q(each.name));
            m.insert(k("param"), entry);
            knobs.push_back({knob_rank(suffix), m});
        } else {
            continue;
        }
        c.taken.insert(each.key);
    }
    std::stable_sort(knobs.begin(), knobs.end(), [](const Knob& a, const Knob& b) { return a.rank < b.rank; });
    for (const Knob& kn : knobs) c.knobs << kn.map;
    return c;
}

std::string band_name(const api::PluginBandLayout& l, int count, int band) {
    for (const api::PluginBandNames& n : l.names)
        if (static_cast<int>(n.count) == count && static_cast<std::size_t>(band) < n.names.size())
            return n.names[static_cast<std::size_t>(band)];
    return "BAND " + std::to_string(band + 1);
}

QVariantList crossover_list(const Plan& plan, const std::vector<double>& now, const std::vector<HzRange>& own) {
    QVariantList out;
    for (std::size_t i = 0; i < plan.crossovers.size(); ++i) {
        const api::PluginParam& x = *plan.crossovers[i];
        const HzRange lim = crossover_limits(now, own, i);
        QVariantMap m;
        m.insert(k("index"), static_cast<int>(i));
        m.insert(k("key"), q(x.key));
        m.insert(k("name"), q(x.name));
        m.insert(k("hz"), now[i]);
        m.insert(k("text"), q(band_hz_text(now[i])));
        m.insert(k("fraction"), fraction(now[i]));
        m.insert(k("lo"), lim.lo);
        m.insert(k("hi"), lim.hi);
        m.insert(k("min"), static_cast<double>(x.min));
        m.insert(k("max"), static_cast<double>(x.max));
        m.insert(k("default"), static_cast<double>(x.default_value));
        out << m;
    }
    return out;
}

QVariantMap curve_info(const api::PluginInfo& p) {
    QVariantMap m;
    for (const api::PluginCurveInfo& c : p.curves) {
        if (c.id != p.layout.curve) continue;
        m.insert(k("id"), q(c.id));
        m.insert(k("yMin"), static_cast<double>(c.y_min));
        m.insert(k("yMax"), static_cast<double>(c.y_max));
    }
    return m;
}

}  // namespace

bool band_layout_usable(const api::PluginInfo& p) {
    return p.layout.kind == static_cast<uint32_t>(api::PluginLayoutKind::Bands) && !p.layout.prefixes.empty() &&
           api::band_layout_problem(p).empty();
}

QVariantMap band_view(const api::PluginInfo& p, const QVariantList& panel_params, const BandValueOf& value_of) {
    QVariantMap out;
    const Plan plan = plan_of(p, value_of);
    out.insert(k("active"), plan.count > 0);
    if (plan.count == 0) return out;
    const api::PluginBandLayout& l = p.layout;
    const std::vector<double> now = values_of(plan, value_of);
    const std::vector<HzRange> own = ranges_of(plan);

    // `now` is in the plug-in's own order (ordered_crossovers), so a session
    // whose crossovers crossed is drawn as it sounds, never inside out.
    std::vector<double> edges{kBandAxisLo};
    for (double hz : now) edges.push_back(std::max(edges.back(), hz));
    edges.push_back(std::max(edges.back(), kBandAxisHi));

    std::set<std::string> consumed;
    for (const std::string& x : l.crossovers) consumed.insert(x);
    QVariantList columns;
    for (int b = 0; b < static_cast<int>(l.prefixes.size()); ++b) {
        const std::string& prefix = l.prefixes[static_cast<std::size_t>(b)];
        const Column c = column_params(p, panel_params, value_of, prefix);
        // Inactive bands: no entry, and their parameters are not offered.
        for (const api::PluginParam& each : p.params)
            if (!suffix_of(each.key, prefix).empty() && (b >= plan.count || c.taken.count(each.key) != 0))
                consumed.insert(each.key);
        if (b >= plan.count) continue;
        const std::size_t i = static_cast<std::size_t>(b);
        const std::string name = band_name(l, plan.count, b);
        QVariantMap m;
        m.insert(k("index"), b);
        m.insert(k("name"), q(name));
        m.insert(k("span"), q(band_span_text(edges[i], edges[i + 1])));
        m.insert(k("loHz"), edges[i]);
        m.insert(k("hiHz"), edges[i + 1]);
        m.insert(k("loFraction"), fraction(edges[i]));
        m.insert(k("hiFraction"), fraction(edges[i + 1]));
        m.insert(k("slot"), band_colour_slot(b, plan.count));
        m.insert(k("prefix"), q(prefix));
        m.insert(k("grId"), i < l.gr_meters.size() ? q(l.gr_meters[i]) : QString());
        m.insert(k("knobs"), c.knobs);
        m.insert(k("solo"), c.solo);
        m.insert(k("bypass"), c.bypass);
        columns << m;
    }

    QVariantList global;
    for (const QVariant& v : panel_params)
        if (consumed.count(v.toMap().value(k("key")).toString().toStdString()) == 0) global << v;
    QVariantMap section;
    section.insert(k("name"), k("Global"));
    section.insert(k("params"), global);

    QVariantList grs;
    for (const std::string& id : l.gr_meters) grs << q(id);
    out.insert(k("count"), plan.count);
    out.insert(k("countKey"), q(l.count_param));
    out.insert(k("crossovers"), crossover_list(plan, now, own));
    out.insert(k("columns"), columns);
    out.insert(k("globals"), global.isEmpty() ? QVariantList() : QVariantList{section});
    out.insert(k("curve"), curve_info(p));
    out.insert(k("grMeters"), grs);
    return out;
}

const api::PluginParam* band_crossover_param(const api::PluginInfo& p, const BandValueOf& value_of, int index) {
    const Plan plan = plan_of(p, value_of);
    if (index < 0 || static_cast<std::size_t>(index) >= plan.crossovers.size()) return nullptr;
    return plan.crossovers[static_cast<std::size_t>(index)];
}

int band_crossover_index(const api::PluginInfo& p, const BandValueOf& value_of, const std::string& key) {
    const Plan plan = plan_of(p, value_of);
    for (std::size_t i = 0; i < plan.crossovers.size(); ++i)
        if (plan.crossovers[i]->key == key) return static_cast<int>(i);
    return -1;
}

bool band_crossover_target(const api::PluginInfo& p, const BandValueOf& value_of, int index, double hz,
                           const api::PluginParam*& param, float& value) {
    const Plan plan = plan_of(p, value_of);
    if (index < 0 || static_cast<std::size_t>(index) >= plan.crossovers.size() || !std::isfinite(hz)) return false;
    const std::size_t i = static_cast<std::size_t>(index);
    param = plan.crossovers[i];
    value = static_cast<float>(clamp_crossover(values_of(plan, value_of), ranges_of(plan), i, hz));
    return true;
}

bool band_crossover_limit(const api::PluginInfo& p, const BandValueOf& value_of, int index, bool high, double& hz) {
    const Plan plan = plan_of(p, value_of);
    if (index < 0 || static_cast<std::size_t>(index) >= plan.crossovers.size()) return false;
    const HzRange r = crossover_limits(values_of(plan, value_of), ranges_of(plan), static_cast<std::size_t>(index));
    hz = high ? r.hi : r.lo;
    return true;
}

}  // namespace sonora::ui
