// SPDX-License-Identifier: GPL-3.0-or-later
//
// The names the loudness monitor window binds to (MonitorBinding.qml is the
// one place that spells them): the readings in LoudnessModel's words, the
// selector as strings, and the views' series as plain lists. Everything here
// is a view of the state loudness_monitor_model.cpp keeps; nothing is stored.
#include <QVariantMap>
#include <algorithm>
#include <cmath>

#include "loudness/loudness_monitor_model.h"

namespace sonora::ui {

namespace {

const char* kind_word(MonitorKind k) {
    switch (k) {
        case MonitorKind::Master: return "master";
        case MonitorKind::Bus: return "bus";
        case MonitorKind::Track: return "track";
        case MonitorKind::Off: break;
    }
    return "off";
}

}  // namespace

bool LoudnessMonitorModel::truePeakOver() const {
    return alive_ && r_.true_peak_max_db > LoudnessHistory::kNone &&
           static_cast<double>(r_.true_peak_max_db) > alarms_.thresholds().ceiling_dbtp;
}

QString LoudnessMonitorModel::targetText() const {
    if (!alarms_.thresholds().target_enabled) return QStringLiteral("No target");
    return QString::number(alarms_.thresholds().target_lufs, 'g', 4) + QStringLiteral(" LUFS");
}

int LoudnessMonitorModel::verdict() const {
    const AlarmThresholds& t = alarms_.thresholds();
    if (!t.target_enabled || !alive_ || !(r_.integrated > LoudnessHistory::kNone)) return 0;
    return std::fabs(static_cast<double>(r_.integrated) - t.target_lufs) <= t.tolerance_lu ? 1 : 2;
}

QString LoudnessMonitorModel::deltaText() const {
    if (verdict() == 0) return QString();
    const double d = static_cast<double>(r_.integrated) - alarms_.thresholds().target_lufs;
    return QString(d > 0 ? "+" : "") + QString::number(d, 'f', 1) + QStringLiteral(" LU");
}

QString LoudnessMonitorModel::sourceKind() const {
    return source_.active() ? QString::fromLatin1(kind_word(source_.wantedKind())) : QStringLiteral("off");
}

int LoudnessMonitorModel::sourceId() const {
    if (!source_.active() || source_.wantedKind() == MonitorKind::Master) return -1;
    return static_cast<int>(source_.wantedId());
}

QVariantList LoudnessMonitorModel::sources() const {
    QVariantList out;
    for (const QVariant& e : source_.entries()) {
        const QVariantMap in = e.toMap();
        QVariantMap m;
        m[QStringLiteral("kind")] = QString::fromLatin1(kind_word(static_cast<MonitorKind>(in[QStringLiteral("kind")].toInt())));
        m[QStringLiteral("id")] = in[QStringLiteral("kind")].toInt() == static_cast<int>(MonitorKind::Master)
                                      ? -1
                                      : in[QStringLiteral("id")].toInt();
        m[QStringLiteral("label")] = in[QStringLiteral("label")];
        out << m;
    }
    return out;
}

bool LoudnessMonitorModel::selectSource(const QString& kind, int id) {
    if (kind == QStringLiteral("master")) return source_.select(0);
    if (id < 0) return false;
    if (kind == QStringLiteral("bus")) return source_.selectStrip(static_cast<int>(MonitorKind::Bus), static_cast<qulonglong>(id));
    if (kind == QStringLiteral("track")) {
        return source_.selectStrip(static_cast<int>(MonitorKind::Track), static_cast<qulonglong>(id));
    }
    return false;
}

const LoudnessHistogram& LoudnessMonitorModel::histogramNow() const {
    if (histogram_tick_ != history_.tick()) {
        histogram_ = LoudnessHistogram::from(history_);
        histogram_tick_ = history_.tick();
    }
    return histogram_;
}

QVariantList LoudnessMonitorModel::histogramBins() const {
    QVariantList out;
    for (int c : histogramNow().counts()) out << c;
    return out;
}

const LoudnessMonitorModel::DynamicsView& LoudnessMonitorModel::dynamicsNow() const {
    if (dynamics_tick_ == history_.tick()) return dynamics_;
    constexpr int kCells = 600;
    // A minute of graph at least, then as much as the history holds, so a
    // short programme fills the width instead of hugging one side.
    const double have_sec = static_cast<double>(history_.size()) * LoudnessHistory::kPeriodMs / 1000.0;
    const int period = std::clamp(static_cast<int>(std::ceil(have_sec / 60.0)) * 60, 60, 1800);
    dynamics_.series = dynamics_series(history_, period, kCells);
    dynamics_.step_sec = static_cast<double>(period) / kCells;
    dynamics_tick_ = history_.tick();
    return dynamics_;
}

QVariantList LoudnessMonitorModel::dynamicsShortTerm() const {
    QVariantList out;
    for (float v : dynamicsNow().series.short_term) out << static_cast<double>(v);
    return out;
}

QVariantList LoudnessMonitorModel::dynamicsRange() const {
    QVariantList out;
    for (float v : dynamicsNow().series.range_lu) out << static_cast<double>(v);
    return out;
}

double LoudnessMonitorModel::dynamicsStepSec() const { return dynamicsNow().step_sec; }

}  // namespace sonora::ui
