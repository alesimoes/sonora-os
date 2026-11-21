// SPDX-License-Identifier: GPL-3.0-or-later
//
// The card's `tonematch_drum` block (card_drum.h, ADR-0325 §4).
#include "sonora/tonematch_drum/card_drum.h"

#include <cmath>
#include <cstdint>

#include "sonora/ampcab/card_training.h"
#include "sonora/tonematch/model_asset.h"

namespace sonora::tonematch_drum {

using json::Value;
using Refusals = std::vector<std::string>;

std::vector<std::string> read_drum_block(const Value& v, DrumBlock& out) {
    Refusals r;
    out = DrumBlock{};
    if (!v.is_object()) return {"tonematch_drum is not an object"};
    for (const auto& kv : v.members())
        if (kv.first != "class" && kv.first != "hits_used" && kv.first != "separators" &&
            kv.first != "voice_sha256" && kv.first != "blend")
            r.push_back("tonematch_drum: unknown key " + kv.first);
    const Value* c = v.find("class");
    if (c == nullptr || !c->is_string() || !parse_drum_class(c->text(), out.cls))
        r.push_back("tonematch_drum: class must be kick or snare");
    const Value* h = v.find("hits_used");
    std::int64_t hits = 0;
    if (h == nullptr || !h->is_number() || !h->to_int64(hits)) r.push_back("tonematch_drum: hits_used missing");
    out.hits_used = static_cast<int>(hits);
    const Value* s = v.find("separators");
    if (s == nullptr || !s->is_array()) {
        r.push_back("tonematch_drum: separators missing or not an array");
    } else {
        for (const Value& e : s->items()) {
            const Value* id = e.is_object() ? e.find("id") : nullptr;
            const Value* lic = e.is_object() ? e.find("licence") : nullptr;
            if (id == nullptr || lic == nullptr || !id->is_string() || !lic->is_string() || e.members().size() != 2) {
                r.push_back("tonematch_drum: a separator needs exactly id and licence strings");
                continue;
            }
            out.separators.push_back({id->text(), lic->text()});
        }
    }
    if (const Value* vs = v.find("voice_sha256")) {
        if (vs->is_string()) out.voice_sha256 = vs->text();
        else r.push_back("tonematch_drum: voice_sha256 is not a string");
    }
    const Value* b = v.find("blend");
    if (b == nullptr || !b->is_number() || !b->to_float(out.blend) || !std::isfinite(out.blend))
        r.push_back("tonematch_drum: blend missing or not a finite number");
    return r;
}

std::vector<std::string> validate_drum_block(const DrumBlock& d, const tonematch::TonematchBlock& t) {
    Refusals r;
    if (d.hits_used < kMinCleanHits) r.push_back("tonematch_drum: fewer than 4 clean hits");
    if (!(d.blend >= 0.0f && d.blend <= 1.0f)) r.push_back("tonematch_drum: blend outside [0, 1]");
    if (d.blend > 0.0f && d.voice_sha256.empty()) r.push_back("tonematch_drum: blend > 0 without a voice");
    if (!d.voice_sha256.empty() && !tonematch::is_sha256(d.voice_sha256))
        r.push_back("tonematch_drum: voice_sha256 is not a sha256");
    if (t.mode == tonematch::Mode::Capture && !d.separators.empty())
        r.push_back("tonematch_drum: capture mode uses no separator");
    if (t.mode == tonematch::Mode::Mix && d.separators.empty())
        r.push_back("tonematch_drum: mix mode needs at least one separator");
    for (const Separator& s : d.separators) {
        if (s.id.empty() || s.licence.empty()) r.push_back("tonematch_drum: separator with an empty id or licence");
        if (ampcab::is_non_commercial_licence(s.licence) &&
            t.licence_label != tonematch::LicenceLabel::PersonalNonCommercial)
            r.push_back("tonematch_drum: separator licence " + s.licence + " makes the model personal_non_commercial");
    }
    return r;
}

Value drum_block_value(const DrumBlock& d) {
    Value o = Value::object();
    o.set("class", Value::string(drum_class_name(d.cls)));
    o.set("hits_used", Value::integer(d.hits_used));
    Value seps = Value::array();
    for (const Separator& s : d.separators) {
        Value e = Value::object();
        e.set("id", Value::string(s.id));
        e.set("licence", Value::string(s.licence));
        seps.push(std::move(e));
    }
    o.set("separators", std::move(seps));
    if (!d.voice_sha256.empty()) o.set("voice_sha256", Value::string(d.voice_sha256));
    o.set("blend", Value::number_float(d.blend));
    return o;
}

bool operator==(const DrumBlock& a, const DrumBlock& b) {
    if (a.cls != b.cls || a.hits_used != b.hits_used || a.voice_sha256 != b.voice_sha256 || a.blend != b.blend ||
        a.separators.size() != b.separators.size())
        return false;
    for (std::size_t i = 0; i < a.separators.size(); ++i)
        if (a.separators[i].id != b.separators[i].id || a.separators[i].licence != b.separators[i].licence)
            return false;
    return true;
}

}  // namespace sonora::tonematch_drum
