// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild in the running application (ADR-0379): the controller on the
// engine, the shell's mix.plan.apply replies and, when the build has Mix
// Balance, the bus render through its bounce host.
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

#include "guitar_rebuild_controller.h"
#include "sonora/ui_mix_balance/mix_balance_runner.h"

class QQuickItem;

namespace sonora::ui {

class ControlAdapter;
class InsertController;
class ShellModel;

struct GuitarRebuildWiring {
    std::function<std::string()> engine_folder;
    std::function<std::size_t()> undo_depth;
    std::function<bool(std::string& why)> undo;
    // A whole-bus renderer; null: the build has no bounce host, Analyse says so.
    std::function<std::unique_ptr<ui_mix_balance::TrackRenderer>(std::string& why)> make_bus;
};

std::unique_ptr<GuitarRebuildController> wire_guitar_rebuild(QQuickItem* root, InsertController& inserts,
                                                              ControlAdapter& engine, ShellModel& model,
                                                              GuitarRebuildWiring w);

}  // namespace sonora::ui
