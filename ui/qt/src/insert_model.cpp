// SPDX-License-Identifier: GPL-3.0-or-later
#include "insert_model.h"
#include "insert_model_detail.h"
#include "band_view.h"
#include "insert_panel_lists.h"
#include "pdc_text.h"
#include "plugin_faceplate.h"
#include "plugin_groups.h"

#include <QLocale>

#include <algorithm>
#include <chrono>

#include "session_model.h"

namespace sonora::ui {

using namespace model;

InsertModel::InsertModel(TimelineDocument& doc, SessionModel& session, QObject* parent)
    : QObject(parent), ctl_(doc), session_(session) {
    // Every document change reaches the windows through SessionModel's
    // signals; the slots follow the same ones.
    connect(&session_, &SessionModel::mixChanged, this, [this]() {
        refresh();
        refreshPanel();
    });
    // The editor banner is the panel's insert's.
    connect(this, &InsertModel::panelChanged, this, &InsertModel::editorChanged);
    // What a session's panel remembered (the saturation history, the files
    // an insert held) is not the next session's.
    connect(&session_, &SessionModel::sessionOpened, this, [this]() {
        resetTrimHistory();
        if (trim_files_) trim_files_->reset();
        refreshTrim(false);
        preset_last_.clear();
        refreshPresets();
    });
    refresh();
}

bool InsertModel::report(bool ok, const std::string& why) {
    session_.reportEdit(ok, why);
    refresh();
    refreshPanel();
    return ok;
}

void InsertModel::onCatalog(const api::PluginCatalog& c) {
    ctl_.set_catalog(c);
    refresh();
    refreshPanel();
    // The same plug-in may have other parameters in this engine.
    reloadPresets();
    emit browserChanged();
}

void InsertModel::onFault(uint64_t insert, const std::string& text) {
    if (!ctl_.set_fault(insert, text)) return;
    refresh();
    refreshPanel();
}

void InsertModel::onFrame(const EngineFrame& f, bool alive) {
    // A frame stream that stopped is noticed here, on the state block's
    // beat: no telemetry arriving is the very thing that cannot call in.
    refreshTelemetry();
    if (!ctl_.set_frame(f, alive)) return;
    refresh();
    refreshPanel();
}

void InsertModel::onLinkReplaced() {
    ctl_.clear_faults();
    // The new connection replays the editors that stand.
    editor_.reset();
    emit editorChanged();
    // The new connection's engine is another run: its frames start afresh.
    ctl_.clear_telemetry();
    ctl_.compare_reset();
    // ... and has not been asked what its files hold.
    resetTrimHistory();
    if (trim_files_) trim_files_->reset();
    // ... and has watched nothing yet.
    graph_watch_.link_replaced();
    refreshTelemetry();
    emit compareChanged();
    refresh();
    refreshPanel();
}

void InsertModel::refresh() {
    ctl_.prune_inserts();
    QVariantList strips;
    // The tracks, then each aux return, then the Master (ADR-0244).
    const int n = ctl_.strip_count();
    for (int t = 0; t < n; ++t) {
        QVariantList cells;
        for (int s = 0; s < static_cast<int>(kInsertSlots); ++s) {
            cells << with_key(slot_map(ctl_.slot(t, s), s), key_.view(t, s));
        }
        QVariantMap strip;
        const int64_t latency = ctl_.track_latency(t);
        strip.insert(QStringLiteral("slots"), cells);
        strip.insert(QStringLiteral("latency"), static_cast<qreal>(latency));
        strip.insert(QStringLiteral("latencyText"), latencyText(static_cast<qreal>(latency)));
        const StripPdc pdc = strip_pdc(latency, ctl_.compensation(), ctl_.snapshot().settings.sample_rate);
        strip.insert(QStringLiteral("pdcText"), QString::fromStdString(pdc.text));
        strip.insert(QStringLiteral("pdcNote"), QString::fromStdString(pdc.note));
        const uint32_t lost = ctl_.track_touches_lost(t);
        strip.insert(QStringLiteral("touchesLost"), static_cast<qreal>(lost));
        strip.insert(QStringLiteral("touchesLostText"),
                     lost == 0 ? QString() : QStringLiteral("lost %1").arg(lost));
        strip.insert(QStringLiteral("touchesLostNote"),
                     lost == 0 ? QString()
                               : QStringLiteral("%1 plug-in touches lost on the way from the host").arg(lost));
        strips << strip;
    }
    // Re-published only when something shown changed: the state block
    // arrives at 15 Hz and is nearly always the same.
    const QVariantMap summary{{QStringLiteral("compensation"), compensationText()},
                              {QStringLiteral("short"), compensationShort()},
                              {QStringLiteral("disabled"), pluginsDisabled()},
                              {QStringLiteral("catalog"), hasCatalog()}};
    const bool same = strips == strips_ && summary == summary_;
    strips_ = std::move(strips);
    summary_ = summary;
    if (!same) emit changed();
    refreshStripUnits();
}

QString InsertModel::latencyText(qreal frames) const {
    if (frames < 0) return QStringLiteral("dly –");
    return QStringLiteral("dly %1").arg(static_cast<qint64>(frames));
}

QString InsertModel::compensationText() const {
    const int64_t c = ctl_.compensation();
    if (c < 0) return QStringLiteral("Delay compensation: no engine data");
    const uint32_t rate = ctl_.snapshot().settings.sample_rate;
    const double ms = rate > 0 ? static_cast<double>(c) * 1000.0 / rate : 0.0;
    QString text = QStringLiteral("Delay compensation %1 samples (%2 ms)")
                       .arg(QLocale::c().toString(static_cast<qlonglong>(c)))
                       .arg(ms, 0, 'f', 1);
    const int64_t s = ctl_.compensation_shortfall();
    if (s > 0) {
        text += QStringLiteral(", %1 samples short: the inserts need more than the maximum")
                    .arg(QLocale::c().toString(static_cast<qlonglong>(s)));
    }
    return text;
}

// --- slots ---

void InsertModel::slotClicked(int track, int slot, int modifiers) {
    const SlotView v = ctl_.slot(track, slot);
    if (!v.present) {
        openBrowser(track, slot);
        return;
    }
    // Pro Tools' gestures under every key-map profile: the key-map format
    // has no mouse section yet (BACKLOG, insert-slot mouse gestures).
    const bool ctrl = (modifiers & Qt::ControlModifier) != 0;
    const bool start = (modifiers & Qt::MetaModifier) != 0;
    std::string why;
    if (ctrl && start) {
        report(ctl_.set_active(track, slot, !v.active, why), why);
    } else if (ctrl) {
        report(ctl_.toggle_bypass(track, slot, why), why);
    } else {
        openPanel(track, slot);
    }
}

void InsertModel::dropInsert(int ft, int fs, int tt, int ts, bool copy) {
    std::string why;
    if (!copy) {
        report(ctl_.move(ft, fs, tt, ts, why), why);
        return;
    }
    ctl_.copy(ft, fs, tt, ts, [this](bool ok, const std::string& text) {
        report(ok, ok ? std::string() : text);
        if (ok && !text.empty()) emit session_.notice(q(text));
    });
}

void InsertModel::toggleBypass(int track, int slot) {
    std::string why;
    report(ctl_.toggle_bypass(track, slot, why), why);
}

void InsertModel::setActive(int track, int slot, bool active) {
    std::string why;
    report(ctl_.set_active(track, slot, active, why), why);
}

void InsertModel::remove(int track, int slot) {
    std::string why;
    report(ctl_.remove(track, slot, why), why);
}

void InsertModel::setKey(int track, int slot, const QString& busId) {
    std::string why;
    const bool ok = key_.set(track, slot, busId.toULongLong(), why);
    // Held, not the status line: the operator must see a loop refused.
    session_.reportRouting(ok, why);
    refresh();
}

QVariantList InsertModel::keyChoices(int track, int slot) const {
    QVariantList out;
    for (const KeyChoice& c : key_.choices(track, slot)) {
        out << QVariantMap{{QStringLiteral("bus"), QString::number(c.bus)},
                           {QStringLiteral("name"), q(c.name)},
                           {QStringLiteral("current"), c.current}};
    }
    return out;
}

// --- the chooser ---

}  // namespace sonora::ui
