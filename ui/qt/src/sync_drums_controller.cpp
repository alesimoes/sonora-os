// SPDX-License-Identifier: GPL-3.0-or-later
#include "sync_drums_controller.h"

#include <QVariantMap>
#include <cstdio>
#include <utility>

namespace sonora::ui {

namespace st = sonora::ui_sync_tracks;

namespace {

QString text(const std::string& s) { return QString::fromStdString(s); }

}  // namespace

SyncDrumsController::SyncDrumsController(EditController& edit, Host host, QObject* parent)
    : QObject(parent), edit_(edit), host_(std::move(host)) {}

std::vector<std::uint64_t> SyncDrumsController::audio_ids() const {
    std::vector<std::uint64_t> ids;
    const auto& s = edit_.snapshot();
    if (s.edit)
        for (const auto& t : s.edit->tracks)
            if (t->kind == model::TrackKind::Audio) ids.push_back(t->id);
    return ids;
}

QString SyncDrumsController::track_name(std::uint64_t id) const {
    const auto& s = edit_.snapshot();
    if (s.edit)
        for (const auto& t : s.edit->tracks)
            if (t->id == id) return text(t->name);
    return QStringLiteral("Track %1").arg(static_cast<qulonglong>(id));
}

QVariantList SyncDrumsController::kit() const {
    QVariantList out;
    for (const auto& m : kit_.members()) {
        QVariantMap row;
        row.insert("id", QString::number(static_cast<qulonglong>(m.id)));
        row.insert("name", track_name(m.id));
        row.insert("role", text(m.role));
        row.insert("ticked", m.ticked);
        row.insert("proposed", m.proposed);
        row.insert("linked", m.linked_to ? track_name(m.linked_to) : QString());
        out.push_back(row);
    }
    return out;
}

QString SyncDrumsController::writeLabel() const {
    return QStringLiteral("Write the tempo map (%1 %2)").arg(window_count_).arg(QLatin1String(window_count_ == 1 ? "window" : "windows"));
}

bool SyncDrumsController::canRestoreTempo() const {
    std::string why;
    return !locked() && st::sync_tempo_restorable(memory_, edit_.snapshot().settings.tempo, why);
}

bool SyncDrumsController::analysedOnKit() const {
    return align_ && has_report_ && kit_.confirmed() && !run_kit_.empty() && run_kit_ == kit_.ticked();
}

void SyncDrumsController::setup_changed() {
    if (host_.setup_changed) host_.setup_changed();
}

bool SyncDrumsController::musicalWarning() const {
    // Content placed in musical time moves against the audio when the map
    // changes (design 18.4): warn while the box is on and any is there.
    if (!write_map_) return false;
    const auto& s = edit_.snapshot();
    if (s.edit)
        for (const auto& t : s.edit->tracks)
            if (t->kind != model::TrackKind::Audio) return true;
    return false;
}

void SyncDrumsController::setAlignDrums(bool on) {
    if (locked() || on == align_) return;
    align_ = on;
    if (!on) {
        write_map_ = false;
        kit_.reset();
        run_kit_.clear();
        clear_report();
    }
    emit changed();
    setup_changed();
}

void SyncDrumsController::setKitPreset(const QString& name) {
    st::KitPreset p = preset_;
    if (locked() || !st::kit_preset_from(name.toStdString(), p) || p == preset_) return;
    preset_ = p;
    emit changed();
    setup_changed();
}

void SyncDrumsController::setKitTicked(const QString& id, bool on) {
    bool ok = false;
    const qulonglong n = id.toULongLong(&ok);
    if (locked() || !ok || !kit_.tick(n, on)) return;
    emit changed();
}

void SyncDrumsController::confirmKit() {
    if (locked()) return;
    if (!kit_.confirm()) {
        if (host_.notice) host_.notice("Tick at least one track for the kit, then confirm.");
        return;
    }
    emit changed();
}

void SyncDrumsController::setWriteTempoMap(bool on) {
    if (locked() || !align_ || on == write_map_) return;
    write_map_ = on;
    emit changed();
    setup_changed();
}

void SyncDrumsController::restoreTempo() {
    if (locked()) return;
    std::string why;
    if (!st::sync_tempo_restorable(memory_, edit_.snapshot().settings.tempo, why) ||
        !edit_.submit_tempo(memory_.previous, why)) {
        if (host_.notice) host_.notice("The previous tempo was not restored: " + why);
        return;
    }
    memory_.clear();
    if (host_.notice) host_.notice("The previous tempo is back. Undo Tempo takes it back again.");
    emit changed();
}

void SyncDrumsController::locateRunover(int index) {
    if (index < 0 || index >= runovers_.size()) return;
    edit_.locate_to(runovers_[index].toMap().value("frame").toLongLong());
}

void SyncDrumsController::reset() {
    align_ = false;
    preset_ = st::KitPreset::minimal;
    kit_.reset();
    write_map_ = false;
    memory_.clear();
    run_kit_.clear();
    clear_report();
}

void SyncDrumsController::clear_report() {
    has_report_ = false;
    drums_line_.clear();
    one_tempo_.clear();
    figures_.clear();
    windows_.clear();
    runovers_.clear();
    window_count_ = 0;
    emit changed();
}

void SyncDrumsController::take_report(const analyze::SyncReport& r) {
    clear_report();
    if (!align_ || !r.has_phase2) return;
    const auto& p = r.phase2;
    has_report_ = true;
    // A run on the confirmed list keeps it confirmed; any other proposal is
    // shown afresh and must be confirmed again.
    if (!kit_.matches(p)) kit_.propose(p, audio_ids());
    char buf[128];
    std::snprintf(buf, sizeof buf, "%d backbone hits, %d ghost notes, beat scatter %.1f ms", p.backbone_hits,
                  p.ghost_hits, p.scatter_ms);
    drums_line_ = QString::fromLatin1(buf);
    for (const auto& w : p.windows) {
        QVariantMap row;
        row.insert("text", text(st::sync_window_text(w)));
        row.insert("used", w.confidence >= analyze::kSyncWindowMinConfidence);
        windows_.push_back(row);
    }
    window_count_ = static_cast<int>(p.windows.size());
    one_tempo_ = text(st::sync_one_tempo_text(p));
    for (const auto& ro : p.runovers) {
        QVariantMap row;
        row.insert("text", text(st::sync_runover_text(ro)));
        row.insert("frame", static_cast<qlonglong>(ro.frame));
        row.insert("fixed", ro.outcome == "fixed");
        runovers_.push_back(row);
    }
    figures_ = text(st::sync_kit_figures_text(p.kit));
    emit changed();
}

void SyncDrumsController::fill(st::SyncJobRequest& req) {
    req.align_drums = align_;
    run_kit_.clear();
    if (!align_) return;
    req.kit_preset = st::kit_preset_name(preset_);
    if (kit_.confirmed()) req.kit = kit_.ticked();
    req.write_tempo_map = write_map_;
    run_kit_ = req.kit;
}

std::string SyncDrumsController::apply_blocker(const analyze::SyncReport& r) const {
    if (!align_ && !r.has_phase2) return {};
    if (!align_) return "Align drums was switched off after this analysis. Analyse again.";
    std::string blocker = st::kit_apply_blocker(r, kit_, write_map_);
    // A list confirmed after a run without it matches the proposal, but
    // that run only proposed it: it moved no hit ("0 of 0 hits moved").
    if (blocker.empty() && run_kit_ != kit_.ticked())
        blocker = "The kit was confirmed after this analysis, which only proposed it. Analyse again on the confirmed kit.";
    return blocker;
}

bool SyncDrumsController::write_map_before_apply(const analyze::SyncReport& r, std::string& why) {
    if (!align_ || !write_map_) return true;
    std::vector<model::TempoEntry> map;
    if (!st::sync_tempo_map(r, map, why)) return false;
    std::vector<model::TempoEntry> previous = edit_.snapshot().settings.tempo;
    if (!edit_.submit_tempo(map, why)) return false;
    memory_.held = true;
    memory_.previous = std::move(previous);
    memory_.written = edit_.snapshot().settings.tempo;
    emit changed();
    return true;
}

}  // namespace sonora::ui
