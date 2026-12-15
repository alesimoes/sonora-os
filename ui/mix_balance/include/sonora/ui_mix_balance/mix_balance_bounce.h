// SPDX-License-Identifier: GPL-3.0-or-later
//
// Mix Balance's TrackRenderer on the engine's offline bounce (ADR-0315,
// amendment 2026-12-08): each listed track in turn as
//   mix.bounce source=tracks:<id> tap=prefader file=wav format=float32
// that is, the track through its own inserts and nothing after them. The
// engine runs one export at a time, offline on a worker, never on the audio
// thread and never through the live session, so playback goes on; it refuses
// while a take is recording, and that refusal ends the run with its words.
//
// The host feeds it the engine's answers: on_reply() with the reply to each
// mix.bounce it sent, on_bounce() with every Bounce event. While one of its
// renders is under way every Bounce event is its own (one export at a time),
// and on_bounce() says so, so the host keeps them from the Bounce window.
//
// The files are scratch: the renderer removes every one it rendered when it
// goes, so the host keeps it alive until the analyser has read them.
// Interface thread only.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "sonora/api/bounce.h"
#include "sonora/ui_mix_balance/mix_balance_runner.h"

namespace sonora::ui_mix_balance {

struct BounceLink {
    // Sends mix.bounce with `argument`; false, `why` set, when nothing was sent.
    std::function<bool(const std::string& argument, std::uint64_t& seq, std::string& why)> send;
    std::function<void()> cancel;                 // mix.bounce_cancel
    std::function<std::string()> session_folder;  // the engine's, for a relative path
    std::function<bool()> export_running;         // a bounce of the operator's is under way
    std::function<bool(const std::string& path)> remove;  // a scratch file; null: std::remove
    // Polls in a row with a render in flight and no word from the engine,
    // after which it is taken as lost. The engine says Running every 1 %, so
    // at the windows' 100 ms poll this is minutes of silence, not a slow render.
    std::uint32_t max_silent_polls = 3000;
    // The mix.bounce argument for one id; null: prefader_argument. Guitar
    // Rebuild renders a whole bus this way (ADR-0379 §6).
    std::function<std::string(const std::string& id)> argument;
};

// The mix.bounce argument of one track's pre-fader render.
std::string prefader_argument(const std::string& track_id);

class BounceTrackRenderer final : public TrackRenderer {
public:
    explicit BounceTrackRenderer(BounceLink link) : link_(std::move(link)) {}
    ~BounceTrackRenderer() override;
    BounceTrackRenderer(const BounceTrackRenderer&) = delete;
    BounceTrackRenderer& operator=(const BounceTrackRenderer&) = delete;

    bool start(const std::vector<std::string>& track_ids, std::string& error) override;
    Status poll(std::map<std::string, std::string>& files, std::string& error) override;
    void cancel() override;
    void progress(int& done, int& total) const override;

    // The reply to a mix.bounce; true when it answered this renderer's.
    bool on_reply(std::uint64_t seq, bool ok, const std::string& message);
    // A Bounce event; true when it is this renderer's (kept from the Bounce window).
    bool on_bounce(api::BounceState state, const std::string& text);

    // A render is under way: started, not yet ended.
    bool busy() const { return status_ == Status::Running && (in_flight_ || next_ < ids_.size()); }

    // The files rendered so far, absolute.
    const std::vector<std::string>& rendered() const { return rendered_; }

private:
    void send_next();
    void end(Status s, const std::string& error = {});
    std::string path_of(const std::string& text) const;

    BounceLink link_;
    std::vector<std::string> ids_;
    std::size_t next_ = 0;
    std::map<std::string, std::string> files_;
    std::vector<std::string> rendered_;
    std::uint64_t awaiting_ = 0;
    bool in_flight_ = false;
    bool cancel_asked_ = false;
    std::uint32_t silent_polls_ = 0;
    Status status_ = Status::Running;
    std::string error_;
};

}  // namespace sonora::ui_mix_balance
