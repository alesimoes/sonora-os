// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which engine the interface talks to, and the link to it (out of main()):
// the real engine when one listens on the control socket; the provider's
// fake otherwise, said on screen, so nobody mistakes its synthetic tones for
// their inputs. The kiosk never falls back. An engine that listens but is
// still starting is waited for on a page of its own (engine_wait.h).
#pragma once

#include <QGuiApplication>
#include <QString>
#include <functional>
#include <memory>
#include <string>

#include "app_options.h"
#include "sonora/api/fake_engine.h"
#include "sonora/client/socket_engine.h"

namespace sonora::ui {

struct EngineLink {
    std::unique_ptr<api::EngineControl> backend;
    // Whichever of the two the backend is; the other is null.
    api::testing::FakeEngine* fake = nullptr;
    client::SocketEngine* socket = nullptr;
    // What the operator is told about the choice, when it is not the real engine.
    std::string notice;
};

// Fills `link`. Returns -1 to go on, or the process's exit status: the wait
// ended in a refusal, which `refuse` showed (its return value), or the
// operator closed its page (1). `on_waiting` runs before that page is shown.
int open_engine_link(const Options& opt, EngineLink& link, const std::function<int(const QString&)>& refuse,
                     const std::function<void()>& on_waiting = {});

}  // namespace sonora::ui
