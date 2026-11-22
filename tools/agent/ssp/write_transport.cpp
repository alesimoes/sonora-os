// SPDX-License-Identifier: GPL-3.0-or-later
#include "write_transport.h"

#include <cmath>
#include <cstdio>
#include <cstdint>
#include <utility>

#include "refusal.h"
#include "sonora/api/varispeed.h"
#include "sonora/command.h"

namespace sonora::agent::ssp {
namespace {

using json::Value;

enum class Shape {
    Frame,           // {"frame"} -> "48000"
    Frames,          // {"frames"} -> "4800" (pre/post-roll)
    OptionalRange,   // {} or {"from","to"} -> "" or "A-B"
    Range,           // {"from","to"} -> "A-B"
    Ratio,           // {"ratio"} -> "1.25"
};

struct TransportTool {
    const char* command;
    Shape shape;
};

// One row per catalogue command with an argument that has a hand-written
// transport tool. A command missing here is refused, never passed raw.
constexpr TransportTool kTransportTools[] = {
    {"transport.locate", Shape::Frame},
    {"transport.set_pre_roll", Shape::Frames},
    {"transport.set_post_roll", Shape::Frames},
    {"transport.play", Shape::OptionalRange},
    {"transport.toggle_play", Shape::OptionalRange},
    {"transport.toggle_loop", Shape::OptionalRange},
    {"transport.toggle_loop_record", Shape::OptionalRange},
    {"transport.toggle_cycle", Shape::OptionalRange},
    {"transport.cycle_selection", Shape::Range},
    {"transport.punch_selection", Shape::Range},
    {api::kVarispeedCommand, Shape::Ratio},
};

const TransportTool* find_tool(const std::string& command) {
    for (const TransportTool& t : kTransportTools)
        if (command == t.command) return &t;
    return nullptr;
}

std::string text_arg(const Value& args, const char* key) {
    const Value* v = args.find(key);
    return v && v->is_string() ? v->text() : std::string();
}

// A frame field as the decimal text parse_locate_frame() takes; the bound
// is the contract's, so the server and the engine refuse the same frames.
bool frame_text(const Value& args, const char* key, std::string& out, std::string& why) {
    const Value* v = args.find(key);
    std::int64_t n = 0;
    if (!v || !v->is_number() || !v->is_integer_lexeme() || !v->to_int64(n) || n < 0) {
        why = std::string(key) + ": a frame, an integer from 0";
        return false;
    }
    out = std::to_string(n);
    std::uint64_t frame = 0;
    std::string parse_why;
    if (!parse_locate_frame(out, frame, parse_why)) {
        why = std::string(key) + ": " + parse_why;
        return false;
    }
    return true;
}

bool range_text(const Value& args, bool optional, std::string& out, std::string& why) {
    const bool has_from = args.find("from") != nullptr;
    const bool has_to = args.find("to") != nullptr;
    if (optional && !has_from && !has_to) {
        out.clear();
        return true;
    }
    std::string from, to;
    if (!frame_text(args, "from", from, why) || !frame_text(args, "to", to, why)) return false;
    out = from + "-" + to;
    std::uint64_t a = 0, b = 0;
    if (!parse_play_range(out, a, b, why)) {
        why = "from, to: a range in frames, from before to";
        return false;
    }
    return true;
}

// The ratio as the decimal text parse_varispeed() takes: at most six
// fraction digits, no exponent.
bool ratio_text(const Value& args, std::string& out, std::string& why) {
    const Value* v = args.find("ratio");
    double r = 0.0;
    if (!v || !v->is_number() || !v->to_double(r)) {
        why = "ratio: a number from 0.5 to 2.0";
        return false;
    }
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.6f", r);
    out = buf;
    while (!out.empty() && out.back() == '0') out.pop_back();
    if (!out.empty() && out.back() == '.') out.pop_back();
    double parsed = 0.0;
    std::string parse_why;
    if (!api::parse_varispeed(out, parsed, parse_why)) {
        why = "ratio: " + parse_why;
        return false;
    }
    // Rounding to six digits would move the ratio the model asked for, or
    // bring one just outside the range back in: refuse, never clamp.
    if (r < api::kVarispeedMin || r > api::kVarispeedMax || std::fabs(parsed - r) > 1e-12) {
        why = "ratio: a number from 0.5 to 2.0, at most six decimals";
        return false;
    }
    return true;
}

ToolResult refused(const char* word, std::string message) {
    ToolResult r;
    r.is_error = true;
    r.word = word;
    r.message = std::move(message);
    return r;
}

}  // namespace

bool transport_argument(const std::string& command, const Value& args, std::string& argument,
                        std::string& why) {
    const TransportTool* t = find_tool(command);
    if (!t) {
        why = command + " is not a transport command with an argument";
        return false;
    }
    switch (t->shape) {
        case Shape::Frame: return frame_text(args, "frame", argument, why);
        case Shape::Frames: return frame_text(args, "frames", argument, why);
        case Shape::OptionalRange: return range_text(args, true, argument, why);
        case Shape::Range: return range_text(args, false, argument, why);
        case Shape::Ratio: return ratio_text(args, argument, why);
    }
    return false;
}

std::vector<ToolSpec> TransportProvider::tools() const {
    return catalog_.of_kind(kTransportKind);
}

ToolResult TransportProvider::call(const std::string& tool, const Value& args,
                                   const CallContext&) {
    const ToolSpec* spec = catalog_.find(tool);
    if (!spec || spec->kind != kTransportKind || spec->command.empty())
        return refused(api::kAgentPolicy,
                       std::string(api::kAgentPolicy) + ": " + tool + " is not served here");
    std::string argument, why;
    if (!transport_argument(spec->command, args, argument, why))
        return refused(kWordInvalidArguments, why);
    return session_.command(tool, spec->command, argument, text_arg(args, "reason"));
}

}  // namespace sonora::agent::ssp
