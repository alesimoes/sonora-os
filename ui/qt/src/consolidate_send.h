// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one place the interface turns a consolidate request into the engine's
// session.consolidate command, shared by Consolidate and Render Clip Gain so
// the two cannot drift apart.
#pragma once

#include <QString>
#include <functional>
#include <string>
#include <vector>

#include "edit_controller.h"
#include "sonora/api/consolidate_argument.h"

namespace sonora::ui {

// Sends the requests, as one session.consolidate: one track as `track=`,
// several as `tracks=` (ADR-0288), which only an engine announcing
// api::kCapabilityConsolidateBatch takes; to another it refuses in the
// contract's words. With no engine it refuses, and says what could not be done.
inline bool send_consolidate(const std::function<void(const QString&, const QString&)>& send,
                             const std::vector<EditController::ConsolidateRequest>& reqs,
                             bool batch, const char* what, std::string& why) {
    if (!send) {
        why = std::string("no engine to render ") + what;
        return false;
    }
    if (reqs.empty()) {
        why = std::string("nothing to render into ") + what;
        return false;
    }
    if (reqs.size() > 1 && !batch) {
        why = api::kConsolidateOneTrackRefusal;
        return false;
    }
    const EditController::ConsolidateRequest& first = reqs.front();
    api::ConsolidateArgument arg;
    arg.track = first.track;
    arg.playlist = first.playlist;
    arg.start = first.start;
    arg.end = first.end;
    arg.name = first.name;
    for (std::size_t i = 1; i < reqs.size(); ++i) arg.extra.push_back({reqs[i].track, reqs[i].playlist});
    send(QStringLiteral("session.consolidate"),
         QString::fromStdString(api::format_consolidate_argument(arg)));
    return true;
}

}  // namespace sonora::ui
