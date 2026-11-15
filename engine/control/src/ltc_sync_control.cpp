// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ltc_sync_control.h"

#include <utility>

#include "sonora/command.h"

namespace sonora {

sync::LtcSessionTimecode ltc_session_timecode(const model::Timecode& timecode) {
    sync::LtcSessionTimecode t;
    t.origin = timecode.origin;
    switch (timecode.fps) {
        case model::Fps::F24: t.rate = api::LtcSyncRate::Fps24; break;
        case model::Fps::F25: t.rate = api::LtcSyncRate::Fps25; break;
        case model::Fps::F29_97df: t.rate = api::LtcSyncRate::Fps2997Drop; break;
        case model::Fps::F30: t.rate = api::LtcSyncRate::Fps30; break;
        case model::Fps::F23_976:
            t.has_ltc_rate = false;
            t.rate_name = "23.976";
            return t;
        case model::Fps::F29_97:
            t.has_ltc_rate = false;
            t.rate_name = "29.97 non-drop";
            return t;
    }
    t.rate_name = api::ltc_rate_text(t.rate);
    return t;
}

LtcSyncControl::LtcSyncControl(EngineControlServer& server, sync::LtcChannelTap* tap,
                               const sync::LtcSyncFormat& format, Deps deps)
    : client_(server), tap_(tap), deps_(std::move(deps)) {
    if (tap_ != nullptr) runner_ = std::make_unique<sync::LtcSyncRunner>(client_, *tap_, format);
}

void LtcSyncControl::install(CommandRegistry& registry) {
    registry.install(api::kLtcSyncCommand,
                     ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
                         const bool ok = set(ctx.argument, why);
                         // Held in the Sync window until the next accepted
                         // request, not only on the status line.
                         reason_ = ok ? std::string() : why;
                         announce();
                         return ok;
                     }));
}

bool LtcSyncControl::set(const std::string& argument, std::string& why) {
    api::LtcSyncSettings settings;
    if (!api::parse_ltc_sync(argument, settings, why)) return false;
    if (runner_ == nullptr) {
        if (settings.mode == api::LtcSyncMode::Off) return true;
        why = "this engine was started without the LTC tap; LTC sync is not available";
        return false;
    }
    // Connected on first use: the server is running by the time a command
    // arrives, and an engine that never syncs never has this client.
    if (settings.mode != api::LtcSyncMode::Off && !client_.connect(why)) return false;
    const model::Timecode timecode = deps_.timecode();
    if (!runner_->configure(settings, ltc_session_timecode(timecode), why)) return false;
    timecode_ = timecode;
    return true;
}

void LtcSyncControl::session_opened() {
    if (!active()) return;
    timecode_ = deps_.timecode();
    std::string why;
    if (runner_->session_opened(ltc_session_timecode(timecode_), why)) {
        reason_.clear();
    } else {
        reason_ = "LTC sync stopped: " + why;
        // Held for every interface, not only in the Sync window.
        api::EngineEvent notice;
        notice.kind = api::EventKind::Notice;
        notice.text = reason_;
        deps_.post(notice);
    }
    announce();
}

void LtcSyncControl::follow(uint64_t now_ms) {
    if (!active()) return;
    if (now_ms - last_tick_ms_ < kTickMs) return;
    last_tick_ms_ = now_ms;
    if (!(deps_.timecode() == timecode_)) {
        session_opened();
        if (!active()) return;
    }
    runner_->tick();
    const api::LtcSyncReport now = report();
    const bool changed = now.status != said_.status || now.settings != said_.settings ||
                         now.has_time != said_.has_time || now.trouble != said_.trouble;
    const bool moved = now.has_time && !(now.time == said_.time);
    if (changed || (moved && now_ms - last_time_event_ms_ >= kTimeEventMs)) {
        last_time_event_ms_ = now_ms;
        announce();
    }
}

api::LtcSyncReport LtcSyncControl::report() const {
    api::LtcSyncReport r;
    if (runner_) {
        r.settings = runner_->settings();
        r.status = runner_->status();
        r.has_time = runner_->has_time();
        r.time = runner_->time();
        r.trouble = runner_->problems();
    }
    r.reason = reason_;
    return r;
}

void LtcSyncControl::announce() {
    said_ = report();
    deps_.post(api::ltc_sync_event(said_));
}

}  // namespace sonora
