// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/drumkit/factory.h"

#include <cmath>
#include <utility>

#include "sonora/drumkit/kit_file.h"
#include "sonora/dsp/drum_anchor.h"
#include "synth.h"

namespace sonora::drumkit {

namespace {

// Softest first: how hard, and the peak it reaches.
struct Layer {
    double hardness, peak_db;
};
constexpr Layer kLayers[kFactoryLayers] = {{0.25, -12.0}, {0.6, -6.0}, {1.0, -1.0}};

Sample make_sample(Drum drum, std::uint32_t layer, std::uint32_t rr) {
    factory::Stroke stroke;
    stroke.hardness = kLayers[layer].hardness;
    stroke.round_robin = rr;
    stroke.seed = 0x9E3779B9u * (1u + rr + 8u * layer + (drum == Drum::Snare ? 64u : 0u));
    const double peak = std::pow(10.0, kLayers[layer].peak_db / 20.0);

    Sample s;
    s.drum = drum;
    s.layer = layer;
    s.round_robin = rr;
    s.audio = drum == Drum::Kick ? factory::render_kick(stroke, peak) : factory::render_snare(stroke, peak);
    s.level_db = static_cast<float>(kLayers[layer].peak_db);
    std::vector<float> scratch(s.audio.size());
    const dsp::DrumAnchor anchor =
        dsp::find_hit_anchor(s.audio.data(), s.audio.size(), factory::kRate, scratch.data());
    s.anchor_frame = static_cast<float>(anchor.frame);
    return s;
}

}  // namespace

DrumKit make_factory_kit() {
    DrumKit kit;
    kit.name = kFactoryKitName;
    kit.source_note = kFactoryKitNote;
    for (const Drum drum : {Drum::Kick, Drum::Snare})
        for (std::uint32_t layer = 0; layer < kFactoryLayers; ++layer)
            for (std::uint32_t rr = 0; rr < kFactoryRoundRobins; ++rr)
                kit.samples.push_back(make_sample(drum, layer, rr));
    return kit;
}

bool ensure_factory_kit(KitFolders& folders, std::string& path, std::string& error) {
    if (folders.factory.empty()) {
        if (folders.user.empty()) {
            error = "There is no folder for the factory kit: no home directory is known.";
            return false;
        }
        folders.factory = folders.user + "-factory";
    }
    path = folders.factory + "/as-factory-kit." + kKitExtension;
    KitInfo info;
    std::string ignored;  // missing, damaged or old: written again either way
    if (read_kit_info(path, info, ignored) && info.source_note == kFactoryKitNote) return true;
    return write_kit(path, make_factory_kit(), error);
}

}  // namespace sonora::drumkit
