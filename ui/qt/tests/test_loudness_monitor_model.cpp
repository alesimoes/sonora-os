// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loudness monitor's model (ADR-0354) on a scripted engine and a clock the
// test winds by hand:
//   - closed, nothing is measured and nothing is sent; opening sends the
//     wanted source, closing sends Off;
//   - the figures are the tap's, and an engine that is gone shows dashes,
//     fades the scope and lights nothing; coming back asks for the tap again;
//   - a source switch (generation) clears the figure, the trace and the
//     history; the selector follows the session's strips and says when the
//     monitored one is removed;
//   - the correlation alarm takes its whole hold time; the true-peak alarm
//     latches until reset, a reset that cannot be sent is refused and held;
//   - the histogram and the dynamics graph come from the history;
//   - the thresholds are saved through the store.
#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>
#include <vector>

#include "loudness/loudness_monitor_model.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

using namespace sonora::ui;

namespace {

const QString kDash = QStringLiteral("—");

struct Store : AlarmSettingsStore {
    AlarmThresholds held;
    int saves = 0;
    AlarmThresholds load() const override { return held; }
    void save(const AlarmThresholds& t) override {
        held = t;
        ++saves;
    }
};

struct Rig {
    int64_t now = 0;
    std::vector<std::pair<MonitorKind, uint64_t>> sent;
    bool send_ok = true;
    uint64_t seq = 0;
    int resets = 0;
    bool reset_ok = true;
    ScopeCopy ring;
    bool ring_ok = true;
    Store store;
    EngineFrame frame;
    LoudnessMonitorModel model{hooks()};

    LoudnessMonitorModel::Hooks hooks() {
        LoudnessMonitorModel::Hooks h;
        h.send_source = [this](MonitorKind k, uint64_t id) -> uint64_t {
            if (!send_ok) return 0;
            sent.emplace_back(k, id);
            return ++seq;
        };
        h.send_reset = [this]() -> uint64_t {
            if (!reset_ok) return 0;
            ++resets;
            return ++seq;
        };
        h.fetch_scope = [this](ScopeCopy& out) {
            if (!ring_ok) return false;
            out = ring;
            return true;
        };
        h.clock_ms = [this]() { return now; };
        h.store = &store;
        return h;
    }

    void step(int ms, bool alive = true) {
        now += ms;
        model.onFrame(frame, alive);
    }

    // The ring after `total` pairs ever written: a mono signal.
    void write(uint64_t total) {
        ring.write_count = total;
        const std::size_t n = static_cast<std::size_t>(std::min<uint64_t>(total, kScopeMaxPairs));
        ring.pairs.resize(n);
        for (std::size_t k = 0; k < n; ++k) {
            const float s = 0.5f * static_cast<float>(std::sin(0.3 * static_cast<double>(k)));
            ring.pairs[k] = {s, s};
        }
    }

    // An engine that is up, with the window open on the Master.
    void open() {
        step(0);
        model.setOpen(true);
    }
};

}  // namespace

int main() {
    // Closed: nothing is measured, nothing is sent.
    {
        Rig r;
        r.frame.monitor_tap.integrated = -20.0f;
        r.write(100);
        r.step(16);
        CHECK(!r.model.open());
        CHECK(r.model.integratedText() == kDash);
        CHECK(r.sent.empty());
        CHECK(r.model.dotCount() == 0);
    }
    // Open: the wanted source is sent, the figures and the scope follow.
    {
        Rig r;
        r.frame.monitor_tap.integrated = -22.0f;
        r.frame.monitor_tap.momentary = -20.5f;
        r.frame.monitor_tap.true_peak_max_db = -3.0f;
        r.frame.monitor_tap.correlation = 0.9f;
        r.frame.monitor_tap.balance_lr_db = 1.5f;
        r.frame.monitor_tap.balance_ms_db = -12.0f;
        r.open();
        CHECK(r.sent.size() == 1 && r.sent[0].first == MonitorKind::Master);
        CHECK(r.model.open() && r.model.source()->active());
        r.ring.kind = MonitorKind::Master;
        r.write(100);
        int figures = 0;
        QObject::connect(&r.model, &LoudnessMonitorModel::figuresChanged, [&figures]() { ++figures; });
        r.step(16);
        CHECK(r.model.integratedText() == QStringLiteral("-22.0"));
        CHECK(r.model.momentaryText() == QStringLiteral("-20.5"));
        CHECK(r.model.truePeakText() == QStringLiteral("-3.0"));
        CHECK(r.model.shortTermText() == kDash);   // not measured: a dash, never a quiet number
        CHECK(r.model.rangeText().size() > 0 && r.model.alive());
        CHECK(r.model.correlationValid() && std::fabs(r.model.correlation() - 0.9) < 1e-5);
        CHECK(r.model.correlationText() == QStringLiteral("+0.90"));
        CHECK(r.model.balanceLrText() == QStringLiteral("+1.5 dB"));
        CHECK(r.model.balanceMsText() == QStringLiteral("-12.0 dB"));
        CHECK(figures > 0);
        CHECK(r.model.confirmed());
        // A mono signal: every dot on the vertical.
        CHECK(r.model.dotCount() > 0 && r.model.scopeTick() > 0);
        const QVector<float> dots = r.model.scopeDots();
        CHECK(dots.size() == 3 * r.model.dotCount());
        for (int i = 0; i < dots.size(); i += 3) CHECK(std::fabs(dots[i]) < 1e-4f);
        // Nothing new written: after the stale time the scope says so and fades.
        for (int i = 0; i < ScopeReader::kStaleTicks; ++i) r.step(16);
        CHECK(r.model.scopeStale());
        CHECK(!r.model.confirmed());
        r.step(1000);
        r.step(1000);
        CHECK(r.model.dotCount() == 0);
        // Closing sends Off and clears the figure.
        r.model.setOpen(false);
        CHECK(r.sent.back().first == MonitorKind::Off);
        CHECK(r.model.integratedText() == kDash);
    }
    // The engine gone: dashes, no alarm, the scope fades; back, the tap is asked for again.
    {
        Rig r;
        r.frame.monitor_tap.integrated = -10.0f;
        r.frame.monitor_tap.true_peak_max_db = 0.5f;
        r.write(100);
        r.open();
        r.step(16);
        CHECK(r.model.alarmOverTarget() && r.model.alarmTruePeak());
        const std::size_t asked = r.sent.size();
        r.step(16, false);
        CHECK(!r.model.alive());
        CHECK(r.model.integratedText() == kDash);
        CHECK(!r.model.alarmAny());
        r.step(1000, false);
        r.step(1000, false);
        CHECK(r.model.dotCount() == 0 && r.model.scopeStale());
        r.step(16, true);
        CHECK(r.sent.size() == asked + 1 && r.sent.back().first == MonitorKind::Master);
    }
    // Opened with the engine gone: refused and held, then asked once it answers.
    {
        Rig r;
        r.step(0, false);
        r.model.setOpen(true);
        CHECK(r.sent.empty());
        CHECK(!r.model.refusal().isEmpty());
        r.step(16, true);
        CHECK(r.sent.size() == 1);
        CHECK(r.model.refusal().isEmpty());
    }
    // A source switch clears the figure and the history.
    {
        Rig r;
        r.frame.monitor_tap.short_term = -23.0f;
        r.open();
        r.write(100);
        r.step(0);
        CHECK(r.model.dotCount() > 0);
        for (int i = 0; i < 4; ++i) r.step(500);
        CHECK(r.model.historyTick() > 0);
        CHECK(r.model.histogram()[QStringLiteral("total")].toInt() > 0);
        r.ring.generation = 1;
        r.write(110);
        r.step(16);
        CHECK(r.model.dotCount() == 0);
        CHECK(r.model.histogram()[QStringLiteral("total")].toInt() == 0);
        r.write(150);
        r.step(16);
        CHECK(r.model.dotCount() > 0);
    }
    // The correlation alarm takes its whole hold time, and goes with the engine.
    {
        Rig r;
        r.open();
        r.frame.monitor_tap.correlation = -0.5f;
        for (int i = 0; i < 30; ++i) r.step(100);
        CHECK(!r.model.alarmCorrelation());
        r.step(100);
        CHECK(r.model.alarmCorrelation() && r.model.alarmAny());
        r.step(100, false);
        CHECK(!r.model.alarmCorrelation());
    }
    // The true-peak alarm latches until reset; a reset that cannot be sent is refused.
    {
        Rig r;
        r.open();
        r.frame.monitor_tap.true_peak_max_db = -0.5f;
        r.step(16);
        CHECK(r.model.alarmTruePeak());
        r.frame.monitor_tap.true_peak_max_db = -10.0f;
        r.step(16);
        CHECK(r.model.alarmTruePeak());

        r.reset_ok = false;
        CHECK(!r.model.reset());
        CHECK(!r.model.refusal().isEmpty() && r.model.alarmTruePeak());
        r.reset_ok = true;
        CHECK(r.model.reset());
        CHECK(r.resets == 1 && r.model.refusal().isEmpty());
        CHECK(!r.model.alarmTruePeak());
        // The old maximum still in flight is not latched again.
        r.frame.monitor_tap.true_peak_max_db = -0.5f;
        r.step(100);
        CHECK(!r.model.alarmTruePeak());
        r.step(LoudnessAlarms::kRearmMs);
        CHECK(r.model.alarmTruePeak());

        r.step(16, false);
        CHECK(!r.model.reset());
        CHECK(r.model.refusal().contains(QStringLiteral("responding")));
    }
    // The history feeds the histogram and the dynamics graph.
    {
        Rig r;
        r.frame.monitor_tap.short_term = -23.0f;
        r.frame.monitor_tap.integrated = -23.0f;
        r.frame.monitor_tap.range_lu = 5.0f;
        r.open();
        r.step(0);
        const int tick = r.model.historyTick();
        for (int i = 0; i < 10; ++i) r.step(LoudnessHistory::kPeriodMs);
        CHECK(r.model.historyTick() > tick);
        const QVariantMap h = r.model.histogram();
        CHECK(h[QStringLiteral("total")].toInt() == 10);
        CHECK(h[QStringLiteral("maxCount")].toInt() == 10);
        CHECK(h[QStringLiteral("counts")].toList().size() == LoudnessHistogram::kBins);
        CHECK(std::fabs(h[QStringLiteral("mode")].toDouble() + 22.75) < 1e-4);
        const QVariantMap d = r.model.dynamics(10, 5);
        CHECK(d[QStringLiteral("any")].toBool());
        const QVariantList st = d[QStringLiteral("shortTerm")].toList();
        CHECK(st.size() == 5 && std::fabs(st.last().toDouble() + 23.0) < 1e-4);
        CHECK(std::fabs(d[QStringLiteral("rangeLu")].toList().last().toDouble() - 5.0) < 1e-4);
    }
    // The selector follows the session; the engine confirms the strip it listens to.
    {
        Rig r;
        r.model.setTrackNames(QStringList{QStringLiteral("Kick"), QStringLiteral("Snare")});
        r.frame.buses.resize(1);
        r.open();
        r.step(16);
        CHECK(r.model.source()->entries().size() == 4);
        CHECK(r.model.source()->selectStrip(static_cast<int>(MonitorKind::Track), 1));
        CHECK(r.sent.back().first == MonitorKind::Track && r.sent.back().second == 1);
        r.ring.kind = MonitorKind::Master;
        r.write(100);
        r.step(16);
        CHECK(!r.model.confirmed());   // the engine still listens to the Master
        r.ring.kind = MonitorKind::Track;
        r.ring.source_id = 1;
        r.write(150);
        r.step(16);
        CHECK(r.model.confirmed());
        // The strip goes: back to the Master, told and held.
        r.model.setTrackNames(QStringList{QStringLiteral("Kick")});
        r.step(16);
        CHECK(r.sent.back().first == MonitorKind::Master);
        CHECK(r.model.refusal().contains(QStringLiteral("removed")));
        r.model.clearRefusal();
        CHECK(r.model.refusal().isEmpty());
    }
    // The thresholds are the operator's, saved through the store.
    {
        Rig r;
        r.model.setTargetLufs(-16.0);
        CHECK(r.store.saves == 1 && r.store.held.target_lufs == -16.0);
        r.model.setCorrelationHoldSec(2.5);
        CHECK(r.store.held.correlation_hold_ms == 2500);
        CHECK(std::fabs(r.model.correlationHoldSec() - 2.5) < 1e-9);
        r.model.setTargetEnabled(false);
        CHECK(!r.model.targetEnabled());
        r.model.setTargetEnabled(true);
        r.frame.monitor_tap.integrated = -10.0f;
        r.open();
        r.step(16);
        CHECK(r.model.alarmOverTarget());
    }
    // A new session: the selector and the history start clean, and the tap is asked again.
    {
        Rig r;
        r.model.setTrackNames(QStringList{QStringLiteral("Kick")});
        r.open();
        r.step(16);
        const std::size_t asked = r.sent.size();
        r.model.sessionOpened();
        CHECK(r.model.source()->entries().size() == 1);
        r.step(16);
        CHECK(r.sent.size() == asked + 1);
    }
    // The engine's refusal stays on the window, with its words; the window's
    // binding names read the same state.
    {
        Rig r;
        r.model.setTrackNames(QStringList{QStringLiteral("Kick")});
        r.frame.monitor_tap.integrated = -22.0f;
        r.frame.monitor_tap.true_peak_max_db = -3.0f;
        r.open();
        r.write(100);
        r.step(16);
        r.model.onCommandReply("loudness.monitor.source", false, "no such track");
        CHECK(r.model.refusal().contains(QStringLiteral("no such track")));
        r.model.clearRefusal();
        r.model.onCommandReply("loudness.monitor.source", true, "");
        CHECK(r.model.refusal().isEmpty());

        const QVariantList sources = r.model.sources();
        CHECK(sources.size() == 2);
        CHECK(sources[0].toMap()[QStringLiteral("kind")].toString() == QStringLiteral("master"));
        CHECK(sources[0].toMap()[QStringLiteral("id")].toInt() == -1);
        CHECK(sources[1].toMap()[QStringLiteral("kind")].toString() == QStringLiteral("track"));
        CHECK(sources[1].toMap()[QStringLiteral("label")].toString() == QStringLiteral("Kick"));
        CHECK(r.model.sourceKind() == QStringLiteral("master") && r.model.sourceId() == -1);
        CHECK(r.model.selectSource(QStringLiteral("track"), 0));
        CHECK(r.model.sourceKind() == QStringLiteral("track") && r.model.sourceId() == 0);
        CHECK(r.model.sourceLabel() == QStringLiteral("Kick"));
        CHECK(!r.model.selectSource(QStringLiteral("track"), 5));
        CHECK(!r.model.selectSource(QStringLiteral("nonsense"), 0));
        CHECK(r.model.selectSource(QStringLiteral("master"), -1));

        CHECK(r.model.canReset() && r.model.verdict() == 1);   // -22 is within -23 +- 1
        CHECK(r.model.deltaText() == QStringLiteral("+1.0 LU"));
        CHECK(!r.model.truePeakOver());
        r.model.setCeilingDbtp(-6.0);
        CHECK(r.model.truePeakOver());
        CHECK(r.model.copyPoints().size() == r.model.scopeDots().size());
        CHECK(r.model.scope() == &r.model);
        const int tick = r.model.tick();
        r.write(150);
        r.step(16);
        CHECK(r.model.tick() > tick);
        r.step(16, false);
        CHECK(!r.model.canReset() && r.model.verdict() == 0 && r.model.deltaText().isEmpty());
    }
    return 0;
}
