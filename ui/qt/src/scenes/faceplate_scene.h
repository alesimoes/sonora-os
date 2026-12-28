// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the faceplate scenes share: the Mix window with the kick's first
// insert described to the interface as one of our native processors
// (faceplate_catalog.h), its panel open and live. The demo's fake engine
// has no such processor, so the scene gives the catalog entry of the insert
// that is there the native's name, vendor, parameters and meters, keeping
// its id; the panel then draws the faceplate, and every control stands at
// its default. The levels are made up for the picture.
#pragma once

#include "faceplate_catalog_units.h"
#include "telemetry_scene.h"

namespace sonora::ui {

inline void show_faceplate(ShotContext& c, const api::PluginInfo& native, FrameMaker make) {
    when_open(c, [native](ShotContext& open) {
        api::PluginCatalog cat;
        cat.plugins = open.inserts.controller().plugins();
        for (api::PluginInfo& p : cat.plugins) {
            if (p.name != "Fake Compressor") continue;
            p.name = native.name;
            p.vendor = native.vendor;
            p.params = native.params;
            p.meters = native.meters;
            p.curves.clear();
        }
        open.inserts.onCatalog(cat);
    });
    show_plugin_panel(c, 0, 0, -1, std::move(make));
}

// Programme on a dynamics unit: some gain reduction, input and output.
inline api::PluginTelemetry dynamics_frame(double t) {
    api::PluginTelemetry f;
    f.meter_mask = 0b111;
    const float gr = std::max(0.0f, wander(t, 4.0, 2.4, 2.1));
    const float in = wander(t, -14.0, 3.0, 1.3);
    f.meters = {gr, in, in - gr + 2.0f};
    return f;
}

// The rack faceplate of the processor in plugins/native/<native>, live.
// `more` is what its meters after the output level read.
inline void show_rack_faceplate(ShotContext& c, const char* native, std::vector<float> more = {}) {
    for (const FaceRack& r : face_racks()) {
        if (std::string(r.native) != native) continue;
        const bool metered = r.meter;
        show_faceplate(c, facecat::real_entry(native).value_or(facecat::rack_entry(r)), [metered, more](double t) {
            api::PluginTelemetry f = dynamics_frame(t);
            if (!metered) {
                f.meter_mask = 0b11;
                f.meters.erase(f.meters.begin());
            }
            for (float v : more) {
                f.meter_mask |= 1u << f.meters.size();
                f.meters.push_back(v);
            }
            return f;
        });
        return;
    }
    std::fprintf(stderr, "sonora-ui: scene: no rack faceplate for %s\n", native);
}

}  // namespace sonora::ui
