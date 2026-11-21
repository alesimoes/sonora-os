// SPDX-License-Identifier: GPL-3.0-or-later
#include "step_diff.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "sonora/model/op_codec.h"
#include "sonora/model/plan.h"

namespace sonora::ui {
namespace {

bool is_number(const std::string& s, double& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end != nullptr && *end == '\0';
}

bool starts_with(const std::string& s, const char* prefix) {
    return s.rfind(prefix, 0) == 0;
}

// The plan model's diff names the wire field; the window says it in words.
DiffRow row_of(const model::DiffLine& line) {
    DiffRow row;
    row.subject = line.subject;
    row.field = line.field;
    double before = 0;
    double after = 0;
    const bool numeric = line.kind == model::DiffKind::Changed && is_number(line.before, before) &&
                         is_number(line.after, after);
    if (line.field == "gain_db" && numeric) {
        row.field = starts_with(line.subject, "Bus ") ? "bus gain" : "gain";
        row.before = format_db(before);
        row.after = format_db(after);
    } else if (line.field == "level_db" && numeric) {
        row.field = "send";
        row.before = format_db(before);
        row.after = format_db(after);
    } else if (line.field == "pan" && numeric) {
        row.before = format_pan(before);
        row.after = format_pan(after);
    } else {
        // Anything else a native planner may do (a bus or a send added):
        // said as the model words it.
        row.before = line.kind == model::DiffKind::Added ? "new" : line.before;
        row.after = line.kind == model::DiffKind::Removed ? "removed" : line.after;
    }
    return row;
}

}  // namespace

std::string format_db(double db) {
    if (db <= static_cast<double>(model::kMinGainDb)) return "-inf";
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f dB", db);
    // "-0.0" reads as a change that is not one.
    return std::string(buf) == "-0.0 dB" ? "0.0 dB" : buf;
}

std::string format_pan(double pan) {
    const long pct = std::lround(std::fabs(pan) * 100.0);
    if (pct == 0) return "C";
    return std::string(pan < 0 ? "L " : "R ") + std::to_string(pct);
}

std::size_t step_order(const model::Snapshot& at, const std::vector<std::string>& members) {
    constexpr std::size_t kLast = static_cast<std::size_t>(-1);
    if (!at.edit || members.empty()) return kLast;
    model::Operation op;
    std::string why;
    if (!model::decode_operation(members.front(), op, why)) return kLast;
    const auto& tracks = at.edit->tracks;
    if (const auto* m = op.get_if<model::SetMix>()) {
        for (std::size_t i = 0; i < tracks.size(); ++i)
            if (tracks[i]->id == m->mix.track) return i;
    } else if (const auto* s = op.get_if<model::SetSendMix>()) {
        for (std::size_t i = 0; i < tracks.size(); ++i)
            for (const model::Send& send : tracks[i]->sends)
                if (send.id == s->mix.send) return i;
    } else if (const auto* b = op.get_if<model::SetBusMix>()) {
        for (std::size_t i = 0; i < at.edit->buses.size(); ++i)
            if (at.edit->buses[i].id == b->mix.bus) return tracks.size() + i;
    }
    return kLast;
}

StepPreview preview_step(const model::Snapshot& at, const std::vector<std::string>& members) {
    StepPreview out;
    if (!at.edit) {
        out.note = "preview unavailable: the session is not loaded here";
        return out;
    }
    model::Snapshot state = at;
    std::vector<model::DiffLine> lines;
    for (const std::string& bytes : members) {
        model::Operation op;
        model::Snapshot next;
        std::string why;
        if (!model::decode_operation(bytes, op, why) || !model::apply(state, op, next, why)) {
            out.rows.clear();
            out.note = "preview unavailable: " + why;
            return out;
        }
        model::diff_snapshots(state, next, 0, lines);
        state = std::move(next);
    }
    for (const model::DiffLine& line : lines) out.rows.push_back(row_of(line));
    // A step that changes nothing here is said so, never drawn as an empty card.
    if (out.rows.empty()) out.note = "no change in this session";
    return out;
}

}  // namespace sonora::ui
