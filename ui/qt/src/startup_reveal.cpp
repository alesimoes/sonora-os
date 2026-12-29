// SPDX-License-Identifier: GPL-3.0-or-later
#include "startup_reveal.h"

#include <utility>

namespace sonora::ui {

StartupReveal::StartupReveal(LoadingModel& loading, Hooks hooks, QObject* parent)
    : QObject(parent), loading_(loading), hooks_(std::move(hooks)) {
    connect(&loading_, &LoadingModel::changed, this, &StartupReveal::check);
}

void StartupReveal::check() {
    if (revealed_) return;
    if (loading_.busy() && !(hooks_.needs_operator && hooks_.needs_operator())) {
        if (hooks_.report) hooks_.report(loading_.stage(), loading_.progress());
        return;
    }
    revealed_ = true;
    if (hooks_.reveal) hooks_.reveal();
}

void StartupReveal::skip() {
    loading_.dismiss();
    check();
}

}  // namespace sonora::ui
