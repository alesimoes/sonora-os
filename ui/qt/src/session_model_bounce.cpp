// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Bounce window's Source block lists and warns about (ADR-0263):
// the buses the tracks go out on, and the active inserts a source reaches.
// It reads the replicated model only. The engine owns the rule of what a
// bus carries (a track goes out on a bus directly or through other buses);
// this repeats the walk to label rows, and the engine refuses what it cannot
// render.
#include <QVariantMap>
#include <algorithm>
#include <set>
#include <vector>

#include "session_model.h"
#include "session_model_support.h"
#include "sonora/api/bounce_offline.h"

namespace sonora::ui {

using namespace model;

namespace {

bool audible_audio(const Snapshot& s, const TrackEdit& t) {
    if (t.kind != TrackKind::Audio) return false;
    const TrackMix* m = s.mix.find(t.id);
    return m == nullptr || !m->mute;
}

const Bus* bus_of(const Snapshot& s, Id id) {
    for (const Bus& b : s.edit->buses) {
        if (b.id == id) return &b;
    }
    return nullptr;
}

// The buses a track's output passes through, bounded by the bus count so a
// loop in a damaged document ends.
std::vector<const Bus*> path_of(const Snapshot& s, const TrackEdit& t) {
    std::vector<const Bus*> out;
    Id at = t.output;
    for (std::size_t hops = 0; hops <= s.edit->buses.size(); ++hops) {
        const Bus* b = at == kMasterOutput ? nullptr : bus_of(s, at);
        if (b == nullptr) break;
        out.push_back(b);
        at = b->output;
    }
    return out;
}

bool goes_out_on(const Snapshot& s, const TrackEdit& t, Id output) {
    if (output == kMasterOutput) return true;
    const auto path = path_of(s, t);
    return std::any_of(path.begin(), path.end(), [&](const Bus* b) { return b->id == output; });
}

std::set<Id> ids_of(const QVariantList& ids) {
    std::set<Id> out;
    for (const QVariant& v : ids) out.insert(v.toULongLong());
    return out;
}

void add_active(const std::vector<Insert>& inserts, const std::string& strip, QStringList& out) {
    for (const Insert& in : inserts) {
        if (!in.active) continue;
        out << q(in.plugin.name) + QStringLiteral(" on ") + q(strip);
    }
}

std::string catalog_key(model::PluginFormat f, const std::string& id) {
    return std::to_string(static_cast<int>(f)) + ":" + id;
}

}  // namespace

QVariantList SessionModel::bounceOutputs() const {
    QVariantList out;
    const Snapshot& s = ctl_.snapshot();
    int n = 0;
    for (const Bus& b : s.edit->buses) {
        ++n;
        int count = 0;
        for (const auto& t : s.edit->tracks) {
            if (audible_audio(s, *t) && goes_out_on(s, *t, b.id)) ++count;
        }
        if (count == 0) continue;
        QVariantMap row;
        row.insert(QStringLiteral("id"), QString::number(b.id));
        row.insert(QStringLiteral("name"),
                   QStringLiteral("Bus %1").arg(n) +
                       (b.name.empty() ? QString() : QStringLiteral(" - ") + q(b.name)));
        row.insert(QStringLiteral("tracks"), count);
        out.push_back(row);
    }
    return out;
}

// Calls `fn(inserts, strip name)` for each strip a source reaches: the
// tracks' own chains and the buses they pass through, each bus once.
void SessionModel::forBounceStrips(
    const QString& kind, const QVariantList& ids,
    const std::function<void(const std::vector<Insert>&, const std::string&)>& fn) const {
    const Snapshot& s = ctl_.snapshot();
    const std::set<Id> named = ids_of(ids);
    const bool output = kind == QStringLiteral("output");
    const bool tracks = kind == QStringLiteral("tracks");
    std::set<Id> seen_buses;
    for (const auto& t : s.edit->tracks) {
        if (!audible_audio(s, *t)) continue;
        if (tracks && named.count(t->id) == 0) continue;
        if (output && std::none_of(named.begin(), named.end(),
                                   [&](Id id) { return goes_out_on(s, *t, id); })) {
            continue;
        }
        fn(t->inserts, t->name);
        for (const Bus* b : path_of(s, *t)) {
            if (seen_buses.insert(b->id).second) fn(b->inserts, b->name);
        }
    }
}

QStringList SessionModel::bounceActiveInserts(const QString& kind, const QVariantList& ids) const {
    QStringList out;
    forBounceStrips(kind, ids, [&](const std::vector<Insert>& in, const std::string& strip) {
        add_active(in, strip, out);
    });
    return out;
}

void SessionModel::setBounceCatalog(const api::PluginCatalog& catalog) {
    realtime_only_.clear();
    for (const api::PluginInfo& p : catalog.plugins) {
        std::string why;
        if (api::plugin_offline_ok(p, why)) continue;
        const model::PluginFormat f = p.format == api::PluginFormat::Vst3 ? model::PluginFormat::Vst3
                                                                              : model::PluginFormat::Lv2;
        realtime_only_[catalog_key(f, p.id)] = why;
    }
    emit contentChanged();
}

QStringList SessionModel::bounceRealTimeOnlyInserts(const QString& kind,
                                                    const QVariantList& ids) const {
    QStringList out;
    if (realtime_only_.empty()) return out;
    forBounceStrips(kind, ids, [&](const std::vector<Insert>& inserts, const std::string&) {
        for (const Insert& in : inserts) {
            if (!in.active) continue;
            const auto it = realtime_only_.find(catalog_key(in.plugin.format, in.plugin.id));
            if (it == realtime_only_.end()) continue;
            const QString why = q(it->second);
            if (!out.contains(why)) out << why;
        }
    });
    return out;
}

}  // namespace sonora::ui
