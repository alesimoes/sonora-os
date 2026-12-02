// SPDX-License-Identifier: GPL-3.0-or-later
#include "loudness/loudness_monitor_model.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sonora::ui {

namespace {

constexpr float kNone = LoudnessHistory::kNone;
const QString kDash = QStringLiteral("—");

QString signed_db(double v) {
    return QString(v > 0.05 ? "+" : "") + QString::number(v, 'f', 1) + QStringLiteral(" dB");
}

}  // namespace

LoudnessMonitorModel::LoudnessMonitorModel(Hooks hooks, QObject* parent)
    : QObject(parent),
      hooks_(std::move(hooks)),
      source_(hooks_.send_source, this),
      scope_(hooks_.fetch_scope),
      alarms_(hooks_.clock_ms, hooks_.store) {
    connect(&source_, &MonitorSourceModel::refusalChanged, this, &LoudnessMonitorModel::refusalChanged);
    connect(&source_, &MonitorSourceModel::currentChanged, this, &LoudnessMonitorModel::sourceChanged);
    connect(&source_, &MonitorSourceModel::entriesChanged, this, &LoudnessMonitorModel::sourceChanged);
    // Anything a view draws from bumps one counter, so a view that only needs
    // "repaint" binds to it.
    auto bump = [this]() {
        ++tick_;
        emit tickChanged();
    };
    connect(this, &LoudnessMonitorModel::scopeChanged, this, bump);
    connect(this, &LoudnessMonitorModel::historyChanged, this, bump);
    connect(this, &LoudnessMonitorModel::alarmsChanged, this, bump);
    connect(this, &LoudnessMonitorModel::figuresChanged, this, bump);
}

QString LoudnessMonitorModel::level(float v) {
    if (!(v > kNone)) return kDash;
    return QString::number(static_cast<double>(v), 'f', 1);
}

QString LoudnessMonitorModel::rangeText() const {
    // The range is 0 until the gate has passed enough blocks.
    if (!(r_.integrated > kNone)) return kDash;
    return QString::number(static_cast<double>(r_.range_lu), 'f', 1);
}

QString LoudnessMonitorModel::correlationText() const {
    if (!corr_.valid()) return kDash;
    const double c = static_cast<double>(corr_.value());
    return QString(c > 0.005 ? "+" : "") + QString::number(c, 'f', 2);
}

QString LoudnessMonitorModel::balanceLrText() const {
    // The balance reads 0 when there is none, so the correlation says whether
    // the engine measured a stereo image at all.
    if (!corr_.valid()) return kDash;
    return signed_db(static_cast<double>(r_.balance_lr_db));
}

QString LoudnessMonitorModel::balanceMsText() const {
    if (!(r_.balance_ms_db > kNone)) return kDash;
    return signed_db(static_cast<double>(r_.balance_ms_db));
}

bool LoudnessMonitorModel::confirmed() const { return confirmed_; }

QString LoudnessMonitorModel::refusal() const {
    return own_refusal_.isEmpty() ? source_.refusal() : own_refusal_;
}

void LoudnessMonitorModel::holdOwn(const QString& why) {
    if (own_refusal_ == why) return;
    own_refusal_ = why;
    emit refusalChanged();
}

void LoudnessMonitorModel::clearRefusal() {
    holdOwn(QString());
    source_.clearRefusal();
}

void LoudnessMonitorModel::setTrackNames(const QStringList& names) {
    if (names == track_names_) return;
    track_names_ = names;
    strips_synced_ = false;
}

void LoudnessMonitorModel::syncStrips(std::size_t bus_count) {
    if (strips_synced_ && bus_count == bus_count_) return;
    bus_count_ = bus_count;
    strips_synced_ = true;
    std::vector<StripEntry> strips;
    strips.reserve(bus_count + static_cast<std::size_t>(track_names_.size()));
    for (std::size_t i = 0; i < bus_count; ++i) {
        strips.push_back({MonitorKind::Bus, i, QStringLiteral("Bus %1").arg(i + 1)});
    }
    for (qsizetype i = 0; i < track_names_.size(); ++i) {
        strips.push_back({MonitorKind::Track, static_cast<uint64_t>(i), track_names_.at(i)});
    }
    source_.syncStrips(strips);
}

void LoudnessMonitorModel::clearAnalysis() {
    gonio_.clear();
    corr_.clear();
    history_.clear();
    sample_acc_ms_ = 0;
    alarms_.reset();
    decaying_ = false;
    ++scope_tick_;
    emit scopeChanged();
    emit historyChanged();
    emit alarmsChanged();
}

void LoudnessMonitorModel::setOpen(bool on) {
    if (open_ == on) return;
    open_ = on;
    if (on) {
        last_ms_ = -1;
        activate_pending_ = !source_.activate();
        emit figuresChanged();   // canReset
    } else {
        activate_pending_ = false;
        source_.deactivate();
        clearAnalysis();
        r_ = LoudnessReading{};
        emit figuresChanged();
    }
    emit openChanged();
}

void LoudnessMonitorModel::sessionOpened() {
    source_.sessionOpened();
    holdOwn(QString());
    track_names_.clear();
    strips_synced_ = false;
    r_ = LoudnessReading{};
    clearAnalysis();
    activate_pending_ = open_;
    emit figuresChanged();
}

void LoudnessMonitorModel::feedScope(int dt_ms) {
    scope_.poll(alive_);
    if (scope_.generationChanged()) {
        // A new source: nothing of the old figure, trace or history stays.
        clearAnalysis();
    }
    const std::size_t fresh = scope_.fresh();
    if (fresh > 0) {
        const std::vector<ScopePair>& p = scope_.pairs();
        gonio_.add(p.data() + (p.size() - fresh), fresh);
        decaying_ = true;
    }
    gonio_.advance(dt_ms);
    if (fresh > 0 || decaying_) {
        if (fresh == 0 && gonio_.visibleCount() == 0) decaying_ = false;
        ++scope_tick_;
        emit scopeChanged();
    }
}

void LoudnessMonitorModel::sampleHistory(int dt_ms, const LoudnessReading& r) {
    sample_acc_ms_ += dt_ms;
    if (sample_acc_ms_ < LoudnessHistory::kPeriodMs) return;
    sample_acc_ms_ %= LoudnessHistory::kPeriodMs;
    HistorySample s;
    s.momentary = r.momentary;
    s.short_term = r.short_term;
    s.range_lu = r.range_lu;
    s.integrated = r.integrated;
    history_.push(s);
    emit historyChanged();
}

void LoudnessMonitorModel::onFrame(const EngineFrame& f, bool alive) {
    const int64_t now = hooks_.clock_ms ? hooks_.clock_ms() : 0;
    const int dt = last_ms_ < 0 ? 0 : static_cast<int>(std::clamp<int64_t>(now - last_ms_, 0, 1000));
    last_ms_ = now;
    const bool was_alive = alive_;
    alive_ = alive;
    source_.setAlive(alive);
    syncStrips(f.buses.size());
    if (was_alive && !alive) {
        // A restarted engine starts with its tap Off: ask again when it is back.
        source_.engineLost();
        activate_pending_ = open_;
    }
    if (!open_) return;   // closed: the tap is off and nothing is measured
    if (alive && activate_pending_) activate_pending_ = !source_.activate();

    const LoudnessReading r = alive ? f.monitor_tap : LoudnessReading{};
    feedScope(dt);
    const float before = corr_.value();
    corr_.update(r.correlation, dt);
    if (corr_.steps() != last_trace_steps_) {
        last_trace_steps_ = corr_.steps();
        emit historyChanged();
    }
    sampleHistory(dt, r);

    const bool now_confirmed = alive && source_.active() && !scope_.stale() &&
                               scope_.kind() == source_.wantedKind() &&
                               (scope_.kind() == MonitorKind::Master || scope_.sourceId() == source_.wantedId());
    const bool moved = std::memcmp(&r, &r_, sizeof(r)) != 0 || was_alive != alive ||
                       corr_.value() != before || now_confirmed != confirmed_;
    r_ = r;
    confirmed_ = now_confirmed;
    if (moved) emit figuresChanged();

    const AlarmState prev = alarms_.state();
    alarms_.update({alive, r.integrated, r.true_peak_max_db, corr_.value()});
    if (!(alarms_.state() == prev)) emit alarmsChanged();
}

void LoudnessMonitorModel::setAutoScale(bool on) {
    if (gonio_.autoScale() == on) return;
    gonio_.setAutoScale(on);
    emit scopeSettingsChanged();
}

void LoudnessMonitorModel::setPersistenceMs(int ms) {
    ms = std::clamp(ms, 20, 4000);
    if (gonio_.persistenceMs() == ms) return;
    gonio_.setPersistenceMs(ms);
    emit scopeSettingsChanged();
}

QVector<float> LoudnessMonitorModel::scopeDots() const {
    std::vector<GonioDot> dots;
    gonio_.fill(dots);
    QVector<float> out;
    out.reserve(static_cast<qsizetype>(dots.size()) * 3);
    for (const GonioDot& d : dots) out << d.x << d.y << d.level;
    return out;
}

QVariantList LoudnessMonitorModel::correlationTrace() const {
    QVariantList out;
    for (float v : corr_.history()) out << static_cast<double>(v);
    return out;
}

QVariantMap LoudnessMonitorModel::histogram() {
    const LoudnessHistogram& h = histogramNow();
    QVariantList counts;
    for (int c : h.counts()) counts << c;
    const AlarmThresholds& t = alarms_.thresholds();
    QVariantMap m;
    m[QStringLiteral("counts")] = counts;
    m[QStringLiteral("total")] = h.total();
    m[QStringLiteral("maxCount")] = h.maxCount();
    m[QStringLiteral("mode")] = static_cast<double>(h.modeLufs());
    m[QStringLiteral("firstBinLufs")] = static_cast<double>(LoudnessHistogram::kMinLufs);
    m[QStringLiteral("binLu")] = static_cast<double>(LoudnessHistogram::kBinLu);
    m[QStringLiteral("inTolerance")] =
        h.fractionBetween(static_cast<float>(t.target_lufs - t.tolerance_lu),
                                   static_cast<float>(t.target_lufs + t.tolerance_lu));
    return m;
}

QVariantMap LoudnessMonitorModel::dynamics(int periodSec, int cells) const {
    const DynamicsSeries d = dynamics_series(history_, periodSec, cells);
    QVariantList st, lra;
    for (float v : d.short_term) st << static_cast<double>(v);
    for (float v : d.range_lu) lra << static_cast<double>(v);
    QVariantMap m;
    m[QStringLiteral("shortTerm")] = st;
    m[QStringLiteral("rangeLu")] = lra;
    m[QStringLiteral("low")] = static_cast<double>(d.low);
    m[QStringLiteral("high")] = static_cast<double>(d.high);
    m[QStringLiteral("any")] = d.any();
    return m;
}

void LoudnessMonitorModel::editThresholds(const std::function<void(AlarmThresholds&)>& edit) {
    AlarmThresholds t = alarms_.thresholds();
    edit(t);
    alarms_.setThresholds(t);
    emit thresholdsChanged();
    emit figuresChanged();   // the verdict and the target text read them
}

void LoudnessMonitorModel::setTargetEnabled(bool on) {
    editThresholds([on](AlarmThresholds& t) { t.target_enabled = on; });
}
void LoudnessMonitorModel::setTargetLufs(double v) {
    editThresholds([v](AlarmThresholds& t) { t.target_lufs = v; });
}
void LoudnessMonitorModel::setToleranceLu(double v) {
    editThresholds([v](AlarmThresholds& t) { t.tolerance_lu = v; });
}
void LoudnessMonitorModel::setCeilingDbtp(double v) {
    editThresholds([v](AlarmThresholds& t) { t.ceiling_dbtp = v; });
}
void LoudnessMonitorModel::setCorrelationMin(double v) {
    editThresholds([v](AlarmThresholds& t) { t.correlation_min = std::clamp(v, -1.0, 1.0); });
}
void LoudnessMonitorModel::setCorrelationHoldSec(double v) {
    editThresholds([v](AlarmThresholds& t) { t.correlation_hold_ms = static_cast<int>(std::lround(v * 1000.0)); });
}

void LoudnessMonitorModel::onCommandReply(const std::string& command, bool ok, const std::string& message) {
    if (ok) return;
    // The engine's words, kept on the window: "no such strip" is not a flash.
    const QString what = command == "loudness.monitor.reset" ? QStringLiteral("The loudness monitor was not reset")
                                                           : QStringLiteral("The loudness monitor source was not changed");
    holdOwn(what + QStringLiteral(": ") + QString::fromStdString(message));
}

bool LoudnessMonitorModel::reset() {
    if (!alive_) {
        holdOwn(QStringLiteral("The engine is not responding: the loudness monitor was not reset."));
        return false;
    }
    if (!hooks_.send_reset || hooks_.send_reset() == 0) {
        holdOwn(QStringLiteral("The reset was not sent: the monitor keeps counting."));
        return false;
    }
    holdOwn(QString());
    clearAnalysis();
    r_ = LoudnessReading{};
    emit figuresChanged();
    return true;
}

}  // namespace sonora::ui
