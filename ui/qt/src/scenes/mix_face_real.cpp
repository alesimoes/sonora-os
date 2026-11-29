// SPDX-License-Identifier: GPL-3.0-or-later
//
// The three drawn faceplates on a real engine with the real bundles
// (sonora-ui --demo-on-engine --engine-socket S --scene mix-face-real-lume):
// the scene waits for the engine's own catalog to list the processor's LV2
// bundle (urn:sonora:native:<name>), puts it on the kick's last insert slot,
// opens its panel, and says on stderr what the interface made of the entry
// the plugin host scanned: the faceplate chosen, and any parameter the
// faceplate needs that the entry does not have. On the fake engine, whose
// catalog has no such bundle, it says so and shows nothing.
#include <cstdio>
#include <string>

#include "plugin_faceplate.h"
#include "telemetry_scene.h"

namespace sonora::ui {
namespace {

constexpr int kSlot = 9;  // J: the demo session leaves it empty

void report(const ShotContext& c, const api::PluginInfo& p) {
    const Faceplate* face = faceplate_for(p);
    std::string keys;
    for (const api::PluginParam& q : p.params) keys += (keys.empty() ? "" : " ") + q.key;
    std::fprintf(stderr, "sonora-ui: real faceplate: id=%s name=\"%s\" vendor=\"%s\" params=%zu [%s] meters=%zu\n",
                 p.id.c_str(), p.name.c_str(), p.vendor.c_str(), p.params.size(), keys.c_str(), p.meters.size());
    std::fprintf(stderr, "sonora-ui: real faceplate: chosen=%s panel=%s\n",
                 face != nullptr ? face->product.c_str() : "(none: generic panel)",
                 qPrintable(c.inserts.panelFaceplate()));
}

// The catalog arrives a moment after the link, the scan a moment after that.
void when_listed(ShotContext c, std::string id, int tries) {
    const auto& plugins = c.inserts.controller().plugins();
    // The mono bundle for a mono track, the stereo one for a stereo track: the
    // engine refuses the other, and the scene then tries the one it did not.
    for (std::size_t i = 0; i < plugins.size(); ++i) {
        if (plugins[i].id != id && plugins[i].id != id + "-mono") continue;
        std::string why;
        if (!c.inserts.controller().add(0, kSlot, static_cast<int>(i), why)) {
            std::fprintf(stderr, "sonora-ui: real faceplate: cannot add %s: %s\n", plugins[i].id.c_str(), why.c_str());
            continue;
        }
        const api::PluginInfo info = plugins[i];
        QTimer::singleShot(1500, &c.view, [c, info]() {
            if (!c.inserts.controller().slot(0, kSlot).present) {
                std::fprintf(stderr, "sonora-ui: real faceplate: the insert did not arrive\n");
                return;
            }
            c.inserts.openPanel(0, kSlot);
            report(c, info);
        });
        return;
    }
    if (tries >= 60) {
        std::fprintf(stderr, "sonora-ui: real faceplate: the engine's catalog (%zu entries) has no %s\n",
                     plugins.size(), id.c_str());
        return;
    }
    QTimer::singleShot(250, &c.view, [c, id, tries]() { when_listed(c, id, tries + 1); });
}

ShotScene real(const char* product, const char* native) {
    ShotScene s;
    s.name = QStringLiteral("mix-face-real-") + QString::fromLatin1(product);
    s.window = QStringLiteral("mix");
    const std::string id = std::string("urn:sonora:native:") + native;
    s.apply = [id](ShotContext& c) {
        when_open(c, [id](ShotContext& open) { when_listed(open, id, 0); });
    };
    return s;
}

const ShotRegistrar lume{[] { return real("lume", "opto"); }()};
const ShotRegistrar talon{[] { return real("talon", "fet"); }()};
const ShotRegistrar aurea{[] { return real("aurea", "passiveeq"); }()};

}  // namespace
}  // namespace sonora::ui
