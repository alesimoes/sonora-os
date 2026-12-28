// SPDX-License-Identifier: GPL-3.0-or-later
//
// InsertModel's telemetry (ADR-0057): the frames a plug-in publishes, and
// what the panel reads of them (meter values, curves, whether data stopped).
#include "insert_model.h"

#include <QLocale>
#include <algorithm>
#include <chrono>

#include "band_view.h"
#include "insert_model_detail.h"
#include "insert_panel_lists.h"
#include "pdc_text.h"
#include "plugin_faceplate.h"
#include "plugin_groups.h"
#include "session_model.h"

namespace sonora::ui {

using namespace model;

void InsertModel::onTelemetry(const api::PluginTelemetry& t) {
    const uint64_t now = now_ns_ ? now_ns_()
                                 : static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                             std::chrono::steady_clock::now().time_since_epoch())
                                                             .count());
    if (!ctl_.set_telemetry(t, now)) return;
    if (unit_inserts_.count(t.insert) != 0) refreshStripUnits();
    if (t.insert == panel_insert_) {
        refreshTelemetry();
        refreshTrim(true);
    }
}

void InsertModel::refreshTelemetry() {
    QVariantMap meter_values, curve_data;
    QString state = QStringLiteral("none");
    const api::PluginTelemetry* graph_frame = nullptr;
    const api::PluginInfo* p = panel_insert_ == kNoId ? nullptr : ctl_.plugin_of(panel_insert_);
    if (p != nullptr && (!p->meters.empty() || !p->curves.empty())) {
        const uint64_t now = now_ns_ ? now_ns_()
                                     : static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                                 std::chrono::steady_clock::now().time_since_epoch())
                                                                 .count());
        bool ever = false;
        const api::PluginTelemetry* f = ctl_.telemetry(panel_insert_, now, &ever);
        graph_frame = f;
        state = f != nullptr ? QStringLiteral("live") : ever ? QStringLiteral("stopped") : QStringLiteral("waiting");
        for (std::size_t i = 0; i < p->meters.size(); ++i) {
            const api::PluginMeterInfo& info = p->meters[i];
            QVariantMap v;
            const bool valid = f != nullptr && i < f->meters.size() && (f->meter_mask & (1u << i)) != 0;
            v.insert(QStringLiteral("valid"), valid);
            if (valid) {
                const float value = f->meters[i];
                const float span = info.max - info.min;
                const float fraction = span > 0.0f ? std::clamp((value - info.min) / span, 0.0f, 1.0f) : 0.0f;
                v.insert(QStringLiteral("value"), static_cast<qreal>(value));
                v.insert(QStringLiteral("fraction"), static_cast<qreal>(fraction));
                // A plug-in says "no reading" with a value its own range does not hold
                // (AS Imager on a mono track, imager.h kNoCorrelation).
                v.insert(QStringLiteral("inRange"), value >= info.min && value <= info.max);
                v.insert(QStringLiteral("text"),
                         QStringLiteral("%1 %2").arg(QLocale::c().toString(static_cast<double>(value), 'f', 1), q(info.unit)).trimmed());
            }
            meter_values.insert(q(info.id), v);
        }
        for (std::size_t i = 0; i < p->curves.size(); ++i) {
            QVariantList points;
            if (f != nullptr && i < f->curves.size()) {
                for (float y : f->curves[i]) points << static_cast<qreal>(y);
            }
            curve_data.insert(q(p->curves[i].id), points);
        }
    }
    const bool graph_moved = refreshGraphData(graph_frame, p);
    if (!graph_moved && meter_values == meter_values_ && curve_data == curve_data_ && state == telemetry_state_) return;
    meter_values_ = meter_values;
    curve_data_ = curve_data;
    telemetry_state_ = state;
    emit telemetryChanged();
}

}  // namespace sonora::ui
