// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Loudness for QML (ADR-0354): the one object LoudnessMonitorWindow.qml
// binds to. It takes the shell's frame at the state rate and keeps what the
// monitor draws: the goniometer's dots, the correlation needle and trace, the
// source's loudness figures, the history behind the histogram and the dynamics
// graph, and the alarms. The analysis is the interface's (UI-only, ADR-0354
// section 6); the readings are the engine's monitor tap and its scope ring.
//
// The window being open IS the tap being on: opening sends the wanted source,
// closing sends Off, and while closed nothing here is computed.
//
// With the engine gone the figures say "-" and the dots fade out; no alarm is
// lit. A refusal (a source or a reset that could not be sent) is held in
// `refusal` until the next success: the operator must see it.
#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "engine_adapter.h"
#include "loudness/correlation_ballistics.h"
#include "loudness/dynamics_history.h"
#include "loudness/goniometer_geometry.h"
#include "loudness/loudness_alarms.h"
#include "loudness/loudness_histogram.h"
#include "loudness/loudness_history.h"
#include "loudness/monitor_source_model.h"
#include "loudness/scope_reader.h"

namespace sonora::ui {

class LoudnessMonitorModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(sonora::ui::MonitorSourceModel* source READ source CONSTANT)
    // The Reference view (ADR-0419, balance_model.h), set before the window
    // exists; null where it is not wired.
    Q_PROPERTY(QObject* reference READ reference CONSTANT)
    // The window is open: the engine's tap is on.
    Q_PROPERTY(bool open READ open WRITE setOpen NOTIFY openChanged)
    Q_PROPERTY(bool alive READ alive NOTIFY figuresChanged)
    // The engine confirms listening to the strip the selector shows.
    Q_PROPERTY(bool confirmed READ confirmed NOTIFY figuresChanged)

    // The goniometer: the C++ item reads goniometer() / scopeDots() when
    // scopeTick changes.
    Q_PROPERTY(int scopeTick READ scopeTick NOTIFY scopeChanged)
    Q_PROPERTY(int dotCount READ dotCount NOTIFY scopeChanged)
    Q_PROPERTY(double scopeGain READ scopeGain NOTIFY scopeChanged)
    Q_PROPERTY(bool scopeStale READ scopeStale NOTIFY scopeChanged)
    Q_PROPERTY(bool autoScale READ autoScale WRITE setAutoScale NOTIFY scopeSettingsChanged)
    Q_PROPERTY(int persistenceMs READ persistenceMs WRITE setPersistenceMs NOTIFY scopeSettingsChanged)

    // Numbers: LUFS / dBTP, -200 for none (and while the engine is gone).
    Q_PROPERTY(double momentary READ momentary NOTIFY figuresChanged)
    Q_PROPERTY(double shortTerm READ shortTerm NOTIFY figuresChanged)
    Q_PROPERTY(double integrated READ integrated NOTIFY figuresChanged)
    Q_PROPERTY(double rangeLu READ rangeLu NOTIFY figuresChanged)
    Q_PROPERTY(double truePeak READ truePeak NOTIFY figuresChanged)
    // Texts: one decimal, or an em dash for none.
    Q_PROPERTY(QString momentaryText READ momentaryText NOTIFY figuresChanged)
    Q_PROPERTY(QString shortTermText READ shortTermText NOTIFY figuresChanged)
    Q_PROPERTY(QString integratedText READ integratedText NOTIFY figuresChanged)
    Q_PROPERTY(QString rangeText READ rangeText NOTIFY figuresChanged)
    Q_PROPERTY(QString truePeakText READ truePeakText NOTIFY figuresChanged)
    Q_PROPERTY(QString maxMomentaryText READ maxMomentaryText NOTIFY figuresChanged)
    Q_PROPERTY(QString maxShortTermText READ maxShortTermText NOTIFY figuresChanged)

    // The stereo image: the needle is the smoothed correlation (-1..+1, 2 =
    // none), the balances are the engine's.
    Q_PROPERTY(double correlation READ correlation NOTIFY figuresChanged)
    Q_PROPERTY(bool correlationValid READ correlationValid NOTIFY figuresChanged)
    Q_PROPERTY(QString correlationText READ correlationText NOTIFY figuresChanged)
    Q_PROPERTY(double balanceLr READ balanceLr NOTIFY figuresChanged)
    Q_PROPERTY(double balanceMs READ balanceMs NOTIFY figuresChanged)
    Q_PROPERTY(QString balanceLrText READ balanceLrText NOTIFY figuresChanged)
    Q_PROPERTY(QString balanceMsText READ balanceMsText NOTIFY figuresChanged)
    Q_PROPERTY(int correlationTraceTick READ correlationTraceTick NOTIFY historyChanged)

    // Bumped when the history takes a sample, so the histogram and the
    // dynamics graph repaint.
    Q_PROPERTY(int historyTick READ historyTick NOTIFY historyChanged)

    Q_PROPERTY(bool alarmOverTarget READ alarmOverTarget NOTIFY alarmsChanged)
    Q_PROPERTY(bool alarmTruePeak READ alarmTruePeak NOTIFY alarmsChanged)
    Q_PROPERTY(bool alarmCorrelation READ alarmCorrelation NOTIFY alarmsChanged)
    Q_PROPERTY(bool alarmAny READ alarmAny NOTIFY alarmsChanged)
    // Thresholds, the operator's (kept in the user settings).
    Q_PROPERTY(bool targetEnabled READ targetEnabled WRITE setTargetEnabled NOTIFY thresholdsChanged)
    Q_PROPERTY(double targetLufs READ targetLufs WRITE setTargetLufs NOTIFY thresholdsChanged)
    Q_PROPERTY(double toleranceLu READ toleranceLu WRITE setToleranceLu NOTIFY thresholdsChanged)
    Q_PROPERTY(double ceilingDbtp READ ceilingDbtp WRITE setCeilingDbtp NOTIFY thresholdsChanged)
    Q_PROPERTY(double correlationMin READ correlationMin WRITE setCorrelationMin NOTIFY thresholdsChanged)
    Q_PROPERTY(double correlationHoldSec READ correlationHoldSec WRITE setCorrelationHoldSec
                   NOTIFY thresholdsChanged)

    // A held refusal: the monitor's own (a reset, the engine's words for a
    // command it refused) or the selector's.
    Q_PROPERTY(QString refusal READ refusal NOTIFY refusalChanged)

    // The names MonitorBinding.qml (the window's one place for model names)
    // reads, over the same state: see loudness_monitor_binding.cpp. The
    // readings above double as LoudnessModel's names, so the window may take
    // its figures from this model too, which is the only way they follow a
    // bus or a track rather than the Master.
    Q_PROPERTY(bool live READ alive NOTIFY figuresChanged)
    Q_PROPERTY(bool canReset READ canReset NOTIFY figuresChanged)
    Q_PROPERTY(bool truePeakOver READ truePeakOver NOTIFY figuresChanged)
    Q_PROPERTY(QString targetText READ targetText NOTIFY figuresChanged)
    Q_PROPERTY(QString deltaText READ deltaText NOTIFY figuresChanged)
    // 0 no target or no reading, 1 within the tolerance, 2 outside it.
    Q_PROPERTY(int verdict READ verdict NOTIFY figuresChanged)
    Q_PROPERTY(QString sourceLabel READ sourceLabel NOTIFY sourceChanged)
    // "off", "master", "bus" or "track"; the id is -1 for the first two.
    Q_PROPERTY(QString sourceKind READ sourceKind NOTIFY sourceChanged)
    Q_PROPERTY(int sourceId READ sourceId NOTIFY sourceChanged)
    // [{kind, id, label}], the Master, the buses, the tracks.
    Q_PROPERTY(QVariantList sources READ sources NOTIFY sourceChanged)
    // The object the goniometer item polls: copyPoints().
    Q_PROPERTY(QObject* scope READ scope CONSTANT)
    Q_PROPERTY(QVariantList correlationHistory READ correlationTrace NOTIFY historyChanged)
    Q_PROPERTY(double correlationStepSec READ correlationStepSec CONSTANT)
    Q_PROPERTY(double correlationSpanSec READ correlationSpanSec CONSTANT)
    Q_PROPERTY(QVariantList histogramBins READ histogramBins NOTIFY historyChanged)
    Q_PROPERTY(double histogramFirst READ histogramFirst CONSTANT)
    Q_PROPERTY(double histogramStep READ histogramStep CONSTANT)
    // The short-term loudness and the running range over the last
    // dynamicsStepSec * 600 seconds (a minute to half an hour, as much as the
    // history holds), oldest first; -200 and -1 are gaps.
    Q_PROPERTY(QVariantList dynamicsShortTerm READ dynamicsShortTerm NOTIFY historyChanged)
    Q_PROPERTY(QVariantList dynamicsRange READ dynamicsRange NOTIFY historyChanged)
    Q_PROPERTY(double dynamicsStepSec READ dynamicsStepSec NOTIFY historyChanged)
    Q_PROPERTY(double alarmCeilingDb READ ceilingDbtp NOTIFY thresholdsChanged)
    Q_PROPERTY(double alarmCorrelationBelow READ correlationMin NOTIFY thresholdsChanged)
    Q_PROPERTY(double alarmCorrelationHoldSec READ correlationHoldSec NOTIFY thresholdsChanged)
    // Bumped whenever anything the views draw changed.
    Q_PROPERTY(int tick READ tick NOTIFY tickChanged)

public:
    struct Hooks {
        MonitorSourceModel::Sender send_source;   // SetLoudnessMonitorSource
        std::function<uint64_t()> send_reset;     // ResetLoudnessMonitor; 0 = not sent
        ScopeReader::Fetch fetch_scope;
        LoudnessAlarms::Clock clock_ms;           // monotonic milliseconds
        AlarmSettingsStore* store = nullptr;      // not owned
    };

    explicit LoudnessMonitorModel(Hooks hooks, QObject* parent = nullptr);

    // The shell's feed (ShellModel::setLoudnessSink), alive or not.
    void onFrame(const EngineFrame& f, bool alive);
    // The session's track names, in the engine's track order: the selector's
    // entries. Buses are named from the frame's count.
    void setTrackNames(const QStringList& names);
    void sessionOpened();

    MonitorSourceModel* source() { return &source_; }
    QObject* reference() const { return reference_; }
    void setReference(QObject* model) { reference_ = model; }
    bool open() const { return open_; }
    void setOpen(bool on);
    bool alive() const { return alive_; }
    bool confirmed() const;

    int scopeTick() const { return scope_tick_; }
    int dotCount() const { return static_cast<int>(gonio_.visibleCount()); }
    double scopeGain() const { return static_cast<double>(gonio_.scale()); }
    bool scopeStale() const { return scope_.stale(); }
    bool autoScale() const { return gonio_.autoScale(); }
    void setAutoScale(bool on);
    int persistenceMs() const { return gonio_.persistenceMs(); }
    void setPersistenceMs(int ms);
    const GoniometerGeometry& goniometer() const { return gonio_; }
    // Flat x, y, brightness per dot, for the drawing item.
    Q_INVOKABLE QVector<float> scopeDots() const;

    double momentary() const { return static_cast<double>(r_.momentary); }
    double shortTerm() const { return static_cast<double>(r_.short_term); }
    double integrated() const { return static_cast<double>(r_.integrated); }
    double rangeLu() const { return static_cast<double>(r_.range_lu); }
    double truePeak() const { return static_cast<double>(r_.true_peak_max_db); }
    QString momentaryText() const { return level(r_.momentary); }
    QString shortTermText() const { return level(r_.short_term); }
    QString integratedText() const { return level(r_.integrated); }
    QString rangeText() const;
    QString truePeakText() const { return level(r_.true_peak_max_db); }
    QString maxMomentaryText() const { return level(r_.max_momentary); }
    QString maxShortTermText() const { return level(r_.max_short_term); }

    double correlation() const { return static_cast<double>(corr_.value()); }
    bool correlationValid() const { return corr_.valid(); }
    QString correlationText() const;
    double balanceLr() const { return static_cast<double>(r_.balance_lr_db); }
    double balanceMs() const { return static_cast<double>(r_.balance_ms_db); }
    QString balanceLrText() const;
    QString balanceMsText() const;
    int correlationTraceTick() const { return corr_.steps(); }
    // The needle's last 60 s, oldest first, 600 values, 2 for a gap.
    Q_INVOKABLE QVariantList correlationTrace() const;
    const CorrelationBallistics& ballistics() const { return corr_; }

    int historyTick() const { return history_.tick(); }
    // {counts, total, maxCount, mode, firstBinLufs, binLu, inTolerance}
    Q_INVOKABLE QVariantMap histogram();
    // {shortTerm, rangeLu, low, high, any} for the last `periodSec` in `cells` columns.
    Q_INVOKABLE QVariantMap dynamics(int periodSec, int cells) const;

    bool alarmOverTarget() const { return alarms_.state().over_target; }
    bool alarmTruePeak() const { return alarms_.state().true_peak; }
    bool alarmCorrelation() const { return alarms_.state().correlation; }
    bool alarmAny() const { return alarms_.state().any(); }
    bool targetEnabled() const { return alarms_.thresholds().target_enabled; }
    double targetLufs() const { return alarms_.thresholds().target_lufs; }
    double toleranceLu() const { return alarms_.thresholds().tolerance_lu; }
    double ceilingDbtp() const { return alarms_.thresholds().ceiling_dbtp; }
    double correlationMin() const { return alarms_.thresholds().correlation_min; }
    double correlationHoldSec() const { return alarms_.thresholds().correlation_hold_ms / 1000.0; }
    void setTargetEnabled(bool on);
    void setTargetLufs(double v);
    void setToleranceLu(double v);
    void setCeilingDbtp(double v);
    void setCorrelationMin(double v);
    void setCorrelationHoldSec(double v);

    QString refusal() const;
    // Restarts the source's integrated loudness, range and maxima (the
    // engine's ResetLoudnessMonitor) and clears the history, the histogram and
    // the true-peak latch. Refused, held, when it cannot be sent.
    Q_INVOKABLE bool reset();
    Q_INVOKABLE void clearRefusal();

    // The engine's answer to loudness.monitor.source / .reset: a refusal is
    // held with the engine's words, an Ok clears nothing it did not hold.
    void onCommandReply(const std::string& command, bool ok, const std::string& message);

    // --- MonitorBinding.qml's names (loudness_monitor_binding.cpp) ---
    bool canReset() const { return alive_ && open_; }
    bool truePeakOver() const;
    QString targetText() const;
    QString deltaText() const;
    int verdict() const;
    QString sourceLabel() const { return source_.currentLabel(); }
    QString sourceKind() const;
    int sourceId() const;
    QVariantList sources() const;
    QObject* scope() { return this; }
    // Flat x, y, intensity per dot: the goniometer item's feed.
    Q_INVOKABLE QVector<float> copyPoints() const { return scopeDots(); }
    // Picks a source by the strip menu's words: "master", "bus", "track".
    Q_INVOKABLE bool selectSource(const QString& kind, int id);
    double correlationStepSec() const { return CorrelationBallistics::kHistoryStepMs / 1000.0; }
    double correlationSpanSec() const { return CorrelationBallistics::kHistoryMs / 1000.0; }
    QVariantList histogramBins() const;
    double histogramFirst() const { return static_cast<double>(LoudnessHistogram::kMinLufs); }
    double histogramStep() const { return static_cast<double>(LoudnessHistogram::kBinLu); }
    QVariantList dynamicsShortTerm() const;
    QVariantList dynamicsRange() const;
    double dynamicsStepSec() const;
    int tick() const { return tick_; }

    // Pure, for the tests: "-23.4", or the dash for "none yet".
    static QString level(float v);

signals:
    void openChanged();
    void figuresChanged();
    void scopeChanged();
    void scopeSettingsChanged();
    void historyChanged();
    void alarmsChanged();
    void thresholdsChanged();
    void refusalChanged();
    void sourceChanged();
    void tickChanged();

private:
    void syncStrips(std::size_t bus_count);
    void clearAnalysis();
    void feedScope(int dt_ms);
    void sampleHistory(int dt_ms, const LoudnessReading& r);
    void editThresholds(const std::function<void(AlarmThresholds&)>& edit);
    void holdOwn(const QString& why);

    Hooks hooks_;
    QObject* reference_ = nullptr;
    MonitorSourceModel source_;
    ScopeReader scope_;
    LoudnessAlarms alarms_;
    GoniometerGeometry gonio_;
    CorrelationBallistics corr_;
    LoudnessHistory history_;

    bool open_ = false;
    bool alive_ = false;
    bool activate_pending_ = false;
    int64_t last_ms_ = -1;
    int sample_acc_ms_ = 0;
    int scope_tick_ = 0;
    int last_trace_steps_ = 0;
    bool decaying_ = false;
    LoudnessReading r_;
    bool confirmed_ = false;
    QStringList track_names_;
    std::size_t bus_count_ = 0;
    bool strips_synced_ = false;

    // Views of the history, rebuilt when its tick moved.
    const LoudnessHistogram& histogramNow() const;
    struct DynamicsView {
        DynamicsSeries series;
        double step_sec = 0.1;
    };
    const DynamicsView& dynamicsNow() const;

    mutable LoudnessHistogram histogram_;
    mutable int histogram_tick_ = -1;
    mutable DynamicsView dynamics_;
    mutable int dynamics_tick_ = -1;
    int tick_ = 0;
    QString own_refusal_;
};

}  // namespace sonora::ui
