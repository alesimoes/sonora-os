// SPDX-License-Identifier: GPL-3.0-or-later
#include "trim_view.h"

#include <QString>
#include <QStringList>
#include <QVariantList>

#include <algorithm>
#include <cmath>

#include "sonora/api/plugin_band_layout.h"
#include "sonora/api/plugin_trim_layout.h"
#include "trim_learn.h"
#include "trim_role.h"

namespace sonora::ui {

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }
QString k(const char* s) { return QString::fromLatin1(s); }

const api::PluginParam* find_param(const api::PluginInfo& p, const std::string& key) {
    for (const api::PluginParam& each : p.params)
        if (each.key == key) return &each;
    return nullptr;
}

const api::PluginMeterInfo* find_meter(const api::PluginInfo& p, const std::string& id) {
    if (id.empty()) return nullptr;
    for (const api::PluginMeterInfo& each : p.meters)
        if (each.id == id) return &each;
    return nullptr;
}

const api::PluginCurveInfo* find_curve(const api::PluginInfo& p, const std::string& id) {
    if (id.empty()) return nullptr;
    for (const api::PluginCurveInfo& each : p.curves)
        if (each.id == id) return &each;
    return nullptr;
}

const std::vector<float>* curve_of(const api::PluginTelemetry* f, const api::PluginCurveInfo* c) {
    if (f == nullptr || c == nullptr || c->slot >= f->curves.size()) return nullptr;
    return &f->curves[c->slot];
}

// One meter as the panel reads it. A value that was not published is not
// valid: the lamp and the readout show "no value", never a quiet zero.
QVariantMap meter_of(const api::PluginMeterInfo* m, const api::PluginTelemetry* f) {
    QVariantMap v;
    const bool valid = m != nullptr && f != nullptr && m->slot < f->meters.size() &&
                       (f->meter_mask & (1u << m->slot)) != 0 && std::isfinite(f->meters[m->slot]);
    v.insert(k("valid"), valid);
    v.insert(k("present"), m != nullptr);
    if (!valid) return v;
    const double value = static_cast<double>(f->meters[m->slot]);
    const double span = static_cast<double>(m->max) - static_cast<double>(m->min);
    v.insert(k("value"), value);
    v.insert(k("fraction"), span > 0.0 ? std::clamp((value - m->min) / span, 0.0, 1.0) : 0.0);
    return v;
}

// The step a choice reads now, 0 for one it cannot tell.
int step_of(const api::PluginParam& p, const TrimValueOf& value_of) {
    if (!value_of || p.labels.size() < 2) return 0;
    const double span = static_cast<double>(p.max) - static_cast<double>(p.min);
    const double step = span > 0.0 ? span / static_cast<double>(p.labels.size() - 1) : 1.0;
    return static_cast<int>((static_cast<double>(value_of(p)) - static_cast<double>(p.min)) / step + 0.5);
}

// True while the choice `key` reads the label `label`.
bool reads(const api::PluginInfo& p, const TrimValueOf& value_of, const char* key, const char* label) {
    const api::PluginParam* c = find_param(p, key);
    if (c == nullptr) return false;
    const int step = step_of(*c, value_of);
    return step >= 0 && step < static_cast<int>(c->labels.size()) && c->labels[static_cast<std::size_t>(step)] == label;
}

// The Range that holds the gain now: Match has one of its own.
const api::PluginParam* range_in_force(const api::PluginInfo& p, const TrimValueOf& value_of) {
    if (reads(p, value_of, "mode", "Match"))
        if (const api::PluginParam* r = find_param(p, "match_range")) return r;
    return find_param(p, p.layout.trim.range_param);
}

QVariantList floats(const std::vector<float>* v, std::size_t bars) {
    QVariantList out;
    if (v == nullptr) return out;
    for (std::size_t i = 0; i < bars && i < v->size(); ++i) {
        const float y = (*v)[i];
        out << static_cast<double>(std::isfinite(y) ? y : 0.0f);
    }
    return out;
}

// What the track is, for a plug-in with a choice called "role": the one in
// force, and the one the track's name suggests while none is.
QVariantMap role_view(const api::PluginInfo& p, const TrimInputs& in) {
    QVariantMap v;
    const api::PluginParam* role = find_param(p, "role");
    // Only Match works on a role's band, and not while Match band is Mix.
    const bool idle = (find_param(p, "mode") != nullptr && !reads(p, in.value_of, "mode", "Match")) ||
                      reads(p, in.value_of, "match_band", "Mix");
    const bool usable = !idle && role != nullptr && role->labels.size() > 1;
    v.insert(k("visible"), usable);
    if (!usable) return v;
    const int step = step_of(*role, in.value_of);
    QStringList labels;
    for (const std::string& each : role->labels) labels << q(each);
    const int suggested = step == 0 ? trim_role_for(in.track_name, role->labels) : -1;
    v.insert(k("key"), q(role->key));
    v.insert(k("step"), step);
    v.insert(k("labels"), labels);
    v.insert(k("suggested"), suggested);
    v.insert(k("suggestedName"), suggested > 0 ? labels[suggested] : QString());
    return v;
}

// Sat above this share of the bands lights the lamp at once; the warning
// text waits for the history.
constexpr double kLampFraction = 0.25;

}  // namespace

bool trim_layout_usable(const api::PluginInfo& p) {
    return p.layout.kind == static_cast<uint32_t>(api::PluginLayoutKind::BandTrim) &&
           api::trim_layout_problem(p).empty();
}

double trim_range_db(const api::PluginInfo& p, const TrimValueOf& value_of) {
    const api::PluginParam* r = range_in_force(p, value_of);
    return r != nullptr && value_of ? static_cast<double>(value_of(*r)) : 0.0;
}

bool trim_push_history(const api::PluginInfo& p, const TrimValueOf& value_of, const api::PluginTelemetry& frame,
                       TrimSatHistory& history) {
    if (!trim_layout_usable(p)) return false;
    const std::vector<float>* applied = curve_of(&frame, find_curve(p, p.layout.trim.applied_curve));
    if (applied == nullptr || applied->empty()) return false;
    history.push(*applied, trim_range_db(p, value_of));
    return true;
}

QVariantMap trim_view(const api::PluginInfo& p, const TrimInputs& in) {
    QVariantMap out;
    const bool usable = trim_layout_usable(p);
    out.insert(k("active"), usable);
    if (!usable) return out;
    const api::PluginTrimLayout& t = p.layout.trim;
    const std::size_t bars = t.bars;
    const api::PluginCurveInfo* applied_info = find_curve(p, t.applied_curve);
    const api::PluginCurveInfo* excess_info = find_curve(p, t.excess_curve);
    const api::PluginParam* range = range_in_force(p, in.value_of);
    const bool matching = reads(p, in.value_of, "mode", "Match");

    out.insert(k("bars"), static_cast<int>(bars));
    out.insert(k("live"), in.frame != nullptr);
    out.insert(k("range"), range != nullptr && in.value_of ? static_cast<double>(in.value_of(*range)) : 0.0);
    out.insert(k("rangeMax"), range != nullptr ? static_cast<double>(range->max) : 0.0);
    out.insert(k("applied"), floats(curve_of(in.frame, applied_info), bars));
    out.insert(k("excess"), floats(curve_of(in.frame, excess_info), bars));
    // Match applies up to its own range, past the declared curve's limit.
    double limit = applied_info != nullptr ? static_cast<double>(applied_info->y_max) : 0.0;
    if (matching && range != nullptr && in.value_of) limit = static_cast<double>(in.value_of(*range));
    out.insert(k("appliedLimit"), limit);
    out.insert(k("excessLimit"), excess_info != nullptr ? static_cast<double>(excess_info->y_max) : 0.0);

    QVariantList sustained;
    for (std::size_t i = 0; i < bars; ++i) sustained << (in.history != nullptr && in.history->bar_sustained(i));
    out.insert(k("sustained"), sustained);

    // Declared: the plug-in's own meter (Tonal Trim). Not declared (Finisher,
    // ADR-0356): the bands at Range, counted here from the applied curve.
    QVariantMap sat = meter_of(find_meter(p, t.sat_meter), in.frame);
    if (t.sat_meter.empty()) {
        const std::vector<float>* applied_now = curve_of(in.frame, applied_info);
        const double range_now = range != nullptr && in.value_of ? static_cast<double>(in.value_of(*range)) : 0.0;
        sat = QVariantMap();
        sat.insert(k("present"), true);
        sat.insert(k("valid"), applied_now != nullptr && !applied_now->empty());
        if (applied_now != nullptr && !applied_now->empty() && bars > 0) {
            const std::size_t held = trim_bars_at_range(*applied_now, range_now, bars);
            sat.insert(k("count"), static_cast<int>(held));
            sat.insert(k("value"), 100.0 * static_cast<double>(held) / static_cast<double>(bars));
            sat.insert(k("fraction"), static_cast<double>(held) / static_cast<double>(bars));
            sat.insert(k("text"), q(trim_at_range_text(held, bars)));
        }
    }
    const QVariantMap rms = meter_of(find_meter(p, t.rms_meter), in.frame);
    const api::PluginMeterInfo* rms_info = find_meter(p, t.rms_meter);
    QVariantMap meters;
    meters.insert(k("in"), meter_of(find_meter(p, "in"), in.frame));
    meters.insert(k("out"), meter_of(find_meter(p, "out"), in.frame));
    QVariantMap sat_out = sat;
    sat_out.insert(k("lamp"), sat.value(k("valid")).toBool() && sat.value(k("fraction")).toDouble() >= kLampFraction);
    meters.insert(k("sat"), sat_out);
    meters.insert(k("rms"), rms);
    const api::PluginMeterInfo* ab_info = find_meter(p, "ab_comp");
    const QVariantMap ab = meter_of(ab_info, in.frame);
    meters.insert(k("abComp"), ab);
    out.insert(k("meters"), meters);

    QString readout;
    if (rms.value(k("valid")).toBool() && rms_info != nullptr)
        readout = q(trim_rms_text(rms.value(k("value")).toDouble()));
    const bool told_rms = rms.value(k("valid")).toBool();
    const double rms_value = rms.value(k("value")).toDouble();
    // Below 0 it is how far Learn is, not a trim.
    out.insert(k("readout"), told_rms && rms_value < 0.0 ? QString() : readout);
    out.insert(k("learn"), trim_learn_view(p, in.value_of, told_rms ? &rms_value : nullptr));
    out.insert(k("abText"), ab.value(k("valid")).toBool() ? q(trim_ab_text(ab.value(k("value")).toDouble())) : QString());

    const std::size_t held = in.history != nullptr ? in.history->sustained() : 0;
    const bool can_raise = range != nullptr && in.value_of && static_cast<double>(in.value_of(*range)) < range->max;
    QVariantMap warning;
    warning.insert(k("on"), held >= kTrimWarnBands);
    warning.insert(k("text"), held >= kTrimWarnBands ? q(trim_warning_text(held, bars, can_raise, matching)) : QString());
    out.insert(k("warning"), warning);

    out.insert(k("role"), role_view(p, in));
    const api::PluginParam* match = find_param(p, "match");
    out.insert(k("levelMatched"), match != nullptr && in.value_of && in.value_of(*match) > 0.5f);

    // Not a passing state: the text stands as long as the reference does.
    const QVariantMap low = meter_of(find_meter(p, "ref_low"), in.frame);
    const QVariantMap high = meter_of(find_meter(p, "ref_high"), in.frame);
    const bool told = low.value(k("valid")).toBool() && high.value(k("valid")).toBool();
    out.insert(k("coverText"),
               told ? q(trim_cover_text(low.value(k("value")).toDouble(), high.value(k("value")).toDouble())) : QString());

    QVariantMap file;
    file.insert(k("visible"), in.file != nullptr);
    file.insert(k("slot"), q(t.target_slot));
    file.insert(k("busy"), in.file_busy);
    file.insert(k("error"), q(in.file_error));
    // The parameter that puts the file in use: a choice named like the slot
    // with a "File" step. A file loaded while it reads Neutral changes
    // nothing that is heard, which looked like a file that would not open.
    const api::PluginParam* select = find_param(p, t.target_slot);
    int select_step = -1;
    if (select != nullptr)
        for (std::size_t i = 0; i < select->labels.size(); ++i)
            if (select->labels[i] == "File") select_step = static_cast<int>(i);
    const bool selectable = select_step >= 0 && select->labels.size() > 1;
    bool selected = true;
    if (selectable && in.value_of) {
        const double span = static_cast<double>(select->max) - static_cast<double>(select->min);
        const double step = span > 0.0 ? span / static_cast<double>(select->labels.size() - 1) : 1.0;
        const double at = (static_cast<double>(in.value_of(*select)) - static_cast<double>(select->min)) / step;
        selected = static_cast<int>(at + 0.5) == select_step;
    }
    file.insert(k("selectKey"), selectable ? q(select->key) : QString());
    file.insert(k("selectStep"), selectable ? select_step : 0);
    file.insert(k("selected"), selected);
    if (in.file != nullptr) {
        file.insert(k("name"), q(in.file->name));
        file.insert(k("path"), q(in.file->path));
        const std::size_t cut = in.file->path.find_last_of("/\\");
        file.insert(k("base"), q(cut == std::string::npos ? in.file->path : in.file->path.substr(cut + 1)));
        QStringList ext;
        for (const std::string& e : in.file->extensions) ext << q(e);
        file.insert(k("extensions"), ext);
    }
    out.insert(k("file"), file);
    return out;
}

}  // namespace sonora::ui
