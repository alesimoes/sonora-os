// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Guitar Layer in the running application (ADR-0381): the controller on the
// engine, the shell's mix.plan.apply replies and, when the build has Mix
// Balance, the guitar strip's render through its bounce host (the seam Guitar
// Rebuild uses).
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

#include "guitar_layer_controller.h"
#include "sonora/ui_mix_balance/mix_balance_runner.h"

class QQuickItem;

namespace sonora::ui {

class ControlAdapter;
class InsertController;
class ShellModel;

struct GuitarLayerWiring {
    std::function<std::string()> engine_folder;
    std::function<std::size_t()> undo_depth;
    std::function<bool(std::string& why)> undo;
    // A whole-strip renderer; null: the build has no bounce host, Analyze says so.
    std::function<std::unique_ptr<ui_mix_balance::TrackRenderer>(std::string& why)> make_bus;
};

std::unique_ptr<GuitarLayerController> wire_guitar_layer(QQuickItem* root, InsertController& inserts,
                                                         ControlAdapter& engine, ShellModel& model,
                                                         GuitarLayerWiring w);

}  // namespace sonora::ui
