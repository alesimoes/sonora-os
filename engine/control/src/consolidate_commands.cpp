// SPDX-License-Identifier: GPL-3.0-or-later
//
// session.consolidate and session.consolidate_cancel (ADR-0031 §6; several
// tracks, ADR-0288): the render runs on ConsolidateJob's worker, never the
// audio thread; the edit is committed here, on the control thread, from
// tick(). Kept out of engine_control_server.cpp, which is long enough.
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "sonora/api/consolidate_argument.h"
#include "sonora/command.h"
#include "sonora/consolidate.h"
#include "sonora/consolidate_batch.h"
#include "sonora/engine_control_server.h"
#include "sonora/platform/file.h"
#include "sonora/session.h"

namespace sonora {

namespace {

std::vector<ConsolidateRequest> requests_of(const api::ConsolidateArgument& a) {
    std::vector<ConsolidateRequest> out;
    const auto add = [&](uint64_t track, uint64_t playlist) {
        ConsolidateRequest rq;
        rq.track = track;
        rq.playlist = playlist;
        rq.start = a.start;
        rq.end = a.end;
        rq.name = a.name;
        out.push_back(std::move(rq));
    };
    add(a.track, a.playlist);
    for (const api::ConsolidateTrack& t : a.extra) add(t.track, t.playlist);
    return out;
}

}  // namespace

void EngineControlServer::install_consolidate_commands() {
    consolidate_job_.set_render(opts_.consolidate_render);
    consolidate_job_.set_declick_frames(session_.config().playback.declick_frames);
    registry_.install("session.consolidate",
                      ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
                          api::ConsolidateArgument a;
                          if (!api::parse_consolidate_argument(ctx.argument, a, why)) return false;
                          if (consolidate_job_.active()) {
                              why = "a consolidate is already running; cancel it or wait for it";
                              return false;
                          }
                          if (takes_in_flight()) {
                              why = "stop recording before consolidating; nothing was consolidated";
                              return false;
                          }
                          const model::Snapshot now = document_->current();
                          const std::vector<ConsolidateRequest> rqs = requests_of(a);
                          std::vector<ConsolidateRequest> resolved;
                          if (rqs.size() == 1) {
                              resolved.resize(1);
                              if (!consolidate_check(now, rqs[0], resolved[0], why)) return false;
                          } else {
                              const auto folder = session_.folder();
                              if (!folder) {
                                  why = "the session has no folder to consolidate into yet; save it first";
                                  return false;
                              }
                              if (!consolidate_check_batch(now, rqs, *folder, platform::free_bytes,
                                                           resolved, why)) {
                                  return false;
                              }
                          }
                          consolidate_dir_ = *session_.folder();
                          consolidate_track_ = a.track;
                          consolidate_said_ = 0;
                          consolidate_job_.start(now, consolidate_dir_, std::move(resolved));
                          announce_consolidate(api::kConsolidateRunning, 0, "");
                          return true;
                      }));
    registry_.install("session.consolidate_cancel",
                      ExplainingHandler([this](const CommandContext&, std::string& why) {
                          if (!consolidate_job_.active()) {
                              why = "no consolidate is running";
                              return false;
                          }
                          consolidate_job_.cancel();
                          return true;
                      }));
}

void EngineControlServer::announce_consolidate(uint32_t state, uint32_t permille,
                                               const std::string& text) {
    api::EngineEvent e;
    e.kind = api::EventKind::Consolidate;
    e.insert = consolidate_track_;
    e.frame = permille;
    e.flags = state;
    e.text = text;
    post_event(e);
}

void EngineControlServer::follow_consolidate() {
    if (!consolidate_job_.active()) return;
    if (!consolidate_job_.finished()) {
        // A step in a hundred: a long render is not a flood of events.
        const uint32_t p = consolidate_job_.permille();
        if (p >= consolidate_said_ + 10) {
            consolidate_said_ = p;
            consolidate_track_ = consolidate_job_.current_track();
            announce_consolidate(api::kConsolidateRunning, p, "");
        }
        return;
    }
    ConsolidateJob::Result r = consolidate_job_.collect();
    const bool batch = r.tracks > 1;
    if (!r.items.empty()) consolidate_track_ = r.items.front().request.track;
    if (r.cancelled) {
        if (r.ok) consolidate_remove_files(r.session_dir, r.items);
        announce_consolidate(api::kConsolidateCancelled, 0,
                             "consolidate was cancelled; nothing was changed");
        return;
    }
    if (!r.ok) {
        // The worker removed what the batch had made; the text names the track.
        consolidate_track_ = r.failed_track;
        const std::string why =
            batch ? consolidate_name_track(document_->current(), r.failed_track, r.error) +
                        ". Nothing was consolidated."
                  : r.error;
        announce_consolidate(api::kConsolidateFailed, 0, why);
        return;
    }
    // Another session was opened, or this one moved, while it rendered: the
    // files belong to a folder the document no longer names.
    if (*session_.folder() != r.session_dir) {
        consolidate_remove_files(r.session_dir, r.items);
        announce_consolidate(api::kConsolidateFailed, 0,
                             "the session was closed while consolidating; nothing was changed");
        return;
    }
    std::vector<model::ReplicationUpdate> updates;
    std::string why;
    const bool committed =
        batch ? consolidate_commit_batch(*document_, r.session_dir, r.items, updates, why)
            : consolidate_commit(*document_, r.session_dir, r.request, r.rendered, updates, why);
    if (!committed) {
        announce_consolidate(api::kConsolidateFailed, 0, why);
        return;
    }
    for (const auto& u : updates) send_update(u);
    show_document(false);
    announce_consolidate(api::kConsolidateDone, 1000, r.rendered.relative_path);
}

}  // namespace sonora
