// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the scenes of the two declared panel layouts share (the banded panel,
// ADR-0308, and the trim panel, ADR-0345): the Mix window with the kick's
// first insert described to the interface as the fake engine's banded or
// trim plug-in, its panel open. The demo's fake engine has neither on a
// slot, so the scene gives the catalog entry of the insert that is there
// the other's name, parameters, meters, curves and layout, keeping its id;
// every control stands at its default. The frames are made up for the picture.
#pragma once

#include "sonora/api/fake_engine.h"
#include "telemetry_scene.h"

namespace sonora::ui {

inline void show_layout_panel(ShotContext& c, const api::PluginInfo& as, FrameMaker make) {
    when_open(c, [as](ShotContext& open) {
        api::PluginCatalog cat;
        cat.plugins = open.inserts.controller().plugins();
        for (api::PluginInfo& p : cat.plugins) {
            if (p.name != "Fake Compressor") continue;
            p.name = as.name;
            p.params = as.params;
            p.meters = as.meters;
            p.curves = as.curves;
            p.layout = as.layout;
        }
        open.inserts.onCatalog(cat);
    });
    show_plugin_panel(c, 0, 0, -1, std::move(make));
}

}  // namespace sonora::ui
