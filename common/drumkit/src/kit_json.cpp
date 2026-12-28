// SPDX-License-Identifier: GPL-3.0-or-later
#include "kit_json.h"

#include <cstdint>
#include <utility>

#include "json_fields.h"
#include "sonora/drumkit/kit_file.h"

namespace sonora::drumkit {

using json::Value;

bool kit_to_json(const DrumKit& kit, std::string& text, std::string& error) {
    Value root = Value::object();
    root.set("schema", Value::string(kKitSchema));
    root.set("name", Value::string(kit.name));
    root.set("source_note", Value::string(kit.source_note));
    Value samples = Value::array();
    for (const Sample& s : kit.samples) {
        Value o = Value::object();
        o.set("drum", Value::string(kDrumWords[static_cast<std::size_t>(s.drum)]));
        o.set("layer", Value::integer(s.layer));
        o.set("round_robin", Value::integer(s.round_robin));
        o.set("frames", Value::integer(static_cast<std::int64_t>(s.frames(kit.channels))));
        o.set("anchor_frame", Value::number_float(s.anchor_frame));
        o.set("gain_db", Value::number_float(s.gain_db));
        o.set("level_db", Value::number_float(s.level_db));
        o.set("composite", Value::boolean(s.composite));
        o.set("hits_averaged", Value::integer(s.hits_averaged));
        samples.push(std::move(o));
    }
    root.set("samples", std::move(samples));
    return json::write(root, text, error);
}

bool kit_from_json(std::string_view text, DrumKit& kit, std::vector<std::size_t>& frames, std::string& error) {
    json::Limits limits;
    limits.max_input_bytes = kMaxKitJsonBytes;
    limits.max_depth = 8;
    limits.max_values = 2048;
    Value root;
    json::Error bad;
    if (!json::parse(text, root, bad, limits)) {
        error = "the kit's description is damaged: " + bad.message;
        return false;
    }
    Fields f(root, "the kit's description", error);
    std::string schema;
    if (!f.text("schema", schema, 64)) return false;
    if (schema != kKitSchema) {
        error = "the kit was made by another version of Sonora (" + schema + ")";
        return false;
    }
    f.text("name", kit.name, kMaxNameBytes);
    f.text("source_note", kit.source_note, kMaxNoteBytes);
    const std::vector<Value>* samples = f.array("samples", kMaxSamples);
    if (!f.done()) return false;
    kit.samples.clear();
    frames.clear();
    for (std::size_t i = 0; i < samples->size(); ++i) {
        Fields one((*samples)[i], "sample " + std::to_string(i + 1), error);
        Sample s;
        std::size_t n = 0;
        one.word("drum", s.drum, kDrumWords);
        one.integer("layer", s.layer, 0, kMaxLayers - 1);
        one.integer("round_robin", s.round_robin, 0, kMaxRoundRobins - 1);
        one.integer("frames", n, 1, static_cast<std::int64_t>(kMaxSampleFrames));
        one.number("anchor_frame", s.anchor_frame, 0.0f, kMaxLeadFrames);
        one.number("gain_db", s.gain_db, -60.0f, 24.0f);
        one.number("level_db", s.level_db, -120.0f, 24.0f);
        one.boolean("composite", s.composite);
        one.integer("hits_averaged", s.hits_averaged, 1, 65535);
        if (!one.done()) return false;
        kit.samples.push_back(std::move(s));
        frames.push_back(n);
    }
    return true;
}

}  // namespace sonora::drumkit
