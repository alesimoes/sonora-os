// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer: bounces and renders in place.
#include "sonora/engine_control_server.h"
#include "engine_control_server_internal.h"
#include "sonora/missing_source.h"
#include "sonora/mix_assist_service.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <utility>
#include <variant>
#include <vector>

#include "bounce_range.h"
#include "sonora/active_folder.h"
#include "sonora/api/consolidate_argument.h"
#include "sonora/api/audio_device.h"
#include "sonora/api/autosave_restore.h"
#include "sonora/api/engine_rate.h"
#include "sonora/api/plugin_editor.h"
#include "sonora/api/plugin_graphs.h"
#include "sonora/api/wire.h"
#include "sonora/plugin_telemetry.h"
#include "sonora/audio_backend.h"
#include "sonora/bounce_offline_inserts.h"
#include "sonora/closed_take.h"
#include "sonora/consolidate_batch.h"
#include "sonora/elastic/elastic_commands.h"
#include "sonora/elastic/library_stretcher.h"
#include "sonora/factory_preset_reader.h"
#include "sonora/ltc_sync_control.h"
#include "sonora/device_set_control.h"
#include "sonora/varispeed_command.h"
#include "sonora/frame_text.h"
#include "sonora/group_arm.h"
#include "sonora/model/insert_strips.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/replication.h"
#include "sonora/model/session_file.h"
#include "sonora/playback_controller.h"
#include "sonora/revision_kind.h"
#include "sonora/plugin_block_list.h"
#include "sonora/plugin_editors.h"
#include "sonora/plugin_hosting.h"
#include "sonora/plugin_scanner.h"
#include "sonora/sample_edit.h"
#include "sonora/session.h"
#include "sonora/session_files/session_folder.h"
#include "sonora/session_files/tonematch_assets.h"
#include "sonora/session_saver.h"

namespace sonora {

void EngineControlServer::announce_bounce(api::BounceState state, uint32_t permille,
                                          uint64_t frames, const std::string& text) {
    api::EngineEvent e;
    e.kind = api::EventKind::Bounce;
    e.frame = permille;
    e.insert = frames;
    e.flags = static_cast<uint32_t>(state);
    e.text = text;
    post_event(e);
}

bool EngineControlServer::start_each_bounce(const model::Snapshot& now,
                                            const api::BounceOptions& o, const StemsPlan& plan,
                                            std::string& why) {
    const auto folder = session_.folder();
    if (!folder) {
        why = "the session has no folder to bounce into yet; save it first";
        return false;
    }
    if (!stems_check_plan(now, *folder, o, plan, why)) return false;
    stems_job_.start(now, *folder, o, plan);
    announce_bounce(api::BounceState::Running, 0, 0, "");
    return true;
}

void EngineControlServer::follow_bounce() {
    if (!bounce_job_.active()) return;
    if (!bounce_job_.finished()) {
        // A step in a hundred: a long bounce is not a flood of events.
        const uint32_t p = bounce_job_.permille();
        if (p >= bounce_said_ + 10) {
            bounce_said_ = p;
            announce_bounce(api::BounceState::Running, p, 0, "");
        }
        return;
    }
    BounceJob::Result r = bounce_job_.collect();
    const std::string file = r.session_dir + "/" + r.bounced.relative_path;
    if (r.cancelled) {
        if (r.ok) std::remove(file.c_str());
        announce_bounce(api::BounceState::Cancelled, 0, 0,
                        "the bounce was cancelled; no file was kept");
        return;
    }
    if (!r.ok) {
        // A stop on a dropout (ADR-0306) is logged as well as said.
        if (r.error.find("\ndropouts=") != std::string::npos) {
            std::fprintf(stderr, "sonora: bounce stopped: %s\n", r.error.c_str());
        }
        announce_bounce(api::BounceState::Failed, 0, 0, r.error);
        return;
    }
    // The session was saved as another folder while it rendered: the file is
    // in the old one, and the notice would name a path that is not here.
    if (*session_.folder() != r.session_dir) {
        std::remove(file.c_str());
        announce_bounce(api::BounceState::Failed, 0, 0,
                        "the session moved while bouncing; no file was kept");
        return;
    }
    // ADR-0306: the absolute path for the result panel, and the dropouts a
    // real-time roll met; a file with any is never Done.
    std::string text;
    const api::BounceState state =
        api::bounce_finish(r.bounced.relative_path,
                           std::filesystem::absolute(file).lexically_normal().string(),
                           r.bounced.dropout_count,
                           r.bounced.dropouts, false, text, bounce_measure(r.bounced));
    std::fprintf(stderr, "%s\n",
                 bounce_dropout_log_line(r.bounced.relative_path, r.bounced.dropout_count,
                                         r.bounced.dropouts)
                     .c_str());
    announce_bounce(state, 1000, r.bounced.frames, text);
}

void EngineControlServer::announce_render(api::RenderState state, uint32_t permille,
                                          model::Id track, const std::string& text) {
    api::EngineEvent e;
    e.kind = api::EventKind::Render;
    e.frame = permille;
    e.insert = track;
    e.flags = static_cast<uint32_t>(state);
    e.text = text;
    post_event(e);
}

bool EngineControlServer::read_render(model::RenderKind kind, const std::string& argument,
                                      RenderRequest& out, std::string& why) const {
    // The command decides whether insert= is read (ADR-0087): Process
    // Selection only, so a freeze is never printed through part of a chain.
    const char* const command = kind == model::RenderKind::Process  ? api::kCommandProcessSelection
                                : kind == model::RenderKind::Commit ? "track.commit"
                                                                    : "track.freeze";
    api::RenderOptions o;
    if (!api::parse_render_argument(command, argument, o, why)) return false;
    const model::Snapshot now = document_->current();
    return plan_render(now, kind, RenderAsk::from_options(o, now.settings.sample_rate), out, why);
}

bool EngineControlServer::start_render(model::RenderKind kind, const std::string& argument,
                                       std::string& why) {
    if (render_ || render_waiting_ || bounce_job_.active() || stems_job_.exporting()) {
        why = "a render or a bounce is already running; cancel it or wait for it";
        return false;
    }
    if (takes_in_flight()) {
        why = "stop recording before rendering a track";
        return false;
    }
    RenderRequest request;
    if (!read_render(kind, argument, request, why)) return false;
    if (!session_.folder()) {
        why = "the session has no folder to render into yet; save it first";
        return false;
    }
    const model::Snapshot now = document_->current();
    // ADR-0301: a clip whose file is gone would be printed as silence.
    why = missing_source::render_refusal(offline_print_snapshot(now, request.track), *session_.folder(),
                                         static_cast<uint64_t>(request.start),
                                         static_cast<uint64_t>(request.end), "print");
    if (!why.empty()) return false;
    std::shared_ptr<const OfflineInsertsEnv> env = offline_inserts_env();
    if (!offline_print_possible(now, request, env.get())) return start_live_render(request, why);
    bool to_stereo = false;
    why = offline_print_refusal(now, request, *env, to_stereo);
    if (!why.empty()) return false;
    // A chain that is down or still loading holds nothing the document does
    // not, and the render has hosts of its own, so it is no obstacle.
    if (!hosting_->chain_ready(request.track)) return start_offline_render(request, std::move(env), why);
    render_waiting_ = WaitingRender{kind, argument, request.track};
    render_said_ = 0;
    announce_render(api::RenderState::Running, 0, request.track, "");
    PendingFlush f;
    f.for_render = true;
    f.generation = session_generation_;
    f.reading = hosting_->request_states(0, now, false, request.track);
    flushes_[next_flush_++] = std::move(f);
    follow_flushes();
    return true;
}

void EngineControlServer::render_states_saved(const std::string& why) {
    if (!render_waiting_) return;   // cancelled meanwhile
    const WaitingRender w = std::move(*render_waiting_);
    render_waiting_.reset();
    std::string error;
    if (!why.empty()) {
        error = "the plug-ins' settings of now could not be saved for it: " + why +
                "; nothing was rendered";
    } else if (takes_in_flight()) {
        error = "a take started before the track rendered; nothing was changed";
    } else {
        // Asked again: the document has moved on since, at least by the states.
        RenderRequest request;
        if (read_render(w.kind, w.argument, request, error)) {
            start_offline_render(request, offline_inserts_env(), error);
        }
    }
    if (!error.empty()) announce_render(api::RenderState::Failed, 0, w.track, error);
}

bool EngineControlServer::start_offline_render(const RenderRequest& request,
                                               std::shared_ptr<const OfflineInsertsEnv> env,
                                               std::string& why) {
    if (env == nullptr) {
        why = "plug-in hosting is not running, so the track's inserts cannot be printed";
        return false;
    }
    auto job = std::make_unique<RenderInPlace>(session_, *playback_);
    job->set_offline(std::move(env));
    if (!job->start(document_->current(), *session_.folder(), request, nullptr, why)) return false;
    render_ = std::move(job);
    render_said_ = 0;
    announce_render(api::RenderState::Running, 0, request.track, "");
    return true;
}

bool EngineControlServer::start_live_render(const RenderRequest& request, std::string& why) {
    if (session_.transport().state() != TransportState::Stopped || playback_busy()) {
        why = "stop the transport before rendering a track";
        return false;
    }
    if (!hosting_ || !hosting_->ok()) {
        why = "plug-in hosting is not running, so the track's inserts cannot be printed";
        return false;
    }
    if (!hosting_->chain_ready(request.track)) {
        why = "the plug-in chain of this track is not running (it is still loading, restarting "
              "or down), so it cannot be printed; wait for its plug-ins to load";
        return false;
    }
    PluginHosting* const hosting = hosting_.get();
    const model::Id track = request.track;
    auto job = std::make_unique<RenderInPlace>(session_, *playback_);
    // hosting_ outlives render_: every path that resets it resets render_ first.
    job->set_solo(hosting);
    if (!job->start(document_->current(), *session_.folder(), request,
                    [hosting, track] { return hosting->chain_misses(track); }, why)) {
        return false;
    }
    render_ = std::move(job);
    render_said_ = 0;
    announce_render(api::RenderState::Running, 0, track, "");
    return true;
}

void EngineControlServer::follow_render() {
    if (!render_) return;
    const model::Id track = render_->request().track;
    RenderResult result;
    std::string error;
    bool cancelled = false;
    if (!render_->poll(result, error, cancelled)) {
        // A step in a hundred: a long render is not a flood of events.
        const uint32_t p = static_cast<uint32_t>(render_->progress() * 1000.0);
        if (p >= render_said_ + 10) {
            render_said_ = p;
            announce_render(api::RenderState::Running, p, track, "");
        }
        return;
    }
    const RenderRequest request = render_->request();
    const RenderBasis basis = render_->basis();
    render_.reset();
    const std::string file = *session_.folder() + "/" + result.relative_path;
    if (cancelled) {
        announce_render(api::RenderState::Cancelled, 0, track,
                        "the render was cancelled; nothing was changed");
        return;
    }
    if (!error.empty()) {
        announce_render(api::RenderState::Failed, 0, track, error);
        return;
    }
    // A take that started meanwhile owns the playlists (structure_lock).
    if (takes_in_flight()) {
        std::remove(file.c_str());
        announce_render(api::RenderState::Failed, 0, track,
                        "a take started while the track rendered; nothing was changed");
        return;
    }
    std::vector<model::ReplicationUpdate> updates;
    // A stereo commit adds a track, which the engine may have no strip for.
    const model::MemberCheck check = [this](const model::Snapshot& at, model::MemberRef member) {
        return structure_refusal(at, member);
    };
    if (!place_render(*document_, *session_.folder(), request, basis, result, updates, error,
                      check)) {
        announce_render(api::RenderState::Failed, 0, track, error);
        return;
    }
    document_changed_by_engine(updates);
    // A commit sets the strip's trim, phase and filters to neutral, and a
    // stereo one adds a track with a fader and pan of its own.
    if (request.kind == model::RenderKind::Commit) apply_mix();
    announce_render(api::RenderState::Done, 1000, track, result.label);
}

}  // namespace sonora
