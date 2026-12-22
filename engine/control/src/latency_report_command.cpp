// SPDX-License-Identifier: GPL-3.0-or-later
//
// latency.report (protocol 129, api/latency_report.h) on the control thread:
// one StateView frame of the block this server publishes, named by the
// document's strips. A read: nothing here changes the document or the
// plan, and nothing reaches Session::process(). Its Ok carries the report's
// JSON, which the registry's dispatch would clear, so handle() gives it
// here first, as about.get is.
#include <string>
#include <utility>
#include <vector>

#include "sonora/api/latency_report.h"
#include "sonora/engine_control_server.h"
#include "sonora/latency_identities.h"

namespace sonora {

namespace {

std::vector<std::string> plugin_names(const std::vector<model::Insert>& inserts) {
    std::vector<std::string> out(model::kInsertSlots);
    for (const model::Insert& in : inserts) {
        if (in.slot < out.size()) out[in.slot] = in.plugin.name;
    }
    return out;
}

api::LatencyStripIdentity identity(api::LatencyStripKind kind, std::string id, std::string name,
                                   const std::vector<model::Insert>& inserts) {
    api::LatencyStripIdentity who;
    who.kind = kind;
    who.id = std::move(id);
    who.name = std::move(name);
    who.plugins = plugin_names(inserts);
    return who;
}

}  // namespace

std::vector<api::LatencyStripIdentity> latency_identities(const model::Snapshot& doc) {
    std::vector<api::LatencyStripIdentity> out;
    if (!doc.edit) return out;
    for (const auto& t : doc.edit->tracks) {
        out.push_back(identity(api::LatencyStripKind::Track, "trk:" + std::to_string(t->id),
                               t->name, t->inserts));
    }
    for (const model::Bus& b : doc.edit->buses) {
        out.push_back(identity(api::LatencyStripKind::Bus, "bus:" + std::to_string(b.id), b.name,
                               b.inserts));
    }
    out.push_back(identity(api::LatencyStripKind::Master, "master", "Master",
                           doc.edit->master_inserts));
    return out;
}

void EngineControlServer::install_latency_report_command() {
    // In the registry only so Hello lists it; take_latency_report() answers.
    registry_.install("latency.report",
                      ExplainingHandler([](const CommandContext&, std::string& why) {
                          why = "latency.report is answered before the registry";
                          return false;
                      }));
}

bool EngineControlServer::take_latency_report(ClientId from, const api::CommandRequest& r) {
    if (r.command != "latency.report") return false;
    if (!r.argument.empty()) {
        reply(from, r.seq, DispatchResult::Failed, "latency.report takes no argument");
        return true;
    }
    api::StateView view;
    std::string why;
    if (block_ == nullptr || !view.attach(block_, block_bytes_, why)) {
        reply(from, r.seq, DispatchResult::Failed, "latency.report: no state block to read");
        return true;
    }
    api::StateFrame frame;
    view.frame(frame);
    const api::LatencyReport report = api::make_latency_report(
        frame, session_.config().sample_rate, latency_identities(document_->current()));
    reply(from, r.seq, DispatchResult::Ok, api::latency_report_json(report));
    return true;
}

}  // namespace sonora
