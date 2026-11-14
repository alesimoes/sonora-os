// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/launch_controller_impl.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "sonora/track.h"
#include "sonora/wav_reader.h"

namespace sonora {

namespace {

LaunchReply queued(bool pushed) {
    return LaunchReply{pushed ? LaunchRefusal::None : LaunchRefusal::QueueFull};
}

// The region `id` names and the display index of the track it lies on.
const model::Region* find_region(const model::Snapshot& s, model::Id id, std::size_t& track) {
    const auto& tracks = s.edit->tracks;
    for (std::size_t t = 0; t < tracks.size(); ++t) {
        for (const auto& p : tracks[t]->playlists) {
            for (const model::Region& r : p->regions) {
                if (r.id == id) {
                    track = t;
                    return &r;
                }
            }
        }
    }
    return nullptr;
}

const model::Playlist* playlist_named(const model::TrackEdit& t, const std::string& name) {
    for (const auto& p : t.playlists) {
        if (p->name == name) return p.get();
    }
    return nullptr;
}

std::string stem(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    const std::size_t dot = name.find_last_of('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

}  // namespace

LaunchControllerImpl::LaunchControllerImpl(const LaunchControllerConfig& config)
    : config_(config), quantize_(config.quantize) {
    reset();
}

void LaunchControllerImpl::attach(model::Document* document, Session* session,
                                  LaunchAudioPort* port) {
    document_ = document;
    session_ = session;
    port_ = port;
    reset();
}

void LaunchControllerImpl::reset() {
    const std::size_t cells = static_cast<std::size_t>(config_.tracks) * config_.scenes;
    views_.assign(cells, LaunchCellView{});
    cells_.assign(cells, nullptr);
    published_.clear();
    recording_.assign(config_.tracks, CellTake{});
    log_.clear();
    holes_.clear();
    hole_open_ = false;
    // Losses of a session before this one are not this log's holes.
    lost_seen_ = port_ != nullptr ? port_->events_lost() : 0;
    updates_.clear();
    last_error_.clear();
    quantize_ = config_.quantize;
}

LaunchReply LaunchControllerImpl::check_cell(std::uint32_t track, std::uint32_t scene) const {
    if (!attached()) return LaunchReply{LaunchRefusal::NoSession};
    if (track >= config_.tracks || scene >= config_.scenes) {
        return LaunchReply{LaunchRefusal::OutOfGrid};
    }
    return LaunchReply{};
}

// The clip reaches the audio side's table before the grid learns its id,
// so the table is never behind the grid (ADR-0224 section 2).
LaunchReply LaunchControllerImpl::publish(std::uint32_t track, std::uint32_t scene,
                                          std::shared_ptr<const ClipSource> source) {
    const ResolvedClip clip = source != nullptr ? source->clip : ResolvedClip{};
    if (!port_->push_clip(track, scene, clip)) return LaunchReply{LaunchRefusal::QueueFull};
    const std::size_t i = index(track, scene);
    if (!port_->launcher().assign_clip(track, scene, clip.clip)) {
        // The grid keeps the old clip, so the table must too. Should this
        // push fail as well, the table holds a clip the grid never names,
        // which ClipTable::find() refuses to play: silent, never wrong.
        const ResolvedClip old = cells_[i] != nullptr ? cells_[i]->clip : ResolvedClip{};
        port_->push_clip(track, scene, old);
        return LaunchReply{LaunchRefusal::QueueFull};
    }
    if (source != nullptr) published_[clip.clip] = source;
    cells_[i] = std::move(source);
    views_[i].clip = clip.clip;
    return LaunchReply{};
}

LaunchReply LaunchControllerImpl::assign_region(std::uint32_t track, std::uint32_t scene,
                                                launch::ClipId region) {
    if (const LaunchReply r = check_cell(track, scene); !r.ok()) return r;
    std::size_t on = 0;
    const model::Region* found =
        region == launch::kNoClip ? nullptr : find_region(document_->current(), region, on);
    if (found == nullptr) return LaunchReply{LaunchRefusal::NoSuchRegion};
    if (on != track) return LaunchReply{LaunchRefusal::RegionOnOtherTrack};
    if (found->length <= 0) return LaunchReply{LaunchRefusal::EmptyRegion};
    auto source = std::make_shared<ClipSource>();
    source->clip = ResolvedClip{region, found->source_offset, found->length, found->gain_db};
    source->name = found->name;
    source->channels = found->channels;
    return publish(track, scene, std::move(source));
}

LaunchReply LaunchControllerImpl::clear_cell(std::uint32_t track, std::uint32_t scene) {
    if (const LaunchReply r = check_cell(track, scene); !r.ok()) return r;
    return publish(track, scene, nullptr);
}

LaunchReply LaunchControllerImpl::set_quantize(launch::Quantize q) {
    if (!attached()) return LaunchReply{LaunchRefusal::NoSession};
    if (!port_->launcher().set_quantize(q)) return LaunchReply{LaunchRefusal::QueueFull};
    quantize_ = q;
    return LaunchReply{};
}

std::int64_t LaunchControllerImpl::playhead() const {
    return static_cast<std::int64_t>(session_->transport().playhead());
}

std::int64_t LaunchControllerImpl::next_boundary_now() const {
    return launch::next_boundary(playhead(), transport_, quantize_);
}

void LaunchControllerImpl::end_cell_take(std::uint32_t track, bool launch_after) {
    CellTake& take = recording_[track];
    if (take.scene == launch::kNone || take.to != LostEvents::kOpenEnd) return;
    take.to = std::max(take.from, next_boundary_now());
    take.launch_after = launch_after;
}

LaunchReply LaunchControllerImpl::trigger_cell(std::uint32_t track, std::uint32_t scene) {
    if (const LaunchReply r = check_cell(track, scene); !r.ok()) return r;
    const LaunchReply r = queued(port_->launcher().trigger_cell(track, scene));
    if (r.ok()) {
        end_cell_take(track, recording_[track].scene == static_cast<std::int32_t>(scene));
    }
    return r;
}

LaunchReply LaunchControllerImpl::trigger_scene(std::uint32_t scene) {
    if (const LaunchReply r = check_cell(0, scene); !r.ok()) return r;
    const LaunchReply r = queued(port_->launcher().trigger_scene(scene));
    if (r.ok()) {
        for (std::uint32_t t = 0; t < config_.tracks; ++t) {
            end_cell_take(t, recording_[t].scene == static_cast<std::int32_t>(scene));
        }
    }
    return r;
}

LaunchReply LaunchControllerImpl::stop_track(std::uint32_t track) {
    if (const LaunchReply r = check_cell(track, 0); !r.ok()) return r;
    const LaunchReply r = queued(port_->launcher().stop_track(track));
    if (r.ok()) end_cell_take(track, false);
    return r;
}

LaunchReply LaunchControllerImpl::stop_all() {
    if (!attached()) return LaunchReply{LaunchRefusal::NoSession};
    const LaunchReply r = queued(port_->launcher().stop_all());
    if (r.ok()) {
        for (std::uint32_t t = 0; t < config_.tracks; ++t) end_cell_take(t, false);
    }
    return r;
}

LaunchReply LaunchControllerImpl::record_to_cell(const RecordToCellRequest& request) {
    last_error_.clear();
    if (const LaunchReply r = check_cell(request.track, request.scene); !r.ok()) return r;
    const auto& tracks = session_->tracks();
    if (request.track >= tracks.size() || !tracks[request.track]->rec_armed()) {
        return LaunchReply{LaunchRefusal::NotArmed};
    }
    if (recording_[request.track].scene != launch::kNone) {
        return LaunchReply{LaunchRefusal::CellRecording};
    }
    // The session records one take at a time, so a cell take on another
    // column is an open take to this one as a linear take is.
    if (session_->recording_take() != 0 || session_->takes_closing()) {
        return LaunchReply{LaunchRefusal::TakeOpen};
    }
    CellTake take;
    take.scene = static_cast<std::int32_t>(request.scene);
    take.from = next_boundary_now();
    const double bar = launch::step_frames(transport_, launch::Quantize::Bar);
    if (request.bars > 0 && bar > 0.0) {
        take.to = take.from + std::llround(request.bars * bar);
        take.launch_after = true;
        take.in_band = true;
    }
    // The launcher only chooses the frames; the take is the session's own
    // punch (ADR-0224 section 3, ADR-0016), so the disk thread writes and
    // checkpoints it and a crash leaves it to recovery like any other.
    PunchRange range;
    range.capture_from = static_cast<std::uint64_t>(take.from);
    range.monitor_in = range.capture_from;
    range.start = range.capture_from;
    if (take.to != LostEvents::kOpenEnd) {
        range.capture_to = static_cast<std::uint64_t>(take.to);
        range.monitor_out = range.capture_to;
    }
    take.take = session_->next_free_take();
    if (!session_->start_punch(take.take, range, &last_error_)) {
        // No refusal of the contract names a take that cannot start (a disk
        // error, the take numbers spent); last_error() says which.
        return LaunchReply{LaunchRefusal::TakeOpen};
    }
    recording_[request.track] = take;
    return LaunchReply{};
}

void LaunchControllerImpl::follow_cell_takes() {
    for (CellTake& take : recording_) {
        if (take.scene == launch::kNone || take.ending || take.to == LostEvents::kOpenEnd) {
            continue;
        }
        if (playhead() < take.to) continue;
        // A bars-long take closes in band at capture_to, once the audio
        // thread has recorded up to it; one ended by a trigger records on
        // past its boundary until this, and is cut back to it when placed.
        take.ending = take.in_band ? session_->follow_punch_out() : session_->punch_out();
    }
}

void LaunchControllerImpl::log_event(const LaunchEvent& e) {
    if (hole_open_) {
        holes_.back().before = e.frame;
        hole_open_ = false;
    }
    for (std::uint32_t s = 0; s < config_.scenes; ++s) views_[index(e.track, s)].playing = false;
    LoggedEvent logged{e, nullptr};
    if (e.kind == launch::Transition::Kind::Start && e.track < config_.tracks &&
        e.scene < config_.scenes) {
        views_[index(e.track, e.scene)].playing = true;
        const auto& cell = cells_[index(e.track, e.scene)];
        if (cell != nullptr && cell->clip.clip == e.clip) {
            logged.source = cell;
        } else if (const auto it = published_.find(e.clip); it != published_.end()) {
            // Re-assigned after the start was queued: what played is the
            // clip the event names.
            logged.source = it->second;
        }
    }
    log_.push_back(std::move(logged));
    last_frame_ = e.frame;
}

void LaunchControllerImpl::pump() {
    if (!attached()) return;
    const std::int64_t before = last_frame_;
    LaunchEvent e;
    while (port_->pop_event(e)) {
        if (e.track < config_.tracks) log_event(e);
    }
    const std::uint64_t lost = port_->events_lost();
    if (lost > lost_seen_) {
        holes_.push_back(LostEvents{before, LostEvents::kOpenEnd, lost - lost_seen_});
        hole_open_ = true;
        lost_seen_ = lost;
    }
    follow_cell_takes();
}

LaunchCellView LaunchControllerImpl::cell(std::uint32_t track, std::uint32_t scene) const {
    if (track >= config_.tracks || scene >= config_.scenes) return LaunchCellView{};
    LaunchCellView v = views_[index(track, scene)];
    v.recording = recording_[track].scene == static_cast<std::int32_t>(scene);
    return v;
}

BounceResult LaunchControllerImpl::bounce_to_arrangement(
    const BounceToArrangementRequest& request) {
    last_error_.clear();
    if (!attached()) return BounceResult{LaunchRefusal::NoSession};
    if (session_->recording_take() != 0) return BounceResult{LaunchRefusal::TakeOpen};
    if (request.to_frame <= request.from_frame) return BounceResult{LaunchRefusal::BadRange};
    pump();
    BounceResult result;
    result.events_lost = events_lost_in(holes_, request.from_frame, request.to_frame);
    const BouncePlan plan = plan_bounce(
        document_->current(),
        bounce_passes(log_, config_.tracks, request.from_frame, request.to_frame));
    if (plan.regions == 0) {
        result.refusal = LaunchRefusal::NothingToBounce;
        return result;
    }
    for (const model::Compound& c : plan.compounds) {
        model::ReplicationUpdate u;
        if (!document_->apply(model::Operation{c}, u, last_error_)) {
            // The model refused passes the planner built: a bug, said in
            // words. What an earlier part placed stays, and is sent.
            result.refusal = LaunchRefusal::NothingToBounce;
            return result;
        }
        updates_.push_back(std::move(u));
        result.regions_placed += static_cast<std::uint32_t>(c.ops.size());
    }
    return result;
}

namespace {

// A closed file as a source, read from disk as add_closed_take() reads one:
// the length on disk is the length in the session.
bool read_source(const std::string& folder, const DiskThread::ClosedFile& f, std::uint32_t rate,
                 model::Id id, model::Source& out, std::string& why) {
    const std::string prefix = folder + "/";
    if (f.path.compare(0, prefix.size(), prefix) != 0) {
        why = f.path + " is not in the open session's folder, " + folder;
        return false;
    }
    WavReader file;
    if (!file.open(f.path, why)) return false;
    if (file.frames() <= 0) {
        why = f.path + ": no audio";
        return false;
    }
    if (file.sample_rate() != rate) {
        why = f.path + ": recorded at " + std::to_string(file.sample_rate()) +
              " Hz, and the session runs at " + std::to_string(rate) + " Hz";
        return false;
    }
    out = model::Source{};
    out.id = id;
    out.path = f.path.substr(prefix.size());
    out.channels = file.channels();
    out.length = file.frames();
    out.format = file.encoding() == WavReader::Encoding::Float32 ? model::AudioFormat::Float32
                                                                 : model::AudioFormat::Int24;
    out.time_reference = static_cast<std::int64_t>(file.time_reference());
    out.kind = model::SourceKind::Recorded;
    return true;
}

}  // namespace

bool LaunchControllerImpl::take_closed(const Session::ClosedTake& closed, CellTakePlaced& out) {
    if (!attached()) return false;
    std::uint32_t track = 0;
    while (track < config_.tracks && (recording_[track].scene == launch::kNone ||
                                      recording_[track].take != closed.take)) {
        ++track;
    }
    if (track == config_.tracks) return false;
    const CellTake take = recording_[track];
    recording_[track] = CellTake{};
    out = CellTakePlaced{};
    out.track = track;
    out.scene = static_cast<std::uint32_t>(take.scene);
    const std::string which = "cell take " + std::to_string(closed.take);

    const model::Snapshot& doc = document_->current();
    const auto& tracks = doc.edit->tracks;
    model::Compound step;
    step.label = kRecordLabel;
    model::Id next = doc.next_id;
    for (const DiskThread::ClosedFile& f : closed.files) {
        if (!f.failure.empty()) {
            out.notices.push_back(which + " was cut short: " + f.path + ": " + f.failure);
        }
        if (f.frames == 0) continue;
        const auto on = static_cast<std::size_t>(f.track);
        const model::TrackEdit* t = on < tracks.size() ? tracks[on].get() : nullptr;
        model::AddSource src;
        std::string why;
        if (!read_source(*session_->folder(), f, doc.settings.sample_rate, next, src.source,
                         why)) {
            out.notices.push_back(which + " is on disk but not in the session: " + why);
            continue;
        }
        ++next;
        src.source.take = closed.take;
        src.source.latency_compensation = closed.latency;
        if (t != nullptr) src.source.recorded_on_track = t->id;
        const model::Source source = src.source;
        step.ops.emplace_back(std::move(src));
        // Another armed track recorded with the cell: its audio is kept in
        // the pool, never put on a timeline the operator did not ask for.
        if (f.track != static_cast<int>(track) || t == nullptr ||
            t->kind != model::TrackKind::Audio || source.channels < t->channels) {
            out.notices.push_back(which + " on track " + std::to_string(f.track + 1) +
                                  " is in the session's audio, not in a cell");
            continue;
        }
        // The file is labelled with the frame its first sample lines up
        // with; the cell holds [from, to) of it, the rest is handle.
        const std::int64_t file_end = source.time_reference + source.length;
        const std::int64_t position = std::max(take.from, source.time_reference);
        const std::int64_t end = std::min(take.to, file_end);
        if (end <= position) {
            out.notices.push_back(which + " captured nothing inside its cell's bars");
            continue;
        }
        model::Id playlist = 0;
        if (const model::Playlist* p = playlist_named(*t, kLauncherPlaylist)) {
            playlist = p->id;
        } else {
            playlist = next++;
            step.ops.emplace_back(model::AddPlaylist{t->id, playlist, kLauncherPlaylist, {}});
        }
        model::PlaceRegion place;
        place.playlist = playlist;
        place.region.id = next++;
        place.split_right_id = next++;
        place.region.name = stem(source.path);
        place.region.position = position;
        place.region.length = end - position;
        place.region.source_offset = position - source.time_reference;
        for (std::uint16_t c = 0; c < t->channels; ++c) {
            place.region.channels.push_back({source.id, c});
        }
        out.region = place.region.id;
        step.ops.emplace_back(std::move(place));
    }
    if (step.ops.empty()) return true;
    model::ReplicationUpdate u;
    std::string error;
    if (!document_->apply(model::Operation{step}, u, error)) {
        // The model refused what was built here, a bug: the audio stays on
        // disk, offered as an orphan at the next open.
        out.notices.push_back(which + " was refused: " + error);
        out.region = 0;
        return true;
    }
    out.updates.push_back(std::move(u));
    if (out.region == 0) return true;
    out.launched = assign_region(out.track, out.scene, out.region);
    // A take ended by bars, or by its own cell's trigger, plays on from the
    // boundary it ended at; a stop, or another cell's trigger, wins.
    if (out.launched.ok() && take.launch_after) out.launched = trigger_cell(out.track, out.scene);
    return true;
}

std::vector<model::ReplicationUpdate> LaunchControllerImpl::take_updates() {
    std::vector<model::ReplicationUpdate> out;
    out.swap(updates_);
    return out;
}

}  // namespace sonora
