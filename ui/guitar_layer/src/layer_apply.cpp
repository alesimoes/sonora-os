// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_guitar_layer/layer_apply.h"

#include "sonora/model/layer_track.h"

namespace sonora::ui_guitar_layer {

bool build_layer_members(const api::LayerAnalysis& a, const PlaceTarget& t,
                         const std::function<model::Id()>& reserve_id, std::vector<model::Operation>& out,
                         std::string& why) {
    if (!api::validate_layer_analysis(a, why)) return false;
    if (!a.render.rendered()) {
        why = "the layer has not been rendered";
        return false;
    }
    if (t.channels != 1 || !t.floating || t.frames != std::uint64_t(a.length)) {
        why = "the rendered file " + a.render.audio_file + " is not the render (mono float, " +
              std::to_string(a.length) + " frames)";
        return false;
    }
    model::LayerFile f;
    f.path = a.render.audio_file;
    f.track_name = a.render.track_name;
    f.length = static_cast<model::Frames>(t.frames);
    f.position = static_cast<model::Frames>(t.position);
    f.output = t.output;
    f.bus_names = t.bus_names;
    out = model::layer_track_members(model::layer_track_ops(f, reserve_id));
    return true;
}

std::string sidecar_path(const std::string& session_folder, const std::string& source_name, int n) {
    std::string stem = api::layer_file_stem(source_name);
    if (n >= 2) stem += " " + std::to_string(n);
    return session_folder + "/Audio Files/" + stem + api::kLayerSidecarSuffix;
}

bool read_newest_sidecar(const std::string& session_folder, const std::string& source_name,
                         const std::function<bool(const std::string&, std::string&)>& read, std::string& text) {
    bool found = false;
    std::string t;
    // Same bound as the analyser's numbering; renders are numbered without gaps
    // because a number is taken only when both its files are free.
    for (int n = 1; n <= 9999; ++n) {
        if (!read(sidecar_path(session_folder, source_name, n), t)) break;
        text = t;
        found = true;
    }
    return found;
}

}  // namespace sonora::ui_guitar_layer
