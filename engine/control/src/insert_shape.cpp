// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/insert_shape.h"

#include <filesystem>
#include <fstream>
#include <sstream>

#include "sonora/json/json.h"

namespace sonora {

std::string bundle_descriptor(const std::string& bundle, bool vst3) {
    namespace fs = std::filesystem;
    if (bundle.empty()) return {};
    const fs::path base(bundle);
    std::ifstream f(vst3 ? base / "Contents" / "Resources" / "descriptor.json" : base / "descriptor.json",
                    std::ios::binary);
    if (!f) return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

bool descriptor_widen_hint(const std::string& descriptor_json) {
    json::Value root;
    json::Error err;
    if (descriptor_json.empty() || !json::parse(descriptor_json, root, err) || !root.is_object()) return false;
    const json::Value* w = root.find("widen");
    return w != nullptr && w->is_bool() && w->as_bool();
}

api::InsertShape record_shape(const plugin::probe::Record& r) {
    api::InsertShape s;
    s.inputs = r.audio_in;
    s.outputs = r.audio_out;
    // Only a 2-in/2-out plug-in needs the hint; the descriptor is read for
    // no other.
    if (r.audio_in == 2 && r.audio_out == 2) s.widen = descriptor_widen_hint(bundle_descriptor(r.bundle, r.format == "vst3"));
    return s;
}

}  // namespace sonora
