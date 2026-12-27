// SPDX-License-Identifier: GPL-3.0-or-later
#include "warp_controller.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "model_access.h"
#include "session_model_support.h"
#include "sonora/ui_groove/onset_source.h"
#include "time_format.h"

namespace sonora::ui {

using namespace model;

namespace {

constexpr GridValue kGrids[] = {GridValue::Beat, GridValue::Eighth, GridValue::Sixteenth};
constexpr double kReachMs = 80.0;

QString grid_name(GridValue g) {
    return QStringLiteral("Grid ") + QString::fromLatin1(grid_value_name(g));
}

// Finer than the groove's 5 ms: a move is audible at that size.
OnsetParams follow_onsets() {
    OnsetParams p;
    p.bucket_ms = 2.0;
    return p;
}

const TrackEdit* track_of(const Snapshot& s, Id id) {
    for (const auto& t : s.edit->tracks) {
        if (t->id == id) return t.get();
    }
    return nullptr;
}

// Heard and near the clip: what a player could have been following.
std::vector<const Region*> audio_near(const TrackEdit& t, const Region& clip, Frames reach) {
    std::vector<const Region*> out;
    const Playlist* p = active_playlist(&t);
    if (p == nullptr) return out;
    for (const Region& r : p->regions) {
        if (r.mute || r.channels.empty()) continue;
        if (r.position < clip.end() + reach && r.end() > clip.position - reach) out.push_back(&r);
    }
    return out;
}

}  // namespace

std::uint32_t WarpController::rate() const { return ctl_.snapshot().settings.sample_rate; }

QString WarpController::regionLength() const {
    if (rate() == 0) return {};
    return QString::number(static_cast<double>(opened_.length) / rate(), 'f', 3) + QStringLiteral(" s");
}

QString WarpController::list_of(const std::vector<api::WarpMarker>& markers) {
    QStringList parts;
    for (const api::WarpMarker& m : markers) {
        parts << QString::number(m.source) + QLatin1Char(':') + QString::number(m.target);
    }
    return parts.join(QLatin1Char(','));
}

bool WarpController::open(std::string& why) {
    if (ctl_.selection().picking() && ctl_.clips_in_hand().size() > 1) {
        why = "Warp works on one clip at a time; select only the one that is off";
        return false;
    }
    const Region* r = ctl_.selected_region(why);
    if (r == nullptr) return false;
    if (r->channels.empty()) {
        why = "\"" + r->name + "\" is not an audio clip; only audio can be warped";
        return false;
    }
    std::string missing;
    unavailable_ = ctl_.can_stretch(missing) ? QString() : q(missing);
    const bool same = markers_.region() == r->id && opened_.length == r->length &&
                      opened_.source_offset == r->source_offset && opened_.channels == r->channels;
    opened_ = *r;
    name_ = q(r->name);
    if (!same) markers_.reset(r->id, r->length);
    proposals_ = {};
    summary_.clear();
    list_references(*r);
    emit changed();
    return true;
}

void WarpController::list_references(const Region& r) {
    references_.clear();
    reference_tracks_.clear();
    const Snapshot& s = ctl_.snapshot();
    const TrackEdit* own = nullptr;
    find_region(s, r.id, &own);
    for (const auto& t : s.edit->tracks) {
        if (t.get() == own || audio_near(*t, r, 0).empty()) continue;
        references_ << q(t->name);
        reference_tracks_.push_back(t->id);
    }
    for (const GridValue g : kGrids) references_ << grid_name(g);
}

const Region* WarpController::clip(std::string& why) const {
    const Region* r = find_region(ctl_.snapshot(), opened_.id);
    if (r != nullptr && r->position == opened_.position && r->length == opened_.length &&
        r->source_offset == opened_.source_offset && r->channels == opened_.channels) {
        return r;
    }
    why = "the clip changed since this panel opened; close it and open Warp again";
    return nullptr;
}

QVariantList WarpController::markers() const {
    QVariantList out;
    for (const WarpMarkerRow& row : markers_.rows(rate())) {
        out << QVariantMap{{QStringLiteral("from"), q(row.from)},
                           {QStringLiteral("to"), q(row.to)},
                           {QStringLiteral("speed"), q(row.speed)}};
    }
    return out;
}

QString WarpController::addMarkerAtCursor() {
    std::string why;
    const Region* r = clip(why);
    if (r == nullptr) return q(why);
    const Frames at = ctl_.selection().insertion - r->position;
    if (at <= 0 || at >= r->length) {
        return QStringLiteral("put the cursor inside the clip, on the hit to hold or move, first");
    }
    // The end is held with the first marker, or moving one hit would move
    // everything after it.
    const bool first = markers_.empty();
    if (!markers_.add(at, at, why)) return q(why);
    if (first && !markers_.add(r->length, r->length, why)) return q(why);
    emit changed();
    return {};
}

QString WarpController::moveMarker(int index, double ms) {
    std::string why;
    if (clip(why) == nullptr) return q(why);
    if (index < 0 || index >= static_cast<int>(markers_.markers().size())) return {};
    const auto i = static_cast<std::size_t>(index);
    const auto by = static_cast<Frames>(std::llround(ms * rate() / 1000.0));
    if (!markers_.move(i, markers_.markers()[i].target + by, why)) return q(why);
    emit changed();
    return {};
}

QString WarpController::removeMarker(int index) {
    std::string why;
    if (index < 0 || !markers_.remove(static_cast<std::size_t>(index), why)) return q(why);
    emit changed();
    return {};
}

bool WarpController::track_hits(const QString& name, const Region& r, std::vector<std::int64_t>& out,
                                std::string& why) const {
    const auto row = references_.indexOf(name);
    const TrackEdit* t = row >= 0 && row < static_cast<qsizetype>(reference_tracks_.size())
                             ? track_of(ctl_.snapshot(), reference_tracks_[static_cast<std::size_t>(row)])
                             : nullptr;
    if (t == nullptr) {
        why = "choose the track that was played right, or the grid, to follow";
        return false;
    }
    const auto reach = static_cast<Frames>(kReachMs * rate() / 1000.0);
    const PeakOnsetSource source(peaks_, follow_onsets());
    for (const Region* other : audio_near(*t, r, reach)) {
        for (const SourceRef& c : other->channels) {
            if (peaks_.ready(c.source)) continue;
            why = "the waveform of \"" + other->name + "\" is still being read; try again in a moment";
            return false;
        }
        // A silent clip has no hits to follow, which its neighbours may have.
        std::vector<Frames> found;
        std::string silent;
        if (!source.onsets(*other, rate(), found, silent)) continue;
        for (const Frames f : found) {
            if (f >= r.position - reach && f <= r.end() + reach) out.push_back(f - r.position);
        }
    }
    std::sort(out.begin(), out.end());
    if (!out.empty()) return true;
    why = "no hits were found on \"" + t->name + "\" under this clip";
    return false;
}

void WarpController::grid_hits(int grid, const Region& r, std::vector<std::int64_t>& out) const {
    std::vector<GridLine> lines;
    const double reach = kReachMs * rate() / 1000.0;
    grid_lines(std::max(0.0, static_cast<double>(r.position) - reach),
               static_cast<double>(r.end()) + reach, kGrids[grid], false, ctl_.snapshot().settings,
               lines, 65536);
    for (const GridLine& l : lines) out.push_back(std::llround(l.frame) - r.position);
    out.erase(std::unique(out.begin(), out.end()), out.end());
}

QString WarpController::findHits(const QString& reference, double toleranceMs, int strength) {
    proposals_ = {};
    summary_.clear();
    emit changed();
    std::string why;
    const Region* r = clip(why);
    if (r == nullptr) return q(why);
    std::vector<Frames> own;
    if (!PeakOnsetSource(peaks_, follow_onsets()).onsets(*r, rate(), own, why)) return q(why);
    std::vector<std::int64_t> hits, target;
    for (const Frames f : own) hits.push_back(f - r->position);
    const int grids = static_cast<int>(std::size(kGrids));
    const int grid = static_cast<int>(references_.indexOf(reference)) -
                     static_cast<int>(reference_tracks_.size());
    if (grid >= 0 && grid < grids) {
        grid_hits(grid, *r, target);
    } else if (!track_hits(reference, *r, target, why)) {
        return q(why);
    }
    FollowSettings s;
    s.tolerance = std::llround(std::max(0.0, toleranceMs) * rate() / 1000.0);
    s.reach = std::llround(kReachMs * rate() / 1000.0);
    s.strength = std::clamp(strength, 1, 100);
    proposals_ = propose_moves(hits, target, r->length, s);
    summary_ = QStringLiteral("%1 off, %2 on time, %3 with nothing to follow")
                   .arg(proposals_.moves.size())
                   .arg(proposals_.kept.size())
                   .arg(proposals_.alone.size());
    emit changed();
    return {};
}

QVariantList WarpController::proposals() const {
    QVariantList out;
    const double per_ms = rate() / 1000.0;
    if (per_ms <= 0.0) return out;
    for (const TimingMove& m : proposals_.moves) {
        const double ms = static_cast<double>(m.to - m.from) / per_ms;
        out << QVariantMap{
            {QStringLiteral("at"), QString::number(static_cast<double>(m.from) / rate(), 'f', 3) +
                                       QStringLiteral(" s")},
            {QStringLiteral("offset"), QString::number(std::fabs(ms), 'f', 1) +
                                           (ms < 0 ? QStringLiteral(" ms earlier")
                                                   : QStringLiteral(" ms later"))},
            {QStringLiteral("accepted"), m.accepted},
            {QStringLiteral("doubled"), m.doubled}};
    }
    return out;
}

void WarpController::setAccepted(int index, bool accepted) {
    if (index < 0 || index >= static_cast<int>(proposals_.moves.size())) return;
    proposals_.moves[static_cast<std::size_t>(index)].accepted = accepted;
    emit changed();
}

QVariantMap WarpController::followList() const {
    std::string why;
    std::vector<api::WarpMarker> list;
    const bool ok = clip(why) != nullptr && warp_markers_of(proposals_, list, why);
    return {{QStringLiteral("words"), ok ? list_of(list) : QString()},
            {QStringLiteral("problem"), ok ? QString() : q(why)}};
}

void WarpController::sent() {
    markers_.reset(0, 0);
    proposals_ = {};
    summary_.clear();
    emit changed();
}

}  // namespace sonora::ui
