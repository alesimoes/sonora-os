// SPDX-License-Identifier: GPL-3.0-or-later
#include "write_edit_ops.h"

#include <cstdint>
#include <utility>

namespace sonora::agent::ssp {
namespace {

using model::Id;
using Ops = std::vector<model::Operation>;

constexpr std::int64_t kMaxFrame = (std::int64_t{1} << 53) - 1;

bool bad(std::string& why, const std::string& what) {
    why = what;
    return false;
}

bool id_arg(const json::Value& a, const char* key, const char* prefix, Id& out,
            std::string& why) {
    const json::Value* v = a.find(key);
    if (v && v->is_string() && parse_edit_id(v->text(), prefix, out)) return true;
    return bad(why, std::string(key) + " must be an id like \"" + prefix + ":12\"");
}

bool frame_arg(const json::Value& a, const char* key, model::Frames& out, std::string& why,
               bool required = true) {
    const json::Value* v = a.find(key);
    if (!v) {
        out = 0;
        return required ? bad(why, std::string(key) + " is required") : true;
    }
    std::int64_t n = 0;
    if (!v->to_int64(n) || n > kMaxFrame || n < -kMaxFrame)
        return bad(why, std::string(key) + " is not a frame count this session can hold");
    out = n;
    return true;
}

float float_arg(const json::Value& a, const char* key) {
    double d = 0;
    const json::Value* v = a.find(key);
    return v && v->to_double(d) ? static_cast<float>(d) : 0.0f;
}

std::string text_arg(const json::Value& a, const char* key) {
    const json::Value* v = a.find(key);
    return v && v->is_string() ? v->text() : std::string();
}

bool shape_of(const json::Value& a, model::FadeShape fallback, model::FadeShape& out,
              std::string& why) {
    const std::string s = text_arg(a, "shape");
    out = fallback;
    if (s.empty()) return true;
    if (s == "linear") out = model::FadeShape::Linear;
    else if (s == "equal_power") out = model::FadeShape::EqualPower;
    else if (s == "s_curve") out = model::FadeShape::SCurve;
    else return bad(why, "shape is linear, equal_power or s_curve");
    return true;
}

bool gain_line_of(const json::Value& a, std::vector<model::GainPoint>& out, std::string& why) {
    const json::Value* line = a.find("gain_line");
    if (!line) return true;
    for (const json::Value& p : line->items()) {
        model::GainPoint g;
        if (!frame_arg(p, "at", g.at, why)) return false;
        g.db = float_arg(p, "db");
        out.push_back(g);
    }
    return true;
}

bool place(const json::Value& a, Id first_id, Ops& out, std::string& why) {
    model::PlaceRegion op;
    op.region.id = first_id;
    op.split_right_id = first_id + 1;
    if (!id_arg(a, "playlist", "pl", op.playlist, why)) return false;
    if (!frame_arg(a, "position", op.region.position, why) ||
        !frame_arg(a, "length", op.region.length, why) ||
        !frame_arg(a, "source_offset", op.region.source_offset, why, false))
        return false;
    const json::Value* channels = a.find("channels");
    for (const json::Value& c : channels ? channels->items() : std::vector<json::Value>{}) {
        model::SourceRef ref;
        if (!id_arg(c, "source", "src", ref.source, why)) return false;
        std::int64_t ch = 0;
        const json::Value* cv = c.find("channel");
        if (cv && !cv->to_int64(ch)) return bad(why, "channel is not an index");
        ref.channel = static_cast<std::uint16_t>(ch);
        op.region.channels.push_back(ref);
    }
    op.region.name = text_arg(a, "name");
    op.region.gain_db = float_arg(a, "gain_db");
    out.push_back(std::move(op));
    return true;
}

bool move(const json::Value& a, Id first_id, Ops& out, std::string& why) {
    model::MoveRegion op;
    op.split_right_id = first_id;
    if (!id_arg(a, "playlist", "pl", op.playlist, why) ||
        !id_arg(a, "region", "rgn", op.region, why) || !frame_arg(a, "position", op.position, why))
        return false;
    out.push_back(op);
    return true;
}

bool trim(const json::Value& a, Id, Ops& out, std::string& why) {
    model::TrimRegion op;
    if (!id_arg(a, "playlist", "pl", op.playlist, why) ||
        !id_arg(a, "region", "rgn", op.region, why) || !frame_arg(a, "to", op.to, why))
        return false;
    op.edge = text_arg(a, "edge") == "start" ? model::Edge::Start : model::Edge::End;
    out.push_back(op);
    return true;
}

bool split(const json::Value& a, Id first_id, Ops& out, std::string& why) {
    model::SplitRegion op;
    op.new_right_id = first_id;
    if (!id_arg(a, "playlist", "pl", op.playlist, why) ||
        !id_arg(a, "region", "rgn", op.region, why) || !frame_arg(a, "at", op.at, why))
        return false;
    out.push_back(op);
    return true;
}

bool shift(const json::Value& a, Id, Ops& out, std::string& why) {
    model::ShiftRegions op;
    if (!id_arg(a, "playlist", "pl", op.playlist, why) || !frame_arg(a, "from", op.from, why) ||
        !frame_arg(a, "delta", op.delta, why))
        return false;
    if (op.delta == 0) return bad(why, "delta must not be 0");
    out.push_back(op);
    return true;
}

bool fade(const json::Value& a, Id, Ops& out, std::string& why) {
    model::SetFade op;
    if (!id_arg(a, "playlist", "pl", op.playlist, why) ||
        !id_arg(a, "region", "rgn", op.region, why) || !frame_arg(a, "length", op.fade.length, why) ||
        !shape_of(a, model::FadeShape::Linear, op.fade.shape, why))
        return false;
    op.end = text_arg(a, "end") == "out" ? model::FadeEnd::Out : model::FadeEnd::In;
    out.push_back(op);
    return true;
}

bool gain(const json::Value& a, Id, Ops& out, std::string& why) {
    model::SetRegionGain op;
    if (!id_arg(a, "playlist", "pl", op.playlist, why) ||
        !id_arg(a, "region", "rgn", op.region, why) || !gain_line_of(a, op.gain_line, why))
        return false;
    op.gain_db = float_arg(a, "gain_db");
    out.push_back(std::move(op));
    return true;
}

bool crossfade_set(const json::Value& a, Id, Ops& out, std::string& why) {
    model::SetCrossfade op;
    model::Crossfade& x = op.crossfade;
    if (!id_arg(a, "playlist", "pl", op.playlist, why) || !id_arg(a, "left", "rgn", x.left, why) ||
        !id_arg(a, "right", "rgn", x.right, why) || !frame_arg(a, "length", x.length, why) ||
        !shape_of(a, model::FadeShape::EqualPower, x.shape, why))
        return false;
    const std::string align = text_arg(a, "align");
    x.align = align == "pre" ? model::Align::Pre
              : align == "post" ? model::Align::Post : model::Align::Centre;
    out.push_back(op);
    return true;
}

bool crossfade_remove(const json::Value& a, Id, Ops& out, std::string& why) {
    model::RemoveCrossfade op;
    if (!id_arg(a, "playlist", "pl", op.playlist, why) || !id_arg(a, "left", "rgn", op.left, why) ||
        !id_arg(a, "right", "rgn", op.right, why))
        return false;
    out.push_back(op);
    return true;
}

struct Entry {
    const char* name;
    EditBuilder build;
};

constexpr Entry kEntries[] = {
    {"crossfade.remove", crossfade_remove}, {"crossfade.set", crossfade_set},
    {"region.fade", fade},   {"region.gain", gain}, {"region.move", move},
    {"region.place", place}, {"region.shift", shift}, {"region.split", split},
    {"region.trim", trim},
};

}  // namespace

bool parse_edit_id(const std::string& text, const char* prefix, Id& out) {
    // regions.list gave "reg:40" until it took the form the writes use; a
    // client that kept one is understood.
    if (std::string(prefix) == "rgn" && text.compare(0, 4, "reg:") == 0)
        return parse_edit_id(text, "reg", out);
    const std::string head = std::string(prefix) + ":";
    if (text.size() <= head.size() || text.compare(0, head.size(), head) != 0) return false;
    std::uint64_t n = 0;
    for (std::size_t i = head.size(); i < text.size(); ++i) {
        const char c = text[i];
        if (c < '0' || c > '9' || n > static_cast<std::uint64_t>(kMaxFrame) / 10) return false;
        n = n * 10 + static_cast<std::uint64_t>(c - '0');
    }
    if (n == 0 || n > static_cast<std::uint64_t>(kMaxFrame)) return false;
    out = n;
    return true;
}

EditBuilder find_edit_builder(const std::string& tool) {
    for (const Entry& e : kEntries)
        if (tool == e.name) return e.build;
    return nullptr;
}

std::vector<std::string> edit_tool_names() {
    std::vector<std::string> names;
    for (const Entry& e : kEntries) names.push_back(e.name);
    return names;
}

}  // namespace sonora::agent::ssp
