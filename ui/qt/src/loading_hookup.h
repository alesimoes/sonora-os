// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loading card's wiring onto the application's models (out of main()).
#pragma once

#include <QQuickView>
#include <functional>
#include <memory>

#include "loading_model.h"
#include "replica_document.h"
#include "session_model.h"

namespace sonora::ui {

struct LoadingSources {
    ReplicaDocument& document;
    SessionModel& session;
    // Whether a session asked for at launch is still to be sent.
    std::function<bool()> deciding;
    // Only the real engine brings inserts up; the fake has nothing to wait for.
    bool hosted = false;
};

// The model, on `view`'s root as `loading`, showing the launch from now.
// The caller feeds it the shell's catalog and frames.
std::unique_ptr<LoadingModel> attach_loading(QQuickView& view, LoadingSources sources);

}  // namespace sonora::ui
