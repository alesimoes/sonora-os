// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Finisher's tips in the interface: what to fix in the mix before the
// Finisher has to (plugins/analyze, sonora/analyze/finisher_tips.h).
//
// The controller looks at every insert of the session, on the interface
// thread and never more than twice a second. An insert takes part when its
// plug-in PUBLISHES what the tips read: the curves "applied" and "excess"
// and the meters "balance", "width", "open", "gr" and "sat". That is a test
// of the catalog's data, never of a plug-in id (ADR-0057), so a third-party
// plug-in declaring the same ids is read the same way. The instance on the
// Master is the master's view; every other one is a track's, under its
// strip's name. Their latest telemetry frames (InsertController keeps them)
// become snapshots, make_tips() orders the suggestions, and each row names
// the strip and slot to show.
//
// Nothing here runs on, waits for or is called by the audio thread: the
// frames were already copied out of the telemetry region by the engine.
#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "insert_controller.h"

class QQuickItem;

namespace sonora::ui {

// One instance the tips read, as collected from the session.
struct FinisherTipSource {
    std::string name;  // the strip's name
    int strip = 0;     // InsertController's strip index (tracks, returns, Master)
    int slot = 0;
    bool on_master = false;
    bool master_variant = false;  // has the master's stages: its profiles are the master set
    bool stereo = true;
    int profile_index = 0;
    std::vector<float> applied, excess;  // 24 values each
    double balance_db = 0.0, width_db = 0.0, open_db = 0.0, reduction_db = 0.0, sat_percent = 0.0;
};

struct FinisherTipRow {
    QString text;
    QString target;  // the strip's name; "Master" for a tip about the mix
    QString rule;
    double amount_db = 0.0;  // 0: the tip suggests no figure
    double severity = 0.0;
    int strip = -1;  // -1: nothing to show
    int slot = -1;
    bool on_master = false;
};

// True when the plug-in publishes everything the tips read.
bool finisher_tips_capable(const api::PluginInfo& p);
// Every capable insert with a fresh telemetry frame, tracks first.
std::vector<FinisherTipSource> collect_finisher_sources(const InsertController& inserts, uint64_t now_ns);
// The ordered tips of those sources. With no instance on the Master, the
// tracks' own tips.
std::vector<FinisherTipRow> finisher_tip_rows(const std::vector<FinisherTipSource>& sources, bool portuguese);

class FinisherTipsController : public QObject {
    Q_OBJECT
    // Each: text, target, amountDb, hasAmount, strip, slot, onMaster, rule.
    Q_PROPERTY(QVariantList tips READ tips NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    // A Finisher is in the session and publishing: the panel has a reason to exist.
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool expanded READ expanded WRITE setExpanded NOTIFY expandedChanged)
    // "pt" or "en"; starts from the system's language.
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString emptyText READ emptyText NOTIFY changed)
    Q_PROPERTY(QString showLabel READ showLabel NOTIFY changed)

public:
    // Recomputing is cheap (a few hundred comparisons) but the list must not
    // flicker: at most one new list per this interval.
    static constexpr uint64_t kMinIntervalNs = 500'000'000ull;
    // A tip stays on screen at least this long after it stops firing, so a
    // value hovering at its threshold does not make the row blink.
    static constexpr uint64_t kHoldNs = 3'000'000'000ull;

    explicit FinisherTipsController(const InsertController& inserts, QObject* parent = nullptr);

    QVariantList tips() const { return tips_; }
    int count() const { return static_cast<int>(tips_.size()); }
    bool available() const { return available_; }
    bool expanded() const { return expanded_; }
    void setExpanded(bool on);
    QString language() const { return portuguese_ ? QStringLiteral("pt") : QStringLiteral("en"); }
    void setLanguage(const QString& code);
    QString title() const;
    QString emptyText() const;
    QString showLabel() const;

    // Asks the window to show tip `index`'s strip and plug-in.
    Q_INVOKABLE void show(int index);

    // One look at the session at `now_ns`. False when it was too soon after
    // the last one (nothing changed). The timer calls it; tests call it with
    // their own clock.
    bool refresh(uint64_t now_ns);
    // The timer that drives refresh(); off in tests.
    void start();

signals:
    void changed();
    void expandedChanged();
    // strip: InsertController's index; isTrack: it is a track (it can be selected).
    void showRequested(int strip, int slot, bool isTrack);

private:
    void publish(const std::vector<FinisherTipRow>& rows, bool available);

    const InsertController& inserts_;
    QTimer timer_;
    QVariantList tips_;
    std::vector<FinisherTipRow> rows_;
    std::vector<std::pair<FinisherTipRow, uint64_t>> held_;  // row, last time it fired
    bool available_ = false;
    bool expanded_ = false;
    bool portuguese_ = false;
    bool ran_ = false;
    uint64_t last_ns_ = 0;
};

// Makes the controller, hands it to the window as its `finisherTips`
// property and starts its timer.
std::unique_ptr<FinisherTipsController> attach_finisher_tips(QQuickItem* root, const InsertController& inserts);

}  // namespace sonora::ui
