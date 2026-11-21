// SPDX-License-Identifier: GPL-3.0-or-later
#include "insert_panel_lists.h"

#include <QString>

#include <algorithm>

namespace sonora::ui {

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

bool names_meter(const api::PluginInfo& p, const std::string& id) {
    return std::find(p.layout.gr_meters.begin(), p.layout.gr_meters.end(), id) != p.layout.gr_meters.end();
}

}  // namespace

QVariantList panel_meter_list(const api::PluginInfo& p, bool skip_banded) {
    QVariantList meters;
    for (const api::PluginMeterInfo& each : p.meters) {
        if (skip_banded && names_meter(p, each.id)) continue;
        QVariantMap m;
        m.insert(QStringLiteral("id"), q(each.id));
        m.insert(QStringLiteral("name"), q(each.name));
        m.insert(QStringLiteral("unit"), q(each.unit));
        const char* kind = "other";
        switch (static_cast<api::PluginMeterKind>(each.kind)) {
            case api::PluginMeterKind::GainReduction: kind = "gain_reduction"; break;
            case api::PluginMeterKind::InputLevel: kind = "input"; break;
            case api::PluginMeterKind::OutputLevel: kind = "output"; break;
            case api::PluginMeterKind::Other: break;
        }
        m.insert(QStringLiteral("kind"), QLatin1String(kind));
        m.insert(QStringLiteral("min"), static_cast<qreal>(each.min));
        m.insert(QStringLiteral("max"), static_cast<qreal>(each.max));
        // api::MeterChannel as its number (0 unspecified, 1 mono, 2 left,
        // 3 right): the panel groups level meters by it (ADR-0298).
        m.insert(QStringLiteral("channel"), static_cast<int>(each.channel));
        meters << m;
    }
    return meters;
}

QVariantList panel_curve_list(const api::PluginInfo& p, bool skip_banded) {
    QVariantList curves;
    for (const api::PluginCurveInfo& each : p.curves) {
        if (skip_banded && each.id == p.layout.curve) continue;
        QVariantMap m;
        m.insert(QStringLiteral("id"), q(each.id));
        m.insert(QStringLiteral("name"), q(each.name));
        m.insert(QStringLiteral("xUnit"), q(each.x_unit));
        m.insert(QStringLiteral("yUnit"), q(each.y_unit));
        m.insert(QStringLiteral("xLog"), each.x_log);
        m.insert(QStringLiteral("xMin"), static_cast<qreal>(each.x_min));
        m.insert(QStringLiteral("xMax"), static_cast<qreal>(each.x_max));
        m.insert(QStringLiteral("yMin"), static_cast<qreal>(each.y_min));
        m.insert(QStringLiteral("yMax"), static_cast<qreal>(each.y_max));
        m.insert(QStringLiteral("points"), static_cast<int>(each.points));
        curves << m;
    }
    return curves;
}

}  // namespace sonora::ui
