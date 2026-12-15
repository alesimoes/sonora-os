// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_mix_balance/mix_balance_bounce.h"

#include <cstdio>
#include <cstdlib>
#include <utility>

#include "sonora/api/bounce_report.h"

namespace sonora::ui_mix_balance {

namespace {

constexpr const char* kCannot = "Mix Balance could not render the tracks: ";

}  // namespace

std::string prefader_argument(const std::string& track_id) {
    api::BounceOptions o;
    o.source.kind = api::BounceSourceKind::Tracks;
    o.source.ids = {static_cast<std::uint64_t>(std::strtoull(track_id.c_str(), nullptr, 10))};
    o.pre_fader = true;
    // Float, undithered: the analyser measures the signal, not a delivery.
    o.file = api::BounceFile::Wav;
    o.format = api::BounceFormat::Float32;
    o.dither = api::BounceDither::None;
    o.name = "Mix Balance " + track_id;
    return api::format_bounce_argument(o);
}

BounceTrackRenderer::~BounceTrackRenderer() {
    // Gone while a render runs (the window's owner is going): the engine is
    // told to stop, and a cancelled bounce removes its own file.
    if (in_flight_ && link_.cancel) link_.cancel();
    for (const std::string& f : rendered_) {
        if (link_.remove) link_.remove(f);
        else std::remove(f.c_str());
    }
}

bool BounceTrackRenderer::start(const std::vector<std::string>& track_ids, std::string& error) {
    if (track_ids.empty()) {
        error = "no track is selected to render";
        return false;
    }
    if (!link_.send) {
        error = "this build has no engine to render the tracks";
        return false;
    }
    if (link_.export_running && link_.export_running()) {
        error = "a bounce is already running; wait for it or cancel it, then Analyse again";
        return false;
    }
    for (const std::string& id : track_ids) {
        char* end = nullptr;
        if (id.empty() || std::strtoull(id.c_str(), &end, 10) == 0 || *end != '\0') {
            error = "track id \"" + id + "\" is not a session track";
            return false;
        }
    }
    ids_ = track_ids;
    next_ = 0;
    files_.clear();
    status_ = Status::Running;
    error_.clear();
    send_next();
    if (status_ == Status::Failed) {
        error = error_;
        return false;
    }
    return true;
}

void BounceTrackRenderer::send_next() {
    std::string why;
    std::uint64_t seq = 0;
    const std::string argument = link_.argument ? link_.argument(ids_[next_]) : prefader_argument(ids_[next_]);
    if (!link_.send(argument, seq, why)) {
        end(Status::Failed, kCannot + why);
        return;
    }
    awaiting_ = seq;
    in_flight_ = true;
    silent_polls_ = 0;
}

void BounceTrackRenderer::end(Status s, const std::string& error) {
    in_flight_ = false;
    awaiting_ = 0;
    status_ = s;
    error_ = error;
}

TrackRenderer::Status BounceTrackRenderer::poll(std::map<std::string, std::string>& files, std::string& error) {
    if (status_ == Status::Running && in_flight_ && ++silent_polls_ > link_.max_silent_polls) {
        if (link_.cancel) link_.cancel();   // a late answer is no longer anyone's
        end(Status::Failed, std::string(kCannot) + "the engine stopped reporting the render");
    }
    // Sent from here, not from on_bounce(): that runs inside the host's read
    // of the engine's events, which must not send while it reads.
    if (status_ == Status::Running && !in_flight_ && next_ < ids_.size()) send_next();
    if (status_ == Status::Done) files = files_;
    if (status_ == Status::Failed) error = error_;
    return status_;
}

void BounceTrackRenderer::cancel() {
    if (status_ != Status::Running) return;
    cancel_asked_ = true;
    if (in_flight_ && link_.cancel) {
        link_.cancel();
        return;  // the engine's Cancelled event ends it
    }
    end(Status::Cancelled);
}

void BounceTrackRenderer::progress(int& done, int& total) const {
    done = static_cast<int>(next_);
    total = static_cast<int>(ids_.size());
}

bool BounceTrackRenderer::on_reply(std::uint64_t seq, bool ok, const std::string& message) {
    if (!in_flight_ || seq == 0 || seq != awaiting_) return false;
    awaiting_ = 0;
    silent_polls_ = 0;
    // Refused at once (recording, another export, a muted track): no event follows.
    if (!ok) end(Status::Failed, kCannot + message);
    return true;
}

std::string BounceTrackRenderer::path_of(const std::string& text) const {
    api::BounceReport r;
    std::string why;
    if (api::parse_bounce_report(text, r, why) && !r.absolute_path.empty()) return r.absolute_path;
    const std::string line = text.substr(0, text.find('\n'));
    if (!line.empty() && line.front() == '/') return line;
    const std::string folder = link_.session_folder ? link_.session_folder() : std::string();
    return folder.empty() ? line : folder + "/" + line;
}

bool BounceTrackRenderer::on_bounce(api::BounceState state, const std::string& text) {
    if (!in_flight_) return false;
    silent_polls_ = 0;
    if (static_cast<std::uint32_t>(state) > api::kLastBounceState) return true;
    switch (state) {
        case api::BounceState::Running: return true;
        case api::BounceState::Failed:
            end(Status::Failed, kCannot + text.substr(0, text.find('\n')));
            return true;
        case api::BounceState::Cancelled: end(Status::Cancelled); return true;
        case api::BounceState::Done:
        case api::BounceState::FinishedWithDropouts: break;
    }
    // Offline has no dropouts, but a file is a file: kept for the cleanup.
    const std::string path = path_of(text);
    rendered_.push_back(path);
    files_[ids_[next_]] = path;
    ++next_;
    in_flight_ = false;
    if (cancel_asked_) end(Status::Cancelled);
    else if (next_ == ids_.size()) end(Status::Done);
    return true;
}

}  // namespace sonora::ui_mix_balance
