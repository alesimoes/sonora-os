// SPDX-License-Identifier: GPL-3.0-or-later
//
// The master's loudness (ui.mixer.loudness): momentary, short-term and
// integrated LUFS, loudness range and true peak as the engine's meter
// publishes them (ITU-R BS.1770, EBU R128; state block layout 8), against a
// target the operator picks. Every number is the engine's; this model only
// formats them and judges them against the target.
//
// A reading that is not there is said so: before the first block the meter
// has measured nothing (-200), and with the engine gone nothing is current.
// Neither is drawn as a quiet mix, which is what a number at the bottom of
// the scale would look like.
#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <deque>
#include <functional>

#include "engine_adapter.h"

namespace sonora::ui {

class LoudnessModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool alive READ alive NOTIFY changed)
    Q_PROPERTY(bool panelOpen READ panelOpen WRITE setPanelOpen NOTIFY panelChanged)
    // The large meter screen (LoudnessScreen.qml): the history radar, the big
    // numbers and the stereo meters, over the Mix window.
    Q_PROPERTY(bool screenOpen READ screenOpen WRITE setScreenOpen NOTIFY screenChanged)
    // Bumped each time the history takes a sample, so a drawing repaints.
    Q_PROPERTY(int historyTick READ historyTick NOTIFY historyChanged)
    Q_PROPERTY(double shortTerm READ shortTerm NOTIFY changed)
    // The stereo image (state block layout 12): phase correlation -1..+1 (2 =
    // none yet), the left-right balance in dB (positive = right louder) and the
    // side-over-mid level in dB (-200 = none yet).
    Q_PROPERTY(double correlation READ correlation NOTIFY changed)
    Q_PROPERTY(double balanceLr READ balanceLr NOTIFY changed)
    Q_PROPERTY(double balanceMs READ balanceMs NOTIFY changed)
    Q_PROPERTY(double targetLufs READ targetLufs NOTIFY targetChanged)
    Q_PROPERTY(double toleranceLu READ toleranceLu NOTIFY targetChanged)
    Q_PROPERTY(QString momentaryText READ momentaryText NOTIFY changed)
    Q_PROPERTY(QString shortTermText READ shortTermText NOTIFY changed)
    Q_PROPERTY(QString integratedText READ integratedText NOTIFY changed)
    Q_PROPERTY(QString rangeText READ rangeText NOTIFY changed)
    Q_PROPERTY(QString truePeakText READ truePeakText NOTIFY changed)
    Q_PROPERTY(QString maxMomentaryText READ maxMomentaryText NOTIFY changed)
    Q_PROPERTY(QString maxShortTermText READ maxShortTermText NOTIFY changed)
    Q_PROPERTY(double momentary READ momentary NOTIFY changed)
    Q_PROPERTY(double integrated READ integrated NOTIFY changed)
    Q_PROPERTY(bool truePeakOver READ truePeakOver NOTIFY changed)
    Q_PROPERTY(QString warning READ warning NOTIFY changed)
    Q_PROPERTY(QVariantList presets READ presets CONSTANT)
    Q_PROPERTY(int preset READ preset WRITE setPreset NOTIFY targetChanged)
    Q_PROPERTY(QString targetText READ targetText NOTIFY targetChanged)
    Q_PROPERTY(QString ceilingText READ ceilingText NOTIFY targetChanged)
    // 0 no target or no reading yet, 1 within the tolerance, 2 outside it.
    Q_PROPERTY(int verdict READ verdict NOTIFY changed)
    Q_PROPERTY(QString deltaText READ deltaText NOTIFY changed)
    Q_PROPERTY(bool canReset READ canReset NOTIFY changed)
    Q_PROPERTY(QString refusal READ refusal NOTIFY refusalChanged)

public:
    // Sends meters.reset with the argument; true when it was sent.
    using Resetter = std::function<bool(const QString& argument)>;
    // Whether this build can run the command (ShellModel::implemented).
    using Implemented = std::function<bool()>;

    LoudnessModel(Resetter reset, Implemented implemented, QObject* parent = nullptr);

    // The tick's feed (ShellModel::setLoudnessSink): the frame and whether
    // the engine is alive. Emits only when something changed.
    void onFrame(const EngineFrame& f, bool alive);

    // The momentary loudness history, one sample every kSamplePeriodMs while
    // the engine answers (the "none yet" level where it measured nothing), kept
    // for kHistoryCapacity samples: the radar's memory.
    static constexpr int kSamplePeriodMs = 500;
    static constexpr int kHistoryCapacity = 3600;   // 30 minutes
    int historyTick() const { return history_tick_; }
    // `cells` levels covering the last `periodSec` seconds, oldest first, the
    // mean momentary LUFS of each cell, -200 where nothing was measured.
    Q_INVOKABLE QVariantList radarLevels(int periodSec, int cells) const;
    // A sample fed by hand, for the tests and the demo.
    void addSample(float momentary);
    double correlation() const { return correlation_; }
    double balanceLr() const { return balance_lr_; }
    double balanceMs() const { return balance_ms_; }
    void setStereo(float correlation, float balance_lr_db, float balance_ms_db);
    double shortTerm() const { return r_.short_term; }
    double targetLufs() const;
    double toleranceLu() const;
    bool screenOpen() const { return screen_open_; }
    void setScreenOpen(bool on);
    Q_INVOKABLE void toggleScreen() { setScreenOpen(!screen_open_); }

    bool alive() const { return alive_; }
    bool panelOpen() const { return panel_open_; }
    void setPanelOpen(bool on);
    QString momentaryText() const { return level(r_.momentary); }
    QString shortTermText() const { return level(r_.short_term); }
    QString integratedText() const { return level(r_.integrated); }
    QString maxMomentaryText() const { return level(r_.max_momentary); }
    QString maxShortTermText() const { return level(r_.max_short_term); }
    QString rangeText() const;
    QString truePeakText() const { return level(r_.true_peak_max_db); }
    double momentary() const { return r_.momentary; }
    double integrated() const { return r_.integrated; }
    bool truePeakOver() const;
    QString warning() const;
    QVariantList presets() const;
    int preset() const { return preset_; }
    // -1 clears the target. An index past the list is refused by ignoring it.
    void setPreset(int index);
    QString targetText() const;
    QString ceilingText() const;
    int verdict() const;
    QString deltaText() const;
    bool canReset() const;
    QString refusal() const { return refusal_; }

    // Restarts the integrated loudness, the range and the maxima: the
    // engine's meters.reset master. Refused loudly, in `refusal`, when the
    // engine is gone or this build lacks the command.
    Q_INVOKABLE bool reset();
    Q_INVOKABLE void togglePanel() { setPanelOpen(!panel_open_); }
    // A session opened: the target and any held refusal are the last
    // session's, not this one's.
    void sessionOpened();
    // The screenshot scenes' reading, so a picture shows numbers the demo
    // engine does not measure.
    Q_INVOKABLE void showDemo();

    // Pure, for the tests: "-23.4", or the dash when `v` is "none yet".
    static QString level(float v);

signals:
    void changed();
    void panelChanged();
    void screenChanged();
    void historyChanged();
    void targetChanged();
    void refusalChanged();

private:
    void hold(const QString& why);

    Resetter reset_;
    Implemented implemented_;
    LoudnessReading r_;
    bool alive_ = false;
    bool panel_open_ = false;
    bool screen_open_ = false;
    std::deque<float> history_;
    QElapsedTimer sampled_;
    int history_tick_ = 0;
    float correlation_ = 2.0f;
    float balance_lr_ = 0.0f;
    float balance_ms_ = -200.0f;
    bool demo_ = false;
    int preset_ = -1;
    QString refusal_;
};

}  // namespace sonora::ui
