// SPDX-License-Identifier: GPL-3.0-or-later
//
// Automation Dip on the selected range (ADR-0363): the controller side. The
// curve is planned by model::plan_automation_dip; here the selection becomes
// a request, the plan goes in as one Compound (one undo step) and what the
// operator must know afterwards becomes a held notice.
#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "edit_controller.h"
#include "edit_controller_detail.h"
#include "range_targets.h"
#include "sonora/model/automation_dip.h"

namespace sonora::ui {

using namespace model;
using namespace edit_detail;

namespace {

std::string trimmed(const std::string& s) {
    const auto a = s.find_first_not_of(" \t");
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t") - a + 1);
}

bool number_of(const std::string& text, double& out) {
    if (text.empty()) return false;
    char* end = nullptr;
    out = std::strtod(text.c_str(), &end);
    return end == text.c_str() + text.size() && std::isfinite(out);
}

Frames frames_of(double ms, double rate) {
    return static_cast<Frames>(std::llround(ms * rate / 1000.0));
}

std::vector<std::string> names_of(const Snapshot& s, const std::vector<Id>& ids) {
    std::vector<std::string> out;
    for (const Id id : ids) {
        for (const auto& t : s.edit->tracks) {
            if (t->id == id) out.push_back(t->name);
        }
    }
    return out;
}

}  // namespace

bool parse_dip_args(const std::string& text, const DipArgs& base, DipArgs& out, std::string& why) {
    DipArgs a = base;
    bool has_db = false;
    std::size_t at = 0;
    while (at <= text.size()) {
        const std::size_t semi = std::min(text.find(';', at), text.size());
        const std::string part = trimmed(text.substr(at, semi - at));
        at = semi + 1;
        if (part.empty()) continue;
        const std::size_t eq = part.find('=');
        const std::string key = trimmed(part.substr(0, eq));
        const std::string value = eq == std::string::npos ? "" : trimmed(part.substr(eq + 1));
        double n = 0;
        if (key == "db" && number_of(value, n)) {
            a.db = n;
            has_db = true;
        } else if (key == "in" && number_of(value, n)) {
            a.in_ms = n;
        } else if (key == "out" && number_of(value, n)) {
            a.out_ms = n;
        } else if (key == "lane" && (value == "volume" || value == "trim")) {
            // The trim lane is the volume lane since ADR-0373: both write it.
            a.param = AutomationParam::Volume;
        } else {
            why = "Automation Dip takes db=<dB>;in=<ms>;out=<ms>;lane=volume|trim; \"" + part +
                  "\" is not one of them";
            return false;
        }
    }
    if (!has_db) {
        why = "Automation Dip needs db=<dB>, for example db=-4";
        return false;
    }
    out = a;
    return true;
}

bool EditController::dip_ready(int& tracks, std::string& why) const {
    tracks = 0;
    if (!sel_.has_range()) {
        why = "select a time range on the tracks to dip first; nothing was changed";
        return false;
    }
    for (const int i : range_targets(sel_, static_cast<int>(snapshot().edit->tracks.size()))) {
        const TrackEdit* t = track(i);
        if (t != nullptr && t->kind != TrackKind::Midi) ++tracks;
    }
    if (tracks == 0) {
        why = "the selected tracks have no volume automation (MIDI tracks); nothing was changed";
        return false;
    }
    return true;
}

bool EditController::automation_dip(const DipArgs& args, std::string& why) {
    int count = 0;
    if (!dip_ready(count, why)) return false;
    if (args.in_ms < 0 || args.out_ms < 0) {
        why = "Automation Dip ramps cannot be negative; nothing was changed";
        return false;
    }
    const double rate = static_cast<double>(snapshot().settings.sample_rate);
    DipRequest req;
    std::vector<std::string> midi;
    for (const int i : range_targets(sel_, static_cast<int>(snapshot().edit->tracks.size()))) {
        const TrackEdit* t = track(i);
        if (t == nullptr) continue;
        if (t->kind == TrackKind::Midi) midi.push_back(t->name);
        else req.tracks.push_back(t->id);
    }
    req.from = sel_.start;
    req.to = sel_.end;
    req.db = static_cast<float>(args.db);
    req.ramp_in = frames_of(args.in_ms, rate);
    req.ramp_out = frames_of(args.out_ms, rate);
    req.param = args.param;

    DipPlan plan = plan_automation_dip(snapshot(), req);
    if (!plan.refusal.empty()) {
        why = plan.refusal + "; nothing was changed";
        return false;
    }
    if (!submit(Operation(std::move(plan.compound)), why)) return false;
    dip_last_ = args;

    std::string note;
    const auto add = [&note](const std::string& s) { note += (note.empty() ? "" : ". ") + s; };
    if (!plan.off_mode.empty()) {
        add(spoken_list(names_of(snapshot(), plan.off_mode)) + " " +
            (plan.off_mode.size() == 1 ? "is" : "are") +
            " in Off mode: the dip is written but will not play until the mode is Read");
    }
    if (!plan.clamped.empty()) {
        add("the dip reached the lane's limit on " +
            spoken_list(names_of(snapshot(), plan.clamped)) + ", so it is smaller there");
    }
    if (!midi.empty()) add(spoken_list(midi) + (midi.size() == 1 ? " is a MIDI track" : " are MIDI tracks") +
                          " with no volume lane, left alone");
    if (!note.empty()) follow_notice_ = "Automation Dip: " + note;
    return true;
}

bool EditController::automation_dip_repeat(std::string& why) {
    return automation_dip(dip_last_, why);
}

}  // namespace sonora::ui
