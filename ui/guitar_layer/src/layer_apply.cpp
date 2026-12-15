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

std::string sidecar_path(const std::string& session_folder, const std::string& source_name) {
    std::string s = source_name;
    for (char& c : s)
        if (static_cast<unsigned char>(c) < 0x20 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|')
            c = '_';
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    if (s.size() > 80) s.resize(80);
    return session_folder + "/Audio Files/" + (s.empty() ? std::string("Guitar") : s) + " Layer.guitarlayer.json";
}

}  // namespace sonora::ui_guitar_layer
