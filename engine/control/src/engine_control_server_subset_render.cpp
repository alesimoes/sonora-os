// SPDX-License-Identifier: GPL-3.0-or-later
//
// mix.render_subset (plan finisher.role_rack G1, api/subset_render.h): the
// ssp/1 render.subset and render.solo tools. The copy subset_render.h makes
// is bounced offline on the bounce job's worker, exactly as mix.bounce's
// source=tracks copy is; this thread only starts it, and the Bounce events
// say how it ended. The document is never changed. Offline only: a copy
// with an insert that runs in real time only is refused, because the real
// time bounce records the live main mix, not the copy.
#include <string>

#include "bounce_range.h"
#include "sonora/api/subset_render.h"
#include "sonora/bounce.h"
#include "sonora/bounce_offline_inserts.h"
#include "sonora/engine_control_server.h"
#include "sonora/missing_source.h"
#include "sonora/subset_render.h"

namespace sonora {

namespace {

SubsetSends sends_of(api::SubsetRenderSends s) {
    return s == api::SubsetRenderSends::Private   ? SubsetSends::Private
           : s == api::SubsetRenderSends::Exclude ? SubsetSends::Exclude
                                                  : SubsetSends::Include;
}

}  // namespace

void EngineControlServer::install_subset_render_command() {
    registry_.install(api::kCommandRenderSubset,
                      ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
                          api::SubsetRenderArgs a;
                          if (!api::parse_subset_render_argument(ctx.argument, a, why)) return false;
                          if (bounce_job_.active() || stems_job_.exporting()) {
                              why = "a bounce is already running; cancel it or wait for it";
                              return false;
                          }
                          if (takes_in_flight()) {
                              why = "stop recording before rendering";
                              return false;
                          }
                          const model::Snapshot now = document_->current();
                          SubsetRequest q;
                          q.strips = a.strips;
                          q.sends = sends_of(a.sends);
                          model::Snapshot render;
                          if (!subset_render_snapshot(now, q, render, why)) return false;
                          api::BounceOptions o;
                          o.mode = api::BounceMode::Offline;
                          o.file = api::BounceFile::Wav;
                          o.format = api::BounceFormat::Float32;
                          o.name = a.name;
                          model::Frames start = 0, end = 0;
                          if (!subset_range_frames(now, a.start_s, a.end_s, start, end, why)) return false;
                          o.start = static_cast<uint64_t>(start);
                          o.end = static_cast<uint64_t>(end);
                          const auto inserts = offline_inserts_env();
                          std::string mode_reason;
                          if (choose_bounce_mode(render, o, inserts.get(), mode_reason) !=
                              api::BounceMode::Offline) {
                              why = "a subset render runs offline only; " + mode_reason;
                              return false;
                          }
                          why = missing_source::render_refusal(render, *session_.folder(),
                                                               bounce_detail::roll_from(o), o.end,
                                                               "render");
                          if (!why.empty()) return false;
                          if (!bounce_check(render, o, why, inserts.get())) return false;
                          bounce_said_ = 0;
                          if (!bounce_job_.start(session_, *playback_, render, *session_.folder(), o,
                                                 why, inserts)) {
                              return false;
                          }
                          announce_bounce(api::BounceState::Running, 0, 0, "");
                          return true;
                      }));
}

}  // namespace sonora
