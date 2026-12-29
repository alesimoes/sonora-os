// SPDX-License-Identifier: GPL-3.0-or-later
//
// The aux buses and VCAs the Mix window does not draw: kept by id in the
// track views, handed to the window by index (ADR-0130 amendment).
#include <memory>
#include <string>

#include "session_model.h"
#include "track_views.h"

namespace sonora::ui {

namespace {

std::string key(char kind, model::Id id) { return kind + std::to_string(id); }

template <typename Strips>
QList<int> hidden_among(const Strips& strips, char kind, const TrackViewStore& store,
                        const std::string& session_id) {
    QList<int> out;
    for (std::size_t i = 0; i < strips.size(); ++i) {
        if (store.strip_hidden(session_id, key(kind, strips[i].id))) out << static_cast<int>(i);
    }
    return out;
}

template <typename Strips>
bool set_among(const Strips& strips, char kind, TrackViewStore& store, const std::string& session_id,
               const QList<int>& indices, bool hidden) {
    bool changed = false;
    for (const int i : indices) {
        if (i < 0 || i >= static_cast<int>(strips.size())) continue;
        const std::string k = key(kind, strips[static_cast<std::size_t>(i)].id);
        if (store.strip_hidden(session_id, k) == hidden) continue;
        store.set_strip_hidden(session_id, k, hidden);
        changed = true;
    }
    return changed;
}

}  // namespace

TrackViewStore& SessionModel::strip_views() const {
    if (strip_views_ != nullptr) return *strip_views_;
    if (own_strip_views_ == nullptr) own_strip_views_ = std::make_shared<FakeTrackViewStore>();
    return *own_strip_views_;
}

void SessionModel::setStripViews(TrackViewStore* store) {
    strip_views_ = store;
    emit hiddenStripsChanged();
}

QList<int> SessionModel::hiddenBuses() const {
    return hidden_among(ctl_.snapshot().edit->buses, 'a', strip_views(),
                        ctl_.snapshot().settings.session_id);
}

QList<int> SessionModel::hiddenVcas() const {
    return hidden_among(ctl_.snapshot().edit->vcas, 'v', strip_views(),
                        ctl_.snapshot().settings.session_id);
}

void SessionModel::setBusesHidden(const QList<int>& buses, bool hidden) {
    if (set_among(ctl_.snapshot().edit->buses, 'a', strip_views(),
                  ctl_.snapshot().settings.session_id, buses, hidden))
        emit hiddenStripsChanged();
}

void SessionModel::setVcasHidden(const QList<int>& vcas, bool hidden) {
    if (set_among(ctl_.snapshot().edit->vcas, 'v', strip_views(),
                  ctl_.snapshot().settings.session_id, vcas, hidden))
        emit hiddenStripsChanged();
}

void SessionModel::showAllStrips() {
    strip_views().show_all_strips(ctl_.snapshot().settings.session_id);
    emit hiddenStripsChanged();
}

}  // namespace sonora::ui
