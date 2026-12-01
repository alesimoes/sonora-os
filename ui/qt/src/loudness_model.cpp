// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness_model.h"

#include <QVariantMap>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace sonora::ui {

namespace {

// The engine's "none yet": anything at or under this is not a measurement.
constexpr float kNone = -199.0f;

struct Preset {
    const char* name;
    double lufs;
    double ceiling_dbtp;   // the true-peak limit that goes with the target
    double tolerance_lu;
};

// The delivery targets engineers are handed: streaming services, podcasts,
// EBU R128 broadcast (Tech 3341, +-0.5 LU, -1 dBTP) and ATSC A/85 (+-2 LU,
// -2 dBTP).
constexpr Preset kPresets[] = {
    {"Streaming", -14.0, -1.0, 1.0},
    {"Podcast", -16.0, -1.0, 1.0},
    {"EBU R128", -23.0, -1.0, 0.5},
    {"ATSC A/85", -24.0, -2.0, 2.0},
};
constexpr int kPresetCount = static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0]));

QString signed_lu(double v) {
    return QString(v > 0 ? "+" : "") + QString::number(v, 'f', 1) + QStringLiteral(" LU");
}

}  // namespace

LoudnessModel::LoudnessModel(Resetter reset, Implemented implemented, QObject* parent)
    : QObject(parent), reset_(std::move(reset)), implemented_(std::move(implemented)) {}

QString LoudnessModel::level(float v) {
    if (!(v > kNone)) return QStringLiteral("—");
    return QString::number(static_cast<double>(v), 'f', 1);
}

void LoudnessModel::onFrame(const EngineFrame& f, bool alive) {
    if (demo_) return;
    // The history keeps its own clock: a sample every half second, whether or
    // not the numbers moved.
    if (!sampled_.isValid()) sampled_.start();
    if (sampled_.elapsed() >= kSamplePeriodMs) {
        sampled_.restart();
        addSample(alive ? f.master_loudness.momentary : -200.0f);
    }
    const LoudnessReading& n = alive ? f.master_loudness : LoudnessReading{};
    const bool same = alive == alive_ && std::memcmp(&n, &r_, sizeof(n)) == 0;
    if (same) return;
    alive_ = alive;
    r_ = n;
    // The stereo image rides in the same reading (state block layout 12).
    correlation_ = n.correlation;
    balance_lr_ = n.balance_lr_db;
    balance_ms_ = n.balance_ms_db;
    emit changed();
}

void LoudnessModel::addSample(float momentary) {
    history_.push_back(momentary > kNone ? momentary : -200.0f);
    while (static_cast<int>(history_.size()) > kHistoryCapacity) history_.pop_front();
    ++history_tick_;
    emit historyChanged();
}

QVariantList LoudnessModel::radarLevels(int periodSec, int cells) const {
    QVariantList out;
    if (cells <= 0 || periodSec <= 0) return out;
    const int total = std::min(periodSec * 1000 / kSamplePeriodMs, kHistoryCapacity);
    const int have = static_cast<int>(history_.size());
    for (int c = 0; c < cells; ++c) {
        // The window's samples [from, to), counted back from the newest.
        const int from = c * total / cells, to = (c + 1) * total / cells;
        double sum = 0.0;
        int n = 0;
        for (int back = from; back < to; ++back) {
            const int at = have - 1 - back;
            if (at < 0 || at >= have || !(history_[static_cast<std::size_t>(at)] > kNone)) continue;
            sum += static_cast<double>(history_[static_cast<std::size_t>(at)]);
            ++n;
        }
        out.prepend(n > 0 ? sum / n : -200.0);
    }
    return out;
}

double LoudnessModel::targetLufs() const {
    return preset_ >= 0 && preset_ < kPresetCount ? kPresets[preset_].lufs : -23.0;
}

double LoudnessModel::toleranceLu() const {
    return preset_ >= 0 && preset_ < kPresetCount ? kPresets[preset_].tolerance_lu : 1.0;
}

void LoudnessModel::setStereo(float correlation, float balance_lr_db, float balance_ms_db) {
    if (correlation == correlation_ && balance_lr_db == balance_lr_ && balance_ms_db == balance_ms_) return;
    correlation_ = correlation;
    balance_lr_ = balance_lr_db;
    balance_ms_ = balance_ms_db;
    emit changed();
}

void LoudnessModel::setScreenOpen(bool on) {
    if (screen_open_ == on) return;
    screen_open_ = on;
    emit screenChanged();
}

void LoudnessModel::setPanelOpen(bool on) {
    if (panel_open_ == on) return;
    panel_open_ = on;
    emit panelChanged();
}

QString LoudnessModel::rangeText() const {
    // LRA is 0 until the gate has passed enough blocks; with nothing
    // integrated yet it is not a measurement either.
    if (!(r_.integrated > kNone)) return QStringLiteral("—");
    return QString::number(static_cast<double>(r_.range_lu), 'f', 1);
}

bool LoudnessModel::truePeakOver() const {
    if (preset_ < 0 || !(r_.true_peak_max_db > kNone)) return false;
    return r_.true_peak_max_db > kPresets[preset_].ceiling_dbtp;
}

QString LoudnessModel::warning() const {
    if (r_.nonfinite == 0) return QString();
    return QStringLiteral("The meter replaced %1 invalid samples since its reset: "
                          "the signal is faulty, not silent.")
        .arg(r_.nonfinite);
}

QVariantList LoudnessModel::presets() const {
    QVariantList out;
    for (const Preset& p : kPresets) {
        QVariantMap m;
        m[QStringLiteral("name")] = QString::fromLatin1(p.name);
        m[QStringLiteral("lufs")] = p.lufs;
        m[QStringLiteral("label")] =
            QString::number(p.lufs, 'f', 0) + QStringLiteral(" LUFS");
        out << m;
    }
    return out;
}

void LoudnessModel::setPreset(int index) {
    if (index < -1 || index >= kPresetCount || index == preset_) return;
    preset_ = index;
    emit targetChanged();
    emit changed();
}

QString LoudnessModel::targetText() const {
    if (preset_ < 0) return QStringLiteral("No target");
    return QString::fromLatin1(kPresets[preset_].name) + QStringLiteral(" ") +
           QString::number(kPresets[preset_].lufs, 'f', 0) + QStringLiteral(" LUFS");
}

QString LoudnessModel::ceilingText() const {
    if (preset_ < 0) return QString();
    return QStringLiteral("ceiling ") + QString::number(kPresets[preset_].ceiling_dbtp, 'f', 0) +
           QStringLiteral(" dBTP");
}

int LoudnessModel::verdict() const {
    if (preset_ < 0 || !alive_ || !(r_.integrated > kNone)) return 0;
    const double d = static_cast<double>(r_.integrated) - kPresets[preset_].lufs;
    return std::fabs(d) <= kPresets[preset_].tolerance_lu ? 1 : 2;
}

QString LoudnessModel::deltaText() const {
    if (verdict() == 0) return QString();
    return signed_lu(static_cast<double>(r_.integrated) - kPresets[preset_].lufs);
}

bool LoudnessModel::canReset() const { return alive_ && (!implemented_ || implemented_()); }

void LoudnessModel::hold(const QString& why) {
    if (refusal_ == why) return;
    refusal_ = why;
    emit refusalChanged();
}

bool LoudnessModel::reset() {
    if (demo_) {
        demo_ = false;
        r_ = LoudnessReading{};
        emit changed();
        return true;
    }
    if (!alive_) {
        hold(QStringLiteral("The engine is not responding: the loudness was not reset."));
        return false;
    }
    if (implemented_ && !implemented_()) {
        hold(QStringLiteral("This engine cannot reset its meters (meters.reset): the "
                            "integrated loudness keeps counting."));
        return false;
    }
    if (!reset_ || !reset_(QStringLiteral("master"))) {
        hold(QStringLiteral("The reset was not sent: the integrated loudness keeps counting."));
        return false;
    }
    hold(QString());
    return true;
}

void LoudnessModel::sessionOpened() {
    demo_ = false;
    setPreset(-1);
    hold(QString());
    r_ = LoudnessReading{};
    history_.clear();
    ++history_tick_;
    emit historyChanged();
    emit changed();
}

void LoudnessModel::showDemo() {
    demo_ = true;
    alive_ = true;
    r_ = LoudnessReading{};
    r_.momentary = -21.8f;
    r_.short_term = -22.6f;
    r_.max_momentary = -17.9f;
    r_.max_short_term = -20.4f;
    r_.integrated = -23.2f;
    r_.range_lu = 6.4f;
    r_.true_peak_max_db = -2.3f;
    history_.clear();
    for (int i = 0; i < 360; ++i) {
        const double swell = -23.0 + 5.0 * std::sin(i * 0.11) + 2.5 * std::sin(i * 0.43);
        addSample(i < 40 ? -200.0f : static_cast<float>(swell));
    }
    correlation_ = 0.62f;
    balance_lr_ = 1.4f;
    balance_ms_ = -9.5f;
    preset_ = 2;
    panel_open_ = true;
    emit targetChanged();
    emit panelChanged();
    emit changed();
}

}  // namespace sonora::ui
