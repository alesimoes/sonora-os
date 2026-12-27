// SPDX-License-Identifier: GPL-3.0-or-later
//
// track.combine_stereo and track.split_mono (ADR-0279, protocol 98), on the
// control thread. The planner builds a Compound off the audio thread; it is
// applied as any client's edit is, through the same member checks, and the
// audio thread only sees the plan rebuilt from the new document. A refusal
// changes nothing and is held on screen as a Notice, not the status line.
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "sonora/engine_control_server.h"
#include "sonora/group_arm.h"
#include "sonora/model/stereo_combine_planner.h"
#include "sonora/session.h"

namespace sonora {
namespace {

// "12" or "12 15": the tracks' model ids in decimal.
bool parse_ids(const std::string& argument, std::size_t most, std::vector<model::Id>& ids,
               std::string& why) {
    std::istringstream in(argument);
    std::string word;
    while (in >> word) {
        char* end = nullptr;
        const unsigned long long id = std::strtoull(word.c_str(), &end, 10);
        if (word.empty() || *end != '\0' || id == 0 || word[0] == '-') {
            why = "\"" + word + "\" is not a track id";
            return false;
        }
        ids.push_back(id);
    }
    if (ids.empty() || ids.size() > most) {
        why = most == 1 ? "give one track id" : "give one or two track ids";
        return false;
    }
    return true;
}

std::string name_of(const model::Snapshot& s, model::Id track) {
    for (const auto& t : s.edit->tracks) {
        if (t->id == track) return t->name;
    }
    return std::to_string(track);
}

}  // namespace

void EngineControlServer::install_stereo_commands() {
    for (const bool combine : {true, false}) {
        registry_.install(combine ? api::kCommandCombineStereo : api::kCommandSplitMono,
                          ExplainingHandler([this, combine](const CommandContext& ctx,
                                                            std::string& why) {
                              const bool ok = run_stereo(combine, ctx.argument, why);
                              if (!ok) stereo_notice(why);
                              return ok;
                          }));
    }
}

void EngineControlServer::stereo_notice(const std::string& text) {
    api::EngineEvent e;
    e.kind = api::EventKind::Notice;
    e.text = text;
    post_event(e);
}

void EngineControlServer::say_stereo_left_unarmed(const std::string& command, const CommandContext& ctx) {
    const model::EditState& e = *document_->current().edit;
    std::vector<std::size_t> asked;
    if (command == "track.arm_all") {
        for (std::size_t i = 0; i < e.tracks.size(); ++i) asked.push_back(i);
    } else if (command == "track.toggle_arm" && ctx.argument != "alone" && ctx.has_target()) {
        const auto pressed = static_cast<std::size_t>(ctx.target);
        if (pressed >= session_.tracks().size() || !session_.tracks()[pressed]->rec_armed()) return;
        asked = arm_peer_tracks(e, pressed);
    }
    const std::string text = stereo_left_unarmed(e, asked);
    if (!text.empty()) stereo_notice(text);
}

bool EngineControlServer::run_stereo(bool combine, const std::string& argument, std::string& why) {
    const char* const command = combine ? "Combine to Stereo" : "Split to Mono";
    const std::string nothing = std::string(command) + " changed nothing: ";
    std::vector<model::Id> ids;
    if (!parse_ids(argument, combine ? 2 : 1, ids, why)) {
        why = nothing + why;
        return false;
    }
    const model::Snapshot& doc = document_->current();
    std::vector<model::Id> tracks = ids;
    if (combine) {
        model::Id left = 0, right = 0;
        const bool found = ids.size() == 2 ? model::order_stereo_sides(doc, ids[0], ids[1], left, right)
                                           : model::find_stereo_partner(doc, ids[0], left, right);
        if (!found) {
            why = nothing + (ids.size() == 2 ? "it needs two different tracks"
                                             : "no track's name pairs with \"" +
                                                   name_of(doc, ids[0]) +
                                                   "\" as its other side; select both tracks");
            return false;
        }
        tracks = {left, right};
    }
    if (take_open_or_requested() || session_.takes_closing()) {
        why = nothing + "stop recording first";
        return false;
    }
    const std::vector<model::Id> order = model::track_order(*doc.edit);
    const auto& rows = session_.tracks();
    for (std::size_t i = 0; i < order.size() && i < rows.size(); ++i) {
        for (const model::Id t : tracks) {
            if (order[i] == t && rows[i]->rec_armed()) {
                why = nothing + "\"" + name_of(doc, t) + "\" is record-armed; disarm it first";
                return false;
            }
        }
    }

    static const model::ModelStereoPlanner model_planner;
    const model::StereoPlanner& planner =
        opts_.stereo_planner ? *opts_.stereo_planner : model_planner;
    const model::StereoPlan plan = combine ? planner.plan_combine(doc, tracks[0], tracks[1])
                                           : planner.plan_split(doc, tracks[0]);
    if (plan.refused) {
        why = plan.refusal.text;
        return false;
    }
    const model::MemberCheck check = [this](const model::Snapshot& at, model::MemberRef member) {
        if (std::string refusal = catalog_refusal(at, member); !refusal.empty()) return refusal;
        if (std::string refusal = transport_refusal(at, member); !refusal.empty()) return refusal;
        if (std::string refusal = structure_refusal(at, member); !refusal.empty()) return refusal;
        return playlist_refusal(*at.edit, model::active_playlist_changes(at, member));
    };
    model::ReplicationUpdate u;
    std::string refused;
    if (!document_->apply(model::Operation{plan.compound}, u, refused, check)) {
        why = nothing + refused;
        return false;
    }
    send_update(u);
    if (hosting_) hosting_->show(document_->current(), false);
    show_document(true);
    if (!plan.dropped.empty()) {
        std::string list;
        for (const std::string& d : plan.dropped) list += (list.empty() ? "" : ", ") + d;
        stereo_notice(std::string(command) + (combine ? " kept the left side's settings; not kept: "
                                                      : " did not keep: ") +
                      list);
    }
    return true;
}

}  // namespace sonora
