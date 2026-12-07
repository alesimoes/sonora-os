// SPDX-License-Identifier: GPL-3.0-or-later
#include "finisher_tips_controller.h"

#include <QLocale>
#include <QQuickItem>
#include <QVariantMap>
#include <algorithm>
#include <chrono>

#include "sonora/analyze/finisher_tips.h"
#include "trim_text.h"

namespace sonora::ui {

namespace {

namespace tips = analyze::finisher_tips;

constexpr std::size_t kBands = tips::kBands;
constexpr std::size_t kMaxRows = 6;
const char* const kCurves[] = {"applied", "excess"};
// No "sat": the share of bands at Range is derived from the applied curve
// and the range (ADR-0356 decision 4); `gr` is the compressor alone.
const char* const kMeters[] = {"balance", "width", "open", "gr"};

const api::PluginMeterInfo* meter_of(const api::PluginInfo& p, const char* id) {
    for (const api::PluginMeterInfo& m : p.meters)
        if (m.id == id) return &m;
    return nullptr;
}

const api::PluginCurveInfo* curve_of(const api::PluginInfo& p, const char* id) {
    for (const api::PluginCurveInfo& c : p.curves)
        if (c.id == id) return &c;
    return nullptr;
}

const api::PluginParam* param_of(const api::PluginInfo& p, const char* key) {
    for (const api::PluginParam& q : p.params)
        if (q.key == key) return &q;
    return nullptr;
}

// A meter the frame did not publish reads 0: "nothing to say", as the
// snapshot's defaults are.
double meter_value(const api::PluginInfo& p, const api::PluginTelemetry& f, const char* id) {
    const api::PluginMeterInfo* m = meter_of(p, id);
    if (m == nullptr || m->slot >= f.meters.size() || ((f.meter_mask >> m->slot) & 1u) == 0) return 0.0;
    return f.meters[m->slot];
}

bool curve_values(const api::PluginInfo& p, const api::PluginTelemetry& f, const char* id, std::vector<float>& out) {
    const api::PluginCurveInfo* c = curve_of(p, id);
    if (c == nullptr || c->slot >= f.curves.size() || f.curves[c->slot].size() < kBands) return false;
    out.assign(f.curves[c->slot].begin(), f.curves[c->slot].begin() + kBands);
    return true;
}

// The strip's chain: a track's, a return's or the Master's.
const std::vector<model::Insert>& chain_of(const model::EditState& e, int strip, bool& master) {
    const int tracks = static_cast<int>(e.tracks.size());
    const int buses = static_cast<int>(e.buses.size());
    master = strip >= tracks + buses;
    if (strip < tracks) return e.tracks[static_cast<std::size_t>(strip)]->inserts;
    if (!master) return e.buses[static_cast<std::size_t>(strip - tracks)].inserts;
    return e.master_inserts;
}

bool read_source(const InsertController& inserts, const model::Insert& ins, uint64_t now_ns, FinisherTipSource& s) {
    if (!ins.active) return false;
    const api::PluginInfo* p = inserts.find_plugin(ins.plugin);
    if (p == nullptr || !finisher_tips_capable(*p)) return false;
    const api::PluginTelemetry* f = inserts.telemetry(ins.id, now_ns);
    if (f == nullptr) return false;  // none yet, or stale: a stopped plug-in gives no advice
    if (!curve_values(*p, *f, "applied", s.applied) || !curve_values(*p, *f, "excess", s.excess)) return false;
    s.slot = ins.slot;
    s.master_variant = param_of(*p, "width") != nullptr && param_of(*p, "balance") != nullptr;
    s.stereo = p->inputs >= 2;
    if (const api::PluginParam* profile = param_of(*p, "profile"))
        s.profile_index = static_cast<int>(inserts.value(ins.id, *profile) + 0.5f);
    s.balance_db = meter_value(*p, *f, "balance");
    s.width_db = meter_value(*p, *f, "width");
    s.open_db = meter_value(*p, *f, "open");
    s.reduction_db = meter_value(*p, *f, "gr");
    if (meter_of(*p, "sat") != nullptr) {  // an older build that still publishes it
        s.sat_percent = meter_value(*p, *f, "sat");
    } else if (const api::PluginParam* range = param_of(*p, "range")) {
        const double held = static_cast<double>(trim_bars_at_range(s.applied, inserts.value(ins.id, *range), kBands));
        s.sat_percent = 100.0 * held / static_cast<double>(kBands);
    }
    return true;
}

bool snapshot_of(const FinisherTipSource& s, bool as_master, tips::Snapshot& out) {
    tips::SnapshotInput in;
    in.name = s.name;
    in.master = as_master;
    in.stereo = s.stereo;
    in.profile_index = s.profile_index;
    in.applied = s.applied.data();
    in.excess = s.excess.data();
    in.balance_db = s.balance_db;
    in.width_db = s.width_db;
    in.open_db = s.open_db;
    in.reduction_db = s.reduction_db;
    in.sat_percent = s.sat_percent;
    if (s.applied.size() < kBands || s.excess.size() < kBands || !tips::make_snapshot(in, out)) return false;
    // The profile's id comes from the set the plug-in's variant offers, which
    // is not always the strip's kind (a master Finisher may sit on a track).
    out.profile = tips::profile_id(s.master_variant, s.profile_index);
    return true;
}

FinisherTipRow row_of(const tips::Tip& t, const std::vector<FinisherTipSource>& sources,
                      const FinisherTipSource* master) {
    FinisherTipRow r;
    r.text = QString::fromStdString(t.text);
    r.rule = QString::fromStdString(t.rule);
    r.amount_db = t.amount_db;
    r.severity = t.severity;
    const FinisherTipSource* at = nullptr;
    if (t.target.empty()) {
        at = master;
    } else {
        for (const FinisherTipSource& s : sources)
            if (!s.on_master && s.name == t.target) {
                at = &s;
                break;
            }
    }
    if (at != nullptr) {
        r.target = at->on_master ? QStringLiteral("Master") : QString::fromStdString(at->name);
        r.strip = at->strip;
        r.slot = at->slot;
        r.on_master = at->on_master;
    } else {
        r.target = QString::fromStdString(t.target);
    }
    return r;
}

uint64_t steady_now_ns() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

}  // namespace

bool finisher_tips_capable(const api::PluginInfo& p) {
    for (const char* id : kCurves) {
        const api::PluginCurveInfo* c = curve_of(p, id);
        if (c == nullptr || c->points != kBands) return false;
    }
    for (const char* id : kMeters)
        if (meter_of(p, id) == nullptr) return false;
    return true;
}

std::vector<FinisherTipSource> collect_finisher_sources(const InsertController& inserts, uint64_t now_ns) {
    std::vector<FinisherTipSource> out;
    const model::EditState& e = *inserts.snapshot().edit;
    for (int strip = 0; strip < inserts.strip_count(); ++strip) {
        bool master = false;
        for (const model::Insert& ins : chain_of(e, strip, master)) {
            FinisherTipSource s;
            if (!read_source(inserts, ins, now_ns, s)) continue;
            s.strip = strip;
            s.on_master = master;
            s.name = inserts.strip_name(strip);
            out.push_back(std::move(s));
        }
    }
    return out;
}

std::vector<FinisherTipRow> finisher_tip_rows(const std::vector<FinisherTipSource>& sources, bool portuguese) {
    const tips::Lang lang = portuguese ? tips::Lang::Pt : tips::Lang::En;
    const FinisherTipSource* master = nullptr;
    std::vector<tips::Snapshot> tracks;
    for (const FinisherTipSource& s : sources) {
        if (s.on_master) {
            // The last capable insert of the Master's chain hears the mix
            // as it leaves: that one is the master's view.
            master = &s;
            continue;
        }
        tips::Snapshot snap;
        if (snapshot_of(s, false, snap)) tracks.push_back(std::move(snap));
    }
    std::vector<tips::Tip> found;
    tips::Snapshot master_snap;
    if (master != nullptr && snapshot_of(*master, true, master_snap))
        found = tips::make_tips(master_snap, tracks, tips::factory_tip_rules(), lang);
    else
        found = tips::make_track_tips(tracks, tips::factory_tip_rules(), lang);
    std::vector<FinisherTipRow> rows;
    for (const tips::Tip& t : found) rows.push_back(row_of(t, sources, master));
    return rows;
}

FinisherTipsController::FinisherTipsController(const InsertController& inserts, QObject* parent)
    : QObject(parent), inserts_(inserts), portuguese_(QLocale::system().language() == QLocale::Portuguese) {
    timer_.setInterval(250);
    connect(&timer_, &QTimer::timeout, this, [this] { refresh(steady_now_ns()); });
}

void FinisherTipsController::start() { timer_.start(); }

void FinisherTipsController::setExpanded(bool on) {
    if (expanded_ == on) return;
    expanded_ = on;
    emit expandedChanged();
}

void FinisherTipsController::setLanguage(const QString& code) {
    const bool pt = code.startsWith(QStringLiteral("pt"), Qt::CaseInsensitive);
    if (pt == portuguese_) return;
    portuguese_ = pt;
    ran_ = false;  // the next look rebuilds every text
    held_.clear();
    emit changed();
}

QString FinisherTipsController::title() const {
    return portuguese_ ? QStringLiteral("Dicas do Finisher") : QStringLiteral("Finisher tips");
}

QString FinisherTipsController::emptyText() const {
    return portuguese_ ? QStringLiteral("Nada a corrigir na mix agora.") : QStringLiteral("Nothing to fix in the mix right now.");
}

QString FinisherTipsController::showLabel() const {
    return portuguese_ ? QStringLiteral("Mostrar") : QStringLiteral("Show");
}

void FinisherTipsController::show(int index) {
    if (index < 0 || index >= static_cast<int>(rows_.size())) return;
    const FinisherTipRow& r = rows_[static_cast<std::size_t>(index)];
    if (r.strip < 0) return;
    emit showRequested(r.strip, r.slot, r.strip < inserts_.track_count());
}

bool FinisherTipsController::refresh(uint64_t now_ns) {
    if (ran_ && now_ns - last_ns_ < kMinIntervalNs) return false;
    ran_ = true;
    last_ns_ = now_ns;
    const std::vector<FinisherTipSource> sources = collect_finisher_sources(inserts_, now_ns);
    std::vector<FinisherTipRow> rows = finisher_tip_rows(sources, portuguese_);
    // A row that stopped firing a moment ago stays, with its last text.
    const auto same = [](const FinisherTipRow& a, const FinisherTipRow& b) {
        return a.rule == b.rule && a.target == b.target;
    };
    std::vector<std::pair<FinisherTipRow, uint64_t>> held;
    for (const FinisherTipRow& r : rows) held.emplace_back(r, now_ns);
    for (const auto& h : held_) {
        const bool again = std::any_of(rows.begin(), rows.end(), [&](const FinisherTipRow& r) { return same(r, h.first); });
        if (again || now_ns - h.second >= kHoldNs || sources.empty()) continue;
        held.push_back(h);
        rows.push_back(h.first);
    }
    held_ = std::move(held);
    std::stable_sort(rows.begin(), rows.end(),
                     [](const FinisherTipRow& a, const FinisherTipRow& b) { return a.severity > b.severity; });
    if (rows.size() > kMaxRows) rows.resize(kMaxRows);
    publish(rows, !sources.empty());
    return true;
}

void FinisherTipsController::publish(const std::vector<FinisherTipRow>& rows, bool available) {
    QVariantList list;
    for (const FinisherTipRow& r : rows) {
        QVariantMap m;
        m.insert(QStringLiteral("text"), r.text);
        m.insert(QStringLiteral("target"), r.target);
        m.insert(QStringLiteral("rule"), r.rule);
        m.insert(QStringLiteral("amountDb"), r.amount_db);
        m.insert(QStringLiteral("hasAmount"), r.amount_db > 0.0);
        m.insert(QStringLiteral("strip"), r.strip);
        m.insert(QStringLiteral("slot"), r.slot);
        m.insert(QStringLiteral("onMaster"), r.on_master);
        m.insert(QStringLiteral("canShow"), r.strip >= 0);
        list.push_back(m);
    }
    if (list == tips_ && available == available_) return;  // nothing to redraw
    rows_ = rows;
    tips_ = list;
    available_ = available;
    emit changed();
}

std::unique_ptr<FinisherTipsController> attach_finisher_tips(QQuickItem* root, const InsertController& inserts) {
    auto c = std::make_unique<FinisherTipsController>(inserts);
    root->setProperty("finisherTips", QVariant::fromValue(static_cast<QObject*>(c.get())));
    c->start();
    return c;
}

}  // namespace sonora::ui
