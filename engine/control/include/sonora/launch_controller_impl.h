// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine's LaunchController (ADR-0224 sections 2 to 5): the clip
// launcher's control half over the open document and the session's record
// path. It resolves regions to clips, records takes into cells through the
// session's own punch takes (the disk thread writes them, checkpoints them
// and a crash leaves them recoverable like any take), and writes a played
// performance into the arrangement.
//
// The control thread's only: everything here allocates, reads files or
// applies operations. The audio thread is reached through LaunchAudioPort,
// whose rings are the audio side's (launch_voice_source.h, section 1).
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "sonora/launch_bounce.h"
#include "sonora/launch_controller.h"
#include "sonora/model/replication.h"
#include "sonora/session.h"

namespace sonora {

// The audio side of one session's launcher, built with the session: the
// launcher whose advance() Session::process() calls, the clip ring drained
// into its ClipTable before advance(), and the event ring it pushes one
// LaunchEvent per transition into. Every call is the control thread's half
// of a single-producer, single-consumer ring: none waits.
class LaunchAudioPort {
public:
    virtual ~LaunchAudioPort() = default;
    virtual launch::Launcher& launcher() = 0;
    // false: the clip ring is full; nothing was pushed.
    virtual bool push_clip(std::uint32_t track, std::uint32_t scene, const ResolvedClip& clip) = 0;
    // false: the event ring is empty.
    virtual bool pop_event(LaunchEvent& out) = 0;
    // Events the audio thread could not push to a full ring, ever.
    virtual std::uint64_t events_lost() const = 0;
};

struct LaunchControllerConfig {
    std::uint32_t tracks = 8;
    std::uint32_t scenes = 8;
    // The launcher's quantisation when a session opens (LauncherConfig).
    launch::Quantize quantize = launch::Quantize::Bar;
};

// A take a cell recorded, placed (take_closed()).
struct CellTakePlaced {
    std::uint32_t track = 0;
    std::uint32_t scene = 0;
    model::Id region = 0;   // 0 when nothing was placed
    // To send to every replica, in order.
    std::vector<model::ReplicationUpdate> updates;
    // Held notices: what went in other than as asked, or why nothing did.
    std::vector<std::string> notices;
    // The assignment and launch of the new region.
    LaunchReply launched;
};

class LaunchControllerImpl final : public LaunchController {
public:
    explicit LaunchControllerImpl(const LaunchControllerConfig& config);

    // A session opened: the document and the engine session it plays, and
    // the audio side built with it. Forgets everything of the session
    // before (reset()). Null pointers detach: a session closed. None is
    // owned; each must outlive the attachment.
    void attach(model::Document* document, Session* session, LaunchAudioPort* port);
    // The tempo and meter the launcher quantises against, as the audio side
    // was given it: where a cell take starts and how long its bars are.
    void set_transport(const launch::TransportSnapshot& transport) { transport_ = transport; }

    LaunchReply assign_region(std::uint32_t track, std::uint32_t scene,
                              launch::ClipId region) override;
    LaunchReply clear_cell(std::uint32_t track, std::uint32_t scene) override;
    LaunchReply set_quantize(launch::Quantize q) override;
    LaunchReply trigger_cell(std::uint32_t track, std::uint32_t scene) override;
    LaunchReply trigger_scene(std::uint32_t scene) override;
    LaunchReply stop_track(std::uint32_t track) override;
    LaunchReply stop_all() override;

    LaunchReply record_to_cell(const RecordToCellRequest& request) override;
    BounceResult bounce_to_arrangement(const BounceToArrangementRequest& request) override;

    // Also ends an open-ended cell take whose boundary the playhead has
    // passed, and a bars-long one at its end (Session::follow_punch_out()).
    void pump() override;
    LaunchCellView cell(std::uint32_t track, std::uint32_t scene) const override;
    void reset() override;

    // The control loop calls this for every take Session::closed_takes()
    // hands it, before add_closed_take(): true when record_to_cell()
    // started it, and then the take is placed here and must not be placed
    // again. Its region goes on the track's "Launcher" playlist as one undo
    // step, is assigned to the cell and launched.
    bool take_closed(const Session::ClosedTake& take, CellTakePlaced& out);
    // Updates bounce_to_arrangement() applied since the last call, in order,
    // for every replica.
    std::vector<model::ReplicationUpdate> take_updates();
    // Why the last refused record or bounce was refused, in words, when the
    // refusal alone does not say it (a take that could not start, a
    // document that refused the bounce). Empty otherwise.
    const std::string& last_error() const { return last_error_; }

    // The playlist cell takes are recorded onto (ADR-0224 section 3).
    static constexpr const char* kLauncherPlaylist = "Launcher";
    static constexpr const char* kRecordLabel = "Record to Cell";

private:
    struct CellTake {
        std::int32_t scene = launch::kNone;   // kNone: the column records nothing
        int take = 0;
        std::int64_t from = 0;
        // Where the region ends: the bars' end, or the boundary a trigger or
        // stop on the column landed on; kOpenEnd until one is known.
        std::int64_t to = LostEvents::kOpenEnd;
        bool ending = false;   // punch_out() asked
        // Launched once placed: the bars ran out, or its own cell was
        // triggered. A stop or another cell's trigger is not overridden.
        bool launch_after = false;
        // Started with its end as the punch's capture_to.
        bool in_band = false;
    };

    bool attached() const { return document_ != nullptr && session_ != nullptr && port_ != nullptr; }
    LaunchReply check_cell(std::uint32_t track, std::uint32_t scene) const;
    LaunchReply publish(std::uint32_t track, std::uint32_t scene,
                        std::shared_ptr<const ClipSource> source);
    // A trigger or stop on `track`'s column ends its open-ended cell take
    // at the boundary the command lands on.
    void end_cell_take(std::uint32_t track, bool launch_after);
    std::int64_t playhead() const;
    std::int64_t next_boundary_now() const;
    void follow_cell_takes();
    void log_event(const LaunchEvent& e);
    std::size_t index(std::uint32_t track, std::uint32_t scene) const {
        return static_cast<std::size_t>(scene) * config_.tracks + track;
    }

    LaunchControllerConfig config_;
    launch::TransportSnapshot transport_;
    launch::Quantize quantize_;
    model::Document* document_ = nullptr;
    Session* session_ = nullptr;
    LaunchAudioPort* port_ = nullptr;

    std::vector<LaunchCellView> views_;
    // What each cell holds, as last published to the audio side.
    std::vector<std::shared_ptr<const ClipSource>> cells_;
    // Every clip published this session, for a start whose cell has been
    // re-assigned since the start was queued.
    std::map<launch::ClipId, std::shared_ptr<const ClipSource>> published_;
    std::vector<CellTake> recording_;
    std::vector<LoggedEvent> log_;
    std::vector<LostEvents> holes_;
    // The last hole's `before` waits for the next logged event.
    bool hole_open_ = false;
    std::uint64_t lost_seen_ = 0;
    std::int64_t last_frame_ = INT64_MIN;
    std::vector<model::ReplicationUpdate> updates_;
    std::string last_error_;
};

}  // namespace sonora
