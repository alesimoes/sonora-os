// SPDX-License-Identifier: GPL-3.0-or-later
//
// The banded panel's side of the insert model (ADR-0308): the view it
// publishes and the gestures on the crossovers. The limits between
// neighbouring crossovers are decided here, once, so a drag, a key, the wheel
// and a typed value cannot disagree; the plug-in clamps again on read.
#include <QString>

#include <cmath>

#include "band_text.h"
#include "band_view.h"
#include "insert_model.h"

namespace sonora::ui {

namespace {

constexpr double kSameHz = 1e-4;   // relative: a typed value on the limit is on it

}  // namespace

void InsertModel::refreshBands(const QVariantList& params) {
    QVariantMap v;
    const api::PluginInfo* p = panel_insert_ == kNoId ? nullptr : ctl_.plugin_of(panel_insert_);
    if (p != nullptr) v = band_view(*p, params, [this](const api::PluginParam& each) { return valueOf(each); });
    const QVariantList globals = v.take(QStringLiteral("globals")).toList();
    if (globals != panel_band_globals_) {
        panel_band_globals_ = globals;
        emit bandGlobalsChanged();
    }
    if (v == panel_bands_) return;
    panel_bands_ = v;
    emit bandsChanged();
}

bool InsertModel::setCrossover(int index, double hz, bool end_gesture) {
    if (panel_insert_ == kNoId) return false;
    const api::PluginInfo* p = ctl_.plugin_of(panel_insert_);
    if (p == nullptr) return false;
    const api::PluginParam* param = nullptr;
    float value = 0.0f;
    const BandValueOf of = [this](const api::PluginParam& each) { return valueOf(each); };
    if (!band_crossover_target(*p, of, index, hz, param, value)) return false;
    if (std::fabs(static_cast<double>(value) - static_cast<double>(valueOf(*param))) <= kSameHz * value) return true;
    std::string why;
    bool ok = ctl_.param_set(panel_insert_, param->key, value, why);
    if (ok && end_gesture) ok = ctl_.param_end(why);
    // A move in a gesture is recorded when the gesture ends; only a refusal
    // is reported at once.
    if (!ok || end_gesture) report(ok, why);
    refreshPanel();
    return ok;
}

int InsertModel::crossoverIndex(const api::PluginInfo& plugin, const std::string& key) const {
    return band_crossover_index(plugin, [this](const api::PluginParam& each) { return valueOf(each); }, key);
}

void InsertModel::bandCrossoverSet(int index, qreal hz) { setCrossover(index, hz, false); }

void InsertModel::bandCrossoverStep(int index, qreal octaves) {
    const api::PluginInfo* p = panel_insert_ == kNoId ? nullptr : ctl_.plugin_of(panel_insert_);
    if (p == nullptr) return;
    const api::PluginParam* param = band_crossover_param(
        *p, [this](const api::PluginParam& each) { return valueOf(each); }, index);
    if (param == nullptr) return;
    setCrossover(index, static_cast<double>(valueOf(*param)) * std::pow(2.0, octaves), true);
}

void InsertModel::bandCrossoverLimit(int index, bool high) {
    const api::PluginInfo* p = panel_insert_ == kNoId ? nullptr : ctl_.plugin_of(panel_insert_);
    double hz = 0.0;
    if (p != nullptr && band_crossover_limit(*p, [this](const api::PluginParam& each) { return valueOf(each); },
                                             index, high, hz))
        setCrossover(index, hz, true);
}

void InsertModel::bandCrossoverReset(int index) {
    const api::PluginInfo* p = panel_insert_ == kNoId ? nullptr : ctl_.plugin_of(panel_insert_);
    if (p == nullptr) return;
    const api::PluginParam* param = band_crossover_param(
        *p, [this](const api::PluginParam& each) { return valueOf(each); }, index);
    if (param != nullptr) setCrossover(index, static_cast<double>(param->default_value), true);
}

QString InsertModel::bandCrossoverType(int index, const QString& text) {
    const api::PluginInfo* p = panel_insert_ == kNoId ? nullptr : ctl_.plugin_of(panel_insert_);
    if (p == nullptr) return QStringLiteral("No insert is open.");
    const BandValueOf of = [this](const api::PluginParam& each) { return valueOf(each); };
    const api::PluginParam* param = nullptr;
    float value = 0.0f;
    double hz = 0.0;
    if (!parse_band_hz(text.toStdString(), hz)) {
        return QStringLiteral("Type a frequency such as 150, 1.2k or 1200 Hz.");
    }
    if (!band_crossover_target(*p, of, index, hz, param, value)) return QStringLiteral("No such crossover.");
    // A value past what this crossover may take is refused, not bent to the
    // nearest one: the operator would read the pill as what they typed.
    if (std::fabs(static_cast<double>(value) - hz) > kSameHz * hz) {
        double lo = 0.0, hi = 0.0;
        band_crossover_limit(*p, of, index, false, lo);
        band_crossover_limit(*p, of, index, true, hi);
        return QStringLiteral("Out of reach: %1 to %2 here.")
            .arg(QString::fromStdString(band_hz_text(lo)), QString::fromStdString(band_hz_text(hi)));
    }
    return setCrossover(index, hz, true) ? QString() : QStringLiteral("The engine did not take it.");
}

}  // namespace sonora::ui
