// SPDX-License-Identifier: GPL-3.0-or-later
#include "loading_model.h"

#include <utility>

namespace sonora::ui {

LoadingModel::LoadingModel(QString product, QString version, Facts facts, QObject* parent)
    : QObject(parent), product_(std::move(product)), version_(std::move(version)), facts_(std::move(facts)) {}

void LoadingModel::startup() {
    progress_.begin(LoadingProgress::Reason::Startup);
    emit changed();
}

void LoadingModel::onSessionOpened() {
    progress_.begin(LoadingProgress::Reason::Open);
    emit changed();
}

void LoadingModel::onOpenNotice(const QString& text) {
    if (!text.isEmpty()) dismiss();
}

void LoadingModel::onCatalog(uint64_t generation) { scanning_ = generation == 0; }

void LoadingModel::onFrame(const EngineFrame& frame, bool alive) {
    // A torn read says nothing; the next one will.
    if (alive && frame.transport.stale) return;
    LoadFacts facts = facts_(frame);
    facts.scanning = scanning_;
    if (!facts.rate_pending) put_away_ = false;
    // An open that has to restart the engine says so before it has loaded.
    // Not while the engine is away: a card ended for that returns with it.
    if (facts.rate_pending && alive && !put_away_) progress_.begin(LoadingProgress::Reason::Open);
    if (!progress_.active()) return;
    progress_.step(facts, alive);
    emit changed();
}

void LoadingModel::dismiss() {
    put_away_ = true;
    if (!progress_.active()) return;
    progress_.dismiss();
    emit changed();
}

}  // namespace sonora::ui
