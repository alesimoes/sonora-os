// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/session.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "denormals.h"
#include "sonora/device_pad.h"
#include "path_sink.h"
#include "sonora/chain_key.h"
#include "sonora/frame_text.h"
#include "sonora/plan_graph.h"

namespace sonora {
namespace {

bool make_dir(const std::string& path) {
    // The non-throwing overloads only: a refusal is an answer here, not an
    // exception. create_directory is false both for "already there" and for
    // a failure, so a directory is what settles it.
    namespace fs = std::filesystem;
    std::error_code ec;
    if (fs::create_directory(path, ec)) return true;
    return !ec && fs::is_directory(path, ec);
}

std::string audio_dir(const std::string& session_dir) {
    return session_dir + "/Audio Files";
}

std::string take_file_name(const std::string& track, int take) {
    char digits[16];
    std::snprintf(digits, sizeof digits, "%02d", take);
    return track + "_" + digits + ".wav";
}

std::string track_name(int number) {
    char name[32];
    std::snprintf(name, sizeof name, "Audio %d", number);
    return name;
}

// The number in a run of decimal digits, or 0 if the run is empty, holds
// anything else, or is longer than `max_digits`. The bound is what keeps a
// run of any length from overflowing.
int parse_number(const std::string& s, std::size_t begin, std::size_t end,
                 std::size_t max_digits) {
    if (end <= begin || end - begin > max_digits) return 0;
    int n = 0;
    for (std::size_t k = begin; k < end; ++k) {
        if (s[k] < '0' || s[k] > '9') return 0;
        n = n * 10 + (s[k] - '0');
    }
    return n;
}

// The take number in `name` if it is exactly what start_recording() would
// write for some track of a session, or 0. Any "Audio <n>" counts, not only
// the tracks open now: the same folder may have been recorded with more.
// Anything looser lets a stray file set the counter: "Guitar_20261012.wav"
// would make the next take 20261013.
int take_of(const std::string& name) {
    const std::string ext = ".wav";
    if (name.size() <= ext.size() ||
        name.compare(name.size() - ext.size(), ext.size(), ext) != 0) {
        return 0;
    }
    const std::size_t end = name.size() - ext.size();
    const std::size_t under = name.rfind('_', end);
    if (under == std::string::npos) return 0;
    const int take = parse_number(name, under + 1, end, 4);  // 4 == digits in kMaxTake
    if (take < 1 || take > Session::kMaxTake) return 0;

    const std::string prefix = "Audio ";
    if (name.compare(0, prefix.size(), prefix) != 0) return 0;
    const int track = parse_number(name, prefix.size(), under, 9);
    if (track < 1) return 0;
    // Round-tripped rather than compared piecewise, so "Audio 1_1.wav",
    // "Audio 01_05.wav" and "Audio 1_0005.wav" -- not spellings we produce --
    // do not count.
    return take_file_name(track_name(track), take) == name ? take : 0;
}

}  // namespace

std::string take_description(int take, uint64_t track_id, const std::string& session,
                             const PunchRange* punch, const LoopRange* loop,
                             const std::string& session_id, uint32_t latency) {
    constexpr std::size_t kMax = 255;
    std::string head = "sonora take=" + std::to_string(take);
    if (track_id != 0) head += " track=" + std::to_string(track_id);
    if (loop != nullptr) {
        head += " loop=" + std::to_string(loop->from) + "-" + std::to_string(loop->to);
    } else if (punch != nullptr) {
        head += " punch=" + std::to_string(punch->monitor_in) + "-" +
                std::to_string(punch->monitor_out);
    }
    if (latency != 0) head += " lat=" + std::to_string(latency);
    if (!session_id.empty()) head += " id=" + session_id;
    head += " session=";
    const std::size_t room = kMax - std::min(kMax, head.size());
    std::size_t n = std::min(room, session.size());
    // Back off continuation bytes (10xxxxxx) so the cut lands before a
    // character's lead byte, not inside the character.
    if (n < session.size()) {
        while (n > 0 && (static_cast<unsigned char>(session[n]) & 0xC0) == 0x80) --n;
    }
    return head + session.substr(0, n);
}

bool loop_of_description(const std::string& description, uint64_t& from, uint64_t& to) {
    const std::size_t name = description.find(" session=");
    const std::string head = description.substr(0, name);
    const std::string key = " loop=";
    const std::size_t at = head.find(key);
    if (head.compare(0, 7, "sonora ") != 0 || at == std::string::npos) return false;
    const std::size_t begin = at + key.size();
    const std::size_t dash = head.find('-', begin);
    if (dash == std::string::npos) return false;
    std::size_t end = head.find(' ', dash);
    if (end == std::string::npos) end = head.size();
    const auto number = [&head](std::size_t b, std::size_t e, uint64_t& out) {
        if (b == e || e - b > 19) return false;
        uint64_t v = 0;
        for (std::size_t i = b; i < e; ++i) {
            if (head[i] < '0' || head[i] > '9') return false;
            v = v * 10 + static_cast<uint64_t>(head[i] - '0');
        }
        out = v;
        return true;
    };
    uint64_t a = 0;
    uint64_t b = 0;
    if (!number(begin, dash, a) || !number(dash + 1, end, b) || b <= a) return false;
    from = a;
    to = b;
    return true;
}

bool parse_take_description(const std::string& description, TakeDescription& out) {
    const std::string key = " session=";
    const std::size_t name = description.find(key);
    if (name == std::string::npos) return false;
    const std::string head = description.substr(0, name);
    const auto number = [](const std::string& s, uint64_t& v) {
        if (s.empty() || s.size() > 19) return false;
        v = 0;
        for (const char c : s) {
            if (c < '0' || c > '9') return false;
            v = v * 10 + static_cast<uint64_t>(c - '0');
        }
        return true;
    };
    const auto range = [&number](const std::string& s, uint64_t& a, uint64_t& b) {
        const std::size_t dash = s.find('-');
        return dash != std::string::npos && number(s.substr(0, dash), a) &&
               number(s.substr(dash + 1), b) && b > a;
    };
    TakeDescription d;
    std::size_t at = 0;
    bool first = true;
    while (at <= head.size()) {
        std::size_t end = head.find(' ', at);
        if (end == std::string::npos) end = head.size();
        const std::string word = head.substr(at, end - at);
        at = end + 1;
        if (first) {
            if (word != "sonora") return false;
            first = false;
            continue;
        }
        const std::size_t eq = word.find('=');
        if (eq == std::string::npos) return false;
        const std::string k = word.substr(0, eq);
        const std::string v = word.substr(eq + 1);
        uint64_t n = 0;
        if (k == "take") {
            if (d.take != 0 || !number(v, n) || n == 0 || n > INT32_MAX) return false;
            d.take = static_cast<int>(n);
        } else if (k == "track") {
            if (d.track_id != 0 || !number(v, n) || n == 0) return false;
            d.track_id = n;
        } else if (k == "punch" || k == "loop") {
            if (d.punched || d.looped || !range(v, d.from, d.to)) return false;
            (k == "punch" ? d.punched : d.looped) = true;
        } else if (k == "lat") {
            if (d.latency != 0 || !number(v, n) || n == 0 || n > UINT32_MAX) return false;
            d.latency = static_cast<uint32_t>(n);
        } else if (k == "id") {
            if (!d.session_id.empty() || v.empty() || v.size() > 64) return false;
            for (const char c : v) {
                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || c == '-')) return false;
            }
            d.session_id = v;
        } else {
            return false;
        }
    }
    if (d.take == 0) return false;
    d.session = description.substr(name + key.size());
    out = std::move(d);
    return true;
}

Session::Session(SessionConfig cfg, ChainRunner* chains) : Session(std::move(cfg)) {
    chains_.store(chains, std::memory_order_release);
}

Session::Session(SessionConfig cfg)
    : cfg_(std::move(cfg)),
      folder_(std::make_shared<const std::string>(cfg_.dir)),
      session_name_(cfg_.name) {
    transport_ = std::make_unique<Transport>(cfg_.sample_rate);
    probe_ = std::make_unique<LatencyProbe>(cfg_.sample_rate);
    device_pad_ = std::make_unique<DevicePad>(cfg_.playback.device_pad_inputs, cfg_.playback.device_pad_outputs,
                                              cfg_.playback.max_device_pad_frames,
                                              cfg_.playback.max_block_frames);
    click_ = std::make_unique<Click>(cfg_.sample_rate);

    const auto ring_frames =
        static_cast<std::size_t>(cfg_.ring_seconds * cfg_.sample_rate);

    std::vector<Track*> raw;
    for (int i = 0; i < cfg_.track_count; ++i) {
        tracks_.push_back(std::make_unique<Track>(i, track_name(i + 1),
                                                  cfg_.channels_per_track,
                                                  ring_frames));
        raw.push_back(tracks_.back().get());
    }

    const auto tracks_n = static_cast<uint32_t>(cfg_.track_count);
    live_tracks_.store(tracks_n, std::memory_order_relaxed);
    // timeline-model.md: at least four records per track; a take started
    // over another pushes two at once, and the disk thread wakes every 10 ms.
    // A loop take adds a Wrap per track per pass, and start_loop() holds a
    // pass to one block at least (RT audit of PR #117).
    const double stall_blocks =
        std::ceil(std::max(0.0, cfg_.disk_stall_seconds) * cfg_.sample_rate /
                  std::max<uint32_t>(1, cfg_.playback.max_block_frames));
    const uint32_t records = cfg_.boundary_records
                                 ? cfg_.boundary_records
                                 : std::max<uint32_t>(64, 8 * tracks_n) +
                                       tracks_n * static_cast<uint32_t>(stall_blocks);
    boundaries_ = std::make_unique<RingBuffer<CaptureBoundary>>(records);
    // One more than it holds: the ring keeps a slot empty.
    punches_ = std::make_unique<RingBuffer<PunchRecord>>(cfg_.playback.punch_capacity + 1);
    punch_slots_ = static_cast<uint32_t>(punches_->capacity());
    punch_table_.reset(new PunchRecord[punch_slots_]);
    for (uint32_t k = 0; k < punch_slots_; ++k) punch_table_[k] = kWholeTake;
    punch_stored_.reset(new uint64_t[punch_slots_]());
    monitor_pos_.reset(new float[tracks_n + 1]());
    monitor_stamp_.reset(new uint64_t[tracks_n + 1]());
    source_seen_.reset(new uint64_t[tracks_n + 1]());
    window_take_.reset(new uint32_t[tracks_n + 1]);
    for (uint32_t t = 0; t <= tracks_n; ++t) window_take_[t] = kNoWindow;
    window_start_.reset(new uint32_t[tracks_n + 1]());
    captured_.reset(new uint64_t[tracks_n + 1]());

    // 64 kframes per disk write keeps syscall count low without stalling.
    disk_ = std::make_unique<DiskThread>(std::move(raw), 65536, *boundaries_,
                                         cfg_.loop_pass_cap);
    disk_->set_checkpoint_interval(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::duration<double>(cfg_.sync_seconds)));

    const PlaybackConfig& pb = cfg_.playback;
    const auto tracks = static_cast<uint32_t>(cfg_.track_count);
    max_block_ = pb.max_block_frames;
    // ADR-0009 §4.4: the window must outlast a read; until Unverified 1 is
    // measured the read latency term is the configured placeholder, plus a
    // block.
    window_frames_ = static_cast<int64_t>(pb.window_seconds * cfg_.sample_rate) + max_block_;
    const auto window_chunks =
        static_cast<uint32_t>((window_frames_ + pb.chunk_frames - 1) / pb.chunk_frames);
    ReaderConfig rc;
    rc.chunk_frames = pb.chunk_frames;
    rc.window_frames = window_frames_;
    rc.max_sources = pb.max_sources;
    // A track's demand is channels x (ceil(overlap / C) + 1) per window
    // (ADR-0009 §4.3); two plans may need disjoint chunks, and during a
    // loop take each needs a second window at A.
    rc.pool_chunks = pb.pool_chunks
                         ? pb.pool_chunks
                         : reader_pool_chunks(tracks, cfg_.channels_per_track, window_chunks);
    plans_ = std::make_unique<PlanExchange>();
    reader_ = std::make_unique<DiskReader>(rc, *plans_, *transport_);
    commands_ = std::make_unique<RingBuffer<RtCommand>>(pb.command_capacity);
    param_commands_ = std::make_unique<RingBuffer<RtCommand>>(
        pb.plugin_param_capacity ? pb.plugin_param_capacity : 1);
    params_.reset(new RtCommand[param_commands_->capacity()]());
    // Room for a full ring of posted changes and every lane of a plan in
    // the same callback (ADR-0027 §5).
    max_plugin_lanes_ = pb.max_plugin_lanes;
    node_params_.reset(new ChainParamEvent[param_commands_->capacity() + max_plugin_lanes_]());
    lane_sent_.reset(new float[max_plugin_lanes_ + 1]());
    lane_has_sent_.reset(new uint8_t[max_plugin_lanes_ + 1]());

    // Every track with a chain, and every bus: the largest graph a plan can
    // have.
    max_buses_ = pb.max_buses;
    // An output path adds a sink after its return, and a return or the
    // Master with an insert a chain node (ADR-0244).
    scratch_buffers_ = graph_nodes(tracks, tracks) + 4 * max_buses_ + 1;
    // The store-to-node index (#68 RT audit N1). A plan has at most one
    // InsertChain node per track, per bus and for the Master.
    max_param_stores_ = pb.max_param_stores;
    max_order_ = tracks + max_buses_ + 1;
    store_order_.reset(new uint32_t[max_param_stores_ + 1]);
    for (uint32_t s = 0; s <= max_param_stores_; ++s) store_order_[s] = kNoNode;
    node_order_.reset(new uint32_t[scratch_buffers_ + 1]);
    for (uint32_t n = 0; n <= scratch_buffers_; ++n) node_order_[n] = kNoNode;
    order_store_.reset(new uint32_t[max_order_ + 1]());
    order_first_.reset(new uint32_t[max_order_ + 1]());
    order_count_.reset(new uint32_t[max_order_ + 1]());
    order_pos_.reset(new uint32_t[max_order_ + 1]());
    order_node_.reset(new uint32_t[max_order_ + 1]());
    order_lanes_.reset(new uint32_t[max_order_ + 1]());
    scratch_.reset(new float[static_cast<std::size_t>(scratch_buffers_) * 2 * max_block_]());
    track_buf_.reset(new float[2 * static_cast<std::size_t>(max_block_)]());
    vs_buf_.reset(new float[2 * static_cast<std::size_t>(max_block_)]());
    // Here, before any backend can call process(): prepare() allocates, and
    // a meter the audio thread can reach is never prepared again (RT audit
    // of #315, condition 1). A track meter is peak only; loudness per track
    // comes with the staggered reset (ADR-0013 amendment of 2026-11-03).
    dsp::TrackMeter::Options track_meter;
    track_meter.loudness = cfg_.track_loudness;
    track_meter.true_peak = cfg_.track_loudness;
    track_meters_.reset(new dsp::TrackMeter[tracks]);
    for (uint32_t t = 0; t < tracks; ++t) {
        track_meters_[t].prepare(cfg_.sample_rate, max_block_, 2, track_meter);
    }
    master_meter_.prepare(cfg_.sample_rate, max_block_, 2);
    monitor_tap_.prepare(cfg_.sample_rate, max_block_);
    // Each return's meter (ADR-0244): what it sends on, after its fader,
    // peak only, as a track's.
    dsp::TrackMeter::Options aux_meter;
    aux_meter.loudness = false;
    aux_meter.true_peak = false;
    aux_meters_.reset(new dsp::TrackMeter[max_buses_ + 1]);
    for (uint32_t b = 0; b < max_buses_; ++b) {
        aux_meters_[b].prepare(cfg_.sample_rate, max_block_, 2, aux_meter);
    }
    delay_len_ = pb.max_delay_frames ? pb.max_delay_frames + 1 : 0;
    // One edge per track into the bus, and with buses one per return and
    // per send.
    const uint32_t delayable =
        tracks + (max_buses_ ? max_buses_ + (tracks + max_buses_) * kStripSendSlots : 0);
    delay_lines_ = delay_len_ ? std::min(pb.max_delayed_edges, delayable) : 0;
    // Value-initialised, so every page is touched here, not on the audio
    // thread.
    delay_.reset(new float[static_cast<std::size_t>(delay_lines_) * 2 * delay_len_ + 1]());
    delay_pos_.reset(new uint32_t[delay_lines_ + 1]());
    line_owner_.reset(new uint64_t[delay_lines_ + 1]());
    line_filled_.reset(new uint32_t[delay_lines_ + 1]());
    line_stamp_.reset(new uint64_t[delay_lines_ + 1]());
    cursor_.reset(new uint32_t[tracks + 1]());
    cursor_frame_.reset(new uint64_t[tracks + 1]);
    for (uint32_t t = 0; t <= tracks; ++t) cursor_frame_[t] = ~uint64_t{0};
    track_gain_.reset(new float[2 * static_cast<std::size_t>(tracks) + 2]());
    track_target_.reset(new float[2 * static_cast<std::size_t>(tracks) + 2]());
    track_open_.reset(new float[tracks + 1]());
    track_vca_.reset(new float[tracks + 1]);
    for (std::size_t i = 0; i < static_cast<std::size_t>(tracks) + 1; ++i) track_vca_[i] = 1.0f;
    track_level_.reset(new float[tracks + 1]());
    track_pan_.reset(new float[tracks + 1]());
    track_auto_.reset(new uint8_t[tracks + 1]());
    track_auto_last_.reset(new uint8_t[tracks + 1]());
    track_ramp_.reset(new uint8_t[tracks + 1]());
    snap_row_.reset(new uint8_t[tracks + 1]());
    track_wide_.reset(new uint8_t[tracks + 1]());
    track_filters_.reset(new dsp::TrackFilterBank[tracks + 1]);
    filter_owner_.reset(new uint64_t[tracks + 1]);
    filter_channels_.reset(new uint8_t[tracks + 1]());
    for (std::size_t i = 0; i < static_cast<std::size_t>(tracks) + 1; ++i) {
        track_filters_[i].set_sample_rate(cfg_.sample_rate);
        filter_owner_[i] = kNoFilterOwner;
    }
    track_open_last_.reset(new float[tracks + 1]());
    auto_level_.reset(new float[tracks + 1]());
    auto_pan_.reset(new float[tracks + 1]());
    track_trim_.reset(new float[tracks + 1]);
    for (std::size_t i = 0; i < static_cast<std::size_t>(tracks) + 1; ++i) track_trim_[i] = 1.0f;
    auto_vol_lane_.reset(new uint8_t[tracks + 1]());
    auto_trim_.reset(new uint8_t[tracks + 1]());
    auto_trim_last_.reset(new uint8_t[tracks + 1]());
    auto_trim_db_.reset(new float[tracks + 1]());
    auto_live_.reset(new uint8_t[tracks + 1]());
    auto_live_last_.reset(new uint8_t[tracks + 1]());
    auto_latched_.reset(new uint8_t[tracks + 1]());
    auto_owner_.reset(new uint64_t[tracks + 1]());
    auto_moved_.reset(new uint8_t[2 * static_cast<std::size_t>(tracks) + 2]());
    return_at_.reset(new int64_t[kAutoParams * (static_cast<std::size_t>(tracks) + 1)]);
    for (std::size_t i = 0; i < kAutoParams * (static_cast<std::size_t>(tracks) + 1); ++i) {
        return_at_[i] = kNoReturn;
    }
    return_from_.reset(new float[kAutoParams * (static_cast<std::size_t>(tracks) + 1)]());
    live_value_.reset(new float[kAutoParams * (static_cast<std::size_t>(tracks) + 1)]());
    live_moved_.reset(new float[kAutoParams * (static_cast<std::size_t>(tracks) + 1)]());
    return_at_moved_.reset(new int64_t[kAutoParams * (static_cast<std::size_t>(tracks) + 1)]);
    return_moved_.reset(new float[2 * kAutoParams * (static_cast<std::size_t>(tracks) + 1)]());
    return_to_.reset(new float[kAutoParams * (static_cast<std::size_t>(tracks) + 1)]());
    const uint64_t return_ms = std::clamp(cfg_.touch_return_ms, SessionConfig::kMinTouchReturnMs,
                                          SessionConfig::kMaxTouchReturnMs);
    touch_return_frames_ = static_cast<uint32_t>(
        std::max<uint64_t>(1, static_cast<uint64_t>(cfg_.sample_rate) * return_ms / 1000));
    // The control thread drains every 50 ms at the longest; 512 writes a
    // lane is a third of a second of 32-frame blocks, each wrapping.
    auto_writes_ = std::make_unique<RingBuffer<AutomationWrite>>(
        static_cast<std::size_t>(kAutoParams) * 512 * (static_cast<std::size_t>(tracks) + 1));
    send_states_ = (tracks + max_buses_) * kStripSendSlots;
    sends_.reset(new SendState[send_states_ + 1]);
    aux_.reset(new AuxState[max_buses_ + 1]);
    send_gain_.reset(new float[2 * static_cast<std::size_t>(send_states_) + 2]());
    send_target_.reset(new float[2 * static_cast<std::size_t>(send_states_) + 2]());
    send_stamp_.reset(new uint64_t[send_states_ + 1]());
    send_dest_.reset(new uint32_t[send_states_ + 1]());
    send_lane_.reset(new SendLane[send_states_ + 1]());
    // A mix call visits at most max_block_ / 32 + 2 grid points in a run:
    // that many slots or more keep a run whole. A power of two, for a mask.
    lane_grid_slots_ = 1;
    while (lane_grid_slots_ < max_block_ / static_cast<uint32_t>(kAutoGridFrames) + 3) {
        lane_grid_slots_ *= 2;
    }
    lane_grid_.reset(new LaneGrid[static_cast<std::size_t>(lane_grid_slots_) *
                                  (static_cast<std::size_t>(tracks) + 1)]());
    feeds_node_.reset(new uint8_t[scratch_buffers_ + 1]());
    feeds_track_.reset(new uint8_t[tracks + 1]());
    aux_solo_.reset(new uint8_t[max_buses_ + 1]());
    aux_fader_seen_.reset(new uint64_t[max_buses_ + 1]());
    aux_chain_seen_.reset(new uint64_t[max_buses_ + 1]());
    edge_ramps_.allocate(tracks, max_buses_, cfg_.sample_rate / 1000 * kEdgeRampMs);
    fade_buf_.reset(new float[2 * static_cast<std::size_t>(max_block_)]());
    aux_gain_.reset(new float[2 * static_cast<std::size_t>(max_buses_) + 2]());
    aux_target_.reset(new float[2 * static_cast<std::size_t>(max_buses_) + 2]());
    aux_stamp_.reset(new uint64_t[max_buses_ + 1]());
    aux_open_.reset(new float[max_buses_ + 1]());
    aux_level_.reset(new float[max_buses_ + 1]());
    aux_pan_.reset(new float[max_buses_ + 1]());
    start_graph();

    // Until engine/control publishes one: every track into the bus, no
    // region. Published before any backend can call process().
    PlanSizes sizes;
    sizes.tracks = tracks;
    sizes.nodes = graph_nodes(tracks, 0);
    sizes.edges = graph_edges(tracks, 0);
    PlaybackPlan* empty = create_plan(sizes);
    empty->epoch = plans_->next_epoch();
    empty->chunk_frames = pb.chunk_frames;
    // What engine_document() will have, until its first plan says.
    empty->live_tracks = static_cast<uint32_t>(cfg_.document_tracks());
    // 0.5 ^ e = 10 ^ (law / 20)
    empty->pan_exponent = static_cast<float>(pb.pan_law_db / (20.0 * std::log10(0.5)));
    for (uint32_t t = 0; t < tracks; ++t) {
        empty->tracks[t].engine_track = t;
        empty->tracks[t].channels = cfg_.channels_per_track;
    }
    layout_monitor_graph(*empty);
    plans_->publish(empty);
    reader_->serve(empty, nullptr);
}

Session::~Session() {
    stop();
    reader_->stop();
}

void Session::set_send(uint32_t strip, uint32_t slot, float level, float pan, bool follow_pan,
                       bool mute, bool pre) {
    if (slot >= kStripSendSlots) return;
    const uint64_t k = static_cast<uint64_t>(strip) * kStripSendSlots + slot;
    if (k >= send_states_) return;
    SendState& s = sends_[k];
    s.level.store(level, std::memory_order_relaxed);
    s.pan.store(pan, std::memory_order_relaxed);
    s.follow_pan.store(follow_pan, std::memory_order_relaxed);
    s.mute.store(mute, std::memory_order_relaxed);
    s.pre.store(pre, std::memory_order_relaxed);
}

void Session::set_aux(uint32_t bus, float gain, float pan, bool mute, bool solo) {
    if (bus >= max_buses_) return;
    AuxState& a = aux_[bus];
    a.gain.store(gain, std::memory_order_relaxed);
    a.pan.store(pan, std::memory_order_relaxed);
    a.mute.store(mute, std::memory_order_relaxed);
    a.solo.store(solo, std::memory_order_relaxed);
}

void Session::set_aux_solo(uint32_t bus, bool solo) {
    if (bus < max_buses_) aux_[bus].solo.store(solo, std::memory_order_relaxed);
}

void Session::set_send_level(uint32_t strip, uint32_t slot, float level) {
    if (slot >= kStripSendSlots) return;
    const uint64_t k = static_cast<uint64_t>(strip) * kStripSendSlots + slot;
    if (k < send_states_) sends_[k].level.store(level, std::memory_order_relaxed);
}

void Session::set_aux_gain(uint32_t bus, float gain) {
    if (bus < max_buses_) aux_[bus].gain.store(gain, std::memory_order_relaxed);
}

float Session::send_level(uint32_t strip, uint32_t slot) const {
    if (slot >= kStripSendSlots) return 0.0f;
    const uint64_t k = static_cast<uint64_t>(strip) * kStripSendSlots + slot;
    return k < send_states_ ? sends_[k].level.load(std::memory_order_relaxed) : 0.0f;
}

float Session::aux_gain(uint32_t bus) const {
    return bus < max_buses_ ? aux_[bus].gain.load(std::memory_order_relaxed) : 0.0f;
}

void Session::play() {
    // A take keeps its own state; this only starts a roll.
    if (transport_->state() == TransportState::Stopped) {
        transport_->set_state(TransportState::Rolling);
    }
}

bool Session::set_varispeed(float ratio, std::string* error) {
    if (!(ratio >= kMinVarispeed && ratio <= kMaxVarispeed)) {
        if (error) *error = "varispeed ratio outside 0.5 to 2.0";
        return false;
    }
    varispeed_.store(ratio, std::memory_order_relaxed);
    return true;
}

void Session::stop_playback() {
    if (transport_->state() == TransportState::Rolling) {
        transport_->set_state(TransportState::Stopped);
    }
}

bool Session::set_input_latency(uint32_t frames, std::string* error) {
    if (recording_take_ != 0) {
        if (error) *error = "the round-trip latency cannot change during a take";
        return false;
    }
    if (frames > cfg_.sample_rate) {
        if (error) {
            *error = "a round trip of " + std::to_string(frames) +
                     " frames is over one second, longer than any interface's";
        }
        return false;
    }
    input_latency_.store(frames, std::memory_order_relaxed);
    return true;
}

bool Session::post_locate(uint64_t frame) {
    RtCommand c{};
    c.kind = RtCommand::Kind::Locate;
    c.frame = frame;
    return commands_->write(&c, 1) == 1;
}

bool Session::set_loop(uint64_t from, uint64_t to, std::string* error) {
    LoopHold want;
    if (to > from) {
        const std::string range = "the loop from " + frame_text(from) + " to " + frame_text(to);
        const auto refuse = [&](const std::string& why) {
            if (error) *error = why;
            return false;
        };
        if (to - from < max_block_) {
            return refuse(range + " is shorter than one block (" + std::to_string(max_block_) +
                          " frames)");
        }
        if (to > static_cast<uint64_t>(INT64_MAX)) return refuse(range + " is past the timeline");
        want = {static_cast<int64_t>(from), static_cast<int64_t>(to)};
    }
    if (want == loop_wanted_) return true;
    loop_wanted_ = want;
    hold_playback_loop();
    return true;
}

// A plain or punched take records through B, and a held B would stop
// the reader there; stop() and punch_out() hold the range again.
void Session::hold_playback_loop() {
    if (recording_take_ != 0) return;
    const bool change = loop_pending();
    loop_gen_ = reader_->hold_loop(loop_wanted_, change ? loop_sent_ : LoopHold{},
                                   change ? loops_sent_ + 1 : 0);
}

void Session::pump_loop() {
    // The playing plan's windows are what the wrap plays; a pending edit
    // that does not fit beside them must not hold the loop (ADR-0271).
    if (!loop_pending() || recording_take_ != 0 || reader_->playing_resident() < loop_gen_) return;
    RtCommand c{};
    c.kind = RtCommand::Kind::Loop;
    c.frame = static_cast<uint64_t>(loop_wanted_.from);
    c.to = static_cast<uint64_t>(loop_wanted_.to);
    if (commands_->write(&c, 1) != 1) return;
    loop_sent_ = loop_wanted_;
    ++loops_sent_;
}

bool Session::post_plugin_param(uint64_t epoch, uint32_t store, uint32_t instance, uint32_t param,
                                float value) {
    // A NaN would reach the store, every later submit and the host's
    // table; the plan never names kNoParamStore.
    if (epoch == 0 || store >= max_param_stores_ || !std::isfinite(value)) return false;
    RtCommand c{};
    c.kind = RtCommand::Kind::PluginParam;
    c.epoch = epoch;
    c.store = store;
    c.instance = instance;
    c.param = param;
    c.value = value;
    return param_commands_->write(&c, 1) == 1;
}

bool Session::create_dirs() {
    if (!make_dir(*folder_)) return false;
    return make_dir(audio_dir(*folder_));
}

std::string Session::folder_change_refusal() const {
    if (recording_take_ != 0) return "take " + std::to_string(recording_take_) + " is open";
    if (!closing_.empty()) return "take " + std::to_string(closing_.begin()->first) + " is closing";
    // A slot is released only once the disk thread has closed its file.
    for (const auto& t : tracks_) {
        for (int s = 0; s < Track::kWriterSlots; ++s) {
            if (const int take = t->slot_take(s)) {
                return "take " + std::to_string(take) + " is closing";
            }
        }
    }
    return {};
}

int Session::closing_take() const {
    for (const auto& [take, c] : closing_) {
        if (take != recording_take_) return take;
    }
    // Collected, but a slot is released only once its file is closed.
    for (const auto& t : tracks_) {
        for (int s = 0; s < Track::kWriterSlots; ++s) {
            const int take = t->slot_take(s);
            if (take != 0 && take != recording_take_) return take;
        }
    }
    return 0;
}

bool Session::set_folder(std::string path, std::string& why) {
    why = folder_change_refusal();
    if (!why.empty()) return false;
    folder_ = std::make_shared<const std::string>(std::move(path));
    return true;
}

int Session::next_free_take() const {
    // Every track shares the take number, so any file of ours counts, on any
    // track, armed now, open now, or neither.
    int highest = 0;
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::directory_iterator it(audio_dir(*folder_), ec);
    if (ec) return 1;
    for (const fs::directory_iterator end; it != end; it.increment(ec)) {
        if (ec) break;
        const int n = take_of(it->path().filename().string());
        if (n > highest) highest = n;
    }
    return highest + 1;
}

bool Session::start_recording(int take_number, std::string* error) {
    return begin_take(take_number, nullptr, nullptr, error);
}

bool Session::start_punch(int take_number, const PunchRange& range, std::string* error) {
    const auto refuse = [error](const std::string& why) {
        std::fprintf(stderr, "sonora: not recording, %s\n", why.c_str());
        if (error) *error = why;
        return false;
    };
    const auto frame = [](uint64_t f) {
        return f == PunchRange::kOpenEnd ? std::string("the end") : frame_text(f);
    };
    if (range.capture_from >= range.capture_to) {
        return refuse("the punch captures nothing: from " + frame(range.capture_from) + " to " +
                      frame(range.capture_to));
    }
    // Auto monitoring hears the input only where it is recorded: what the
    // performer hears while punching is what plays back afterwards.
    if (range.monitor_in >= range.monitor_out || range.monitor_in < range.capture_from ||
        range.monitor_out > range.capture_to) {
        return refuse("the punch's monitored range [" + frame(range.monitor_in) + ", " +
                      frame(range.monitor_out) + ") is not inside what it captures [" +
                      frame(range.capture_from) + ", " + frame(range.capture_to) + ")");
    }
    // The playhead only moves forward while rolling, so a range already
    // behind it stays behind it. Past the punch-out but inside its handle,
    // the take would hold handle only and be placed nowhere: a take shown
    // as recording, then lost.
    const uint64_t playhead = transport_->playhead();
    if (range.monitor_out <= playhead) {
        return refuse("the punch range ends at " + frame(range.monitor_out) +
                      ", before the playhead at " + frame(playhead));
    }
    return begin_take(take_number, &range, nullptr, error);
}

bool Session::start_loop(int take_number, const LoopRange& loop, std::string* error) {
    const auto refuse = [error](const std::string& why) {
        std::fprintf(stderr, "sonora: not recording, %s\n", why.c_str());
        if (error) *error = why;
        return false;
    };
    // A loop take is a span of its own, from its pre-roll: started over a
    // take, the locate below would be dropped and its passes misplaced.
    if (transport_->state() == TransportState::Recording) {
        return refuse("a loop take cannot start during another take; stop first");
    }
    const std::string range = "the loop from " + frame_text(loop.from) + " to " + frame_text(loop.to);
    if (loop.to <= loop.from) return refuse(range + " is empty");
    if (loop.start > loop.from) {
        return refuse(range + " begins before its pre-roll, which starts at " +
                      frame_text(loop.start));
    }
    // ADR-0016 C4: a pass shorter than a block would put two wraps in one
    // callback, and one shorter than its handle has none to crossfade on.
    const uint64_t length = loop.to - loop.from;
    const uint64_t block = cfg_.playback.max_block_frames;
    if (length < block) {
        return refuse(range + " is " + std::to_string(length) + " frames, shorter than one block (" +
                      std::to_string(block) + " frames)");
    }
    if (length < loop.handle) {
        return refuse(range + " is " + std::to_string(length) + " frames, shorter than its handle (" +
                      std::to_string(loop.handle) + " frames)");
    }
    return begin_take(take_number, nullptr, &loop, error);
}

bool Session::begin_take(int take_number, const PunchRange* range, const LoopRange* loop,
                         std::string* error) {
    // Provisional: the disk thread writes the frame the audio thread
    // recorded first, from the take's open boundary record.
    const uint64_t origin = transport_->playhead();
    // Pro Tools counts off only a take started from stop.
    const bool count_off = click_->count_off() && transport_->state() == TransportState::Stopped;
    // The performer plays to the mix, which reaches the outputs the plan's
    // compensation after the playhead passed it (ADR-0305), so a take is
    // placed that much earlier as well as by L (ADR-0019, update
    // 2026-12-03). Latched once, here, on the control thread that publishes
    // and reclaims the plans, and handed to the audio thread through
    // take_latency_total_, stored before the transport's Recording store
    // releases it: the capture, the files' Description, the wrap sidecar and
    // ClosedTake::latency then carry one figure. Read on each side from its
    // own plan, a plan published in between would split them.
    const PlaybackPlan* playing = plans_->current();
    const uint32_t pdc = playing != nullptr ? playing->compensation_frames : 0;
    const auto heard = [pdc](uint32_t l) {
        return l > UINT32_MAX - pdc ? UINT32_MAX : l + pdc;
    };
    LoopRange heard_loop{};
    if (loop != nullptr) {
        heard_loop = *loop;
        heard_loop.latency = heard(loop->latency);
        loop = &heard_loop;
    }
    const uint32_t take_latency = loop != nullptr ? loop->latency : heard(input_latency());

    if (take_number < 1 || take_number > kMaxTake) {
        const std::string why =
            "take " + std::to_string(take_number) + " is past the last take a"
            " session holds (" + std::to_string(kMaxTake) +
            "); start a new session";
        std::fprintf(stderr, "sonora: not recording, %s\n", why.c_str());
        if (error) *error = why;
        return false;
    }

    // A free slot per armed track. A running take holds one; the other is
    // free unless the take before that is still being closed, which the
    // disk thread finishes within a pass or two.
    const auto free_slot = [](const Track& t) {
        if (t.slot_take(t.current_slot()) == 0) return t.current_slot();
        for (int s = 0; s < Track::kWriterSlots; ++s) {
            if (t.slot_take(s) == 0) return s;
        }
        return -1;
    };
    std::vector<std::pair<Track*, int>> opened;
    // Removing is safe: the writer creates exclusively, so every file in
    // `opened` was made by this call and holds nothing yet, and no slot of
    // theirs has been published to the disk thread.
    const auto undo_open = [](const std::vector<std::pair<Track*, int>>& files) {
        for (const auto& o : files) {
            WavWriter& w = o.first->writer(o.second);
            const std::string path = w.path();
            w.close();
            std::remove(path.c_str());
            WrapSidecar& side = o.first->sidecar(o.second);
            if (side.is_open()) {
                const std::string wraps = side.path();
                side.close();
                std::remove(wraps.c_str());
            }
        }
    };
    bool sat_out = false;
    for (auto& t : tracks_) {
        if (!t->rec_armed()) continue;
        // TrackPunch (ADR-0043): a track that sits punches out opens no file
        // for one.
        if (range != nullptr && !t->punch_enabled()) {
            sat_out = true;
            continue;
        }
        int slot = free_slot(*t);
        for (int i = 0; slot < 0 && i < 1000; ++i) {
            if (!disk_->running()) disk_->drain_once();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            slot = free_slot(*t);
        }
        const std::string file =
            audio_dir(*folder_) + "/" + take_file_name(t->name(), take_number);
        std::string failed = file;
        int err = 0;
        if (slot < 0) {
            err = EBUSY;
        } else {
            WavWriter& w = t->writer(slot);
            w.set_description(
                take_description(take_number, t->document_id(), session_name_, range, loop,
                                 session_id_,
                                 take_latency));
            if (!w.open(file, cfg_.sample_rate, t->channels(), cfg_.format, origin)) {
                err = errno;
            } else if (loop != nullptr &&
                       !t->sidecar(slot).open(WrapSidecar::path_for(file), loop->from, loop->to,
                                              loop->latency)) {
                // Recovery would have to place this take's passes by loop
                // length alone; a take that cannot keep its wraps is refused
                // like one that cannot keep its audio.
                err = errno;
                failed = WrapSidecar::path_for(file);
                w.close();
                std::remove(file.c_str());
            }
        }
        if (err != 0) {
            // A take missing a track is not the take that was armed, and the
            // operator would find out at playback. Undo and say so instead.
            undo_open(opened);
            const std::string why =
                failed + ": " +
                (err == EEXIST  ? "a take with this name is already on disk"
                 : err == EBUSY ? "the take before it is still being closed"
                                : std::strerror(err));
            std::fprintf(stderr, "sonora: not recording, %s\n", why.c_str());
            if (error) *error = why;
            return false;
        }
        opened.emplace_back(t.get(), slot);
    }

    if (opened.empty()) {
        if (error) {
            *error = sat_out
                         ? "no armed track records in a punch (TrackPunch is off on each)"
                         : "no track is armed";
        }
        return false;
    }
    const auto refuse_after_open = [&](const std::string& why) {
        undo_open(opened);
        std::fprintf(stderr, "sonora: not recording, %s\n", why.c_str());
        if (error) *error = why;
        return false;
    };
    // Ahead of the take, so the audio thread has the range by the block it
    // first sees the take in: the ring's release is ordered before the
    // transport's store below. Never waits; a full ring is refused.
    if (range != nullptr || loop != nullptr) {
        PunchRecord r = kWholeTake;
        r.take = static_cast<uint32_t>(take_number);
        if (range != nullptr) {
            r.crossfade = range->crossfade;
            r.shape = range->shape;
            r.capture_from = range->capture_from;
            r.capture_to = range->capture_to;
            r.monitor_in = range->monitor_in;
            r.monitor_out = range->monitor_out;
        } else {
            r.loop_from = loop->from;
            r.loop_to = loop->to;
            r.latency = loop->latency;
        }
        if (punches_->write(&r, 1) != 1) {
            return refuse_after_open("the audio thread has not taken the last punches yet");
        }
    }
    if (loop != nullptr) {
        // Stopped first, so no block rolls on between the locate and the
        // take: the take's first block applies the locate before it takes
        // its origin, and pass 1 is whole however short the pre-roll. A
        // callback that loaded Rolling before the store would still drain
        // the locate and roll a block on from it, so it is waited out
        // before the locate is posted (PR #117 review, N2).
        if (transport_->state() == TransportState::Rolling) {
            transport_->set_state(TransportState::Stopped);
            if (!wait_for_callback()) {
                return refuse_after_open("the audio callback did not return within 1 s");
            }
        }
        if (!post_locate(loop->start)) {
            return refuse_after_open("the audio thread has not taken the last locates yet");
        }
    }
    // The tempo is the record point's, not the held playhead's.
    const uint64_t record_point = range != nullptr  ? range->monitor_in
                                  : loop != nullptr ? loop->from
                                                    : Click::kAtPlayhead;
    if (count_off && !click_->post_count_off(transport_->next_start(), record_point)) {
        return refuse_after_open("the audio thread has not taken the last count-off yet");
    }
    // Only now may the disk thread see these writers; until here the
    // rollback above could close them under it. See Track::slot_take().
    // next_start() is the start the set_recording() at the end of this
    // function gives the take; it holds only because nothing between here
    // and there calls set_recording(). One that did would label these slots
    // with a start the take never gets.
    for (const auto& o : opened) {
        o.first->set_current_slot(o.second);
        o.first->set_slot_take(o.second, take_number, transport_->next_start());
    }
    // Ordered before the audio thread sees the take by the transport store
    // below.
    for (auto& t : tracks_) t->set_in_punch_take(false);
    for (const auto& o : opened) o.first->set_in_punch_take(true);
    // A take started over another ends it here.
    keep_origin(transport_->playhead());
    Closing& c = closing_[take_number];
    c.expected = opened.size();
    c.take.take = take_number;
    c.take.files.clear();
    c.take.punched = range != nullptr;
    c.take.punch = range != nullptr ? *range : PunchRange{};
    c.take.looped = loop != nullptr;
    c.take.loop = loop != nullptr ? *loop : LoopRange{};
    c.take.loop_wraps = 0;
    c.take.origin = kNoOrigin;
    c.take.end = kNoOrigin;
    c.take.latency = take_latency;
    recording_take_ = take_number;
    loop_running_ = loop != nullptr;
    if (loop != nullptr) {
        reader_->hold_loop({static_cast<int64_t>(loop->from), static_cast<int64_t>(loop->to)});
    } else {
        reader_->release_loop();
    }
    newest_take_ = take_number;
    // Ordered before the audio thread can see the take by the store below,
    // so the take's first block finds no origin and sets it.
    take_origin_.store(kNoOrigin, std::memory_order_relaxed);
    take_latency_total_.store(take_latency, std::memory_order_relaxed);
    punch_passed_.store(0, std::memory_order_relaxed);
    loop_wraps_.store(0, std::memory_order_relaxed);
    // A roll's end, left from a range played before this take, would stop
    // the transport when the take punches out.
    roll_end_.store(range != nullptr ? range->roll_end : kNoRollEnd, std::memory_order_relaxed);
    transport_->set_recording(static_cast<uint32_t>(take_number),
                              range != nullptr || loop != nullptr);
    return true;
}

bool Session::punch_out() {
    if (transport_->state() != TransportState::Recording) return false;
    const uint64_t end = transport_->playhead();
    transport_->set_state(TransportState::Rolling);
    keep_origin(end);
    recording_take_ = 0;
    // Rolling on, the playback loop wraps again.
    hold_playback_loop();
    return true;
}

bool Session::follow_punch_out() {
    if (recording_take_ == 0 || transport_->state() != TransportState::Recording) return false;
    if (punch_passed_.load(std::memory_order_acquire) != static_cast<uint32_t>(recording_take_)) {
        return false;
    }
    return punch_out();
}

void Session::keep_origin(uint64_t end) {
    if (recording_take_ == 0) return;
    const auto it = closing_.find(recording_take_);
    if (it == closing_.end()) return;
    it->second.take.origin = take_origin();
    it->second.take.end = end;
    if (it->second.take.looped) {
        it->second.take.loop_wraps = loop_wraps_.load(std::memory_order_acquire);
    }
}

void Session::collect_closed() {
    if (!disk_->running()) disk_->drain_once();
    for (DiskThread::ClosedFile& f : disk_->take_closed()) {
        if (!f.failure.empty()) failed_files_.push_back({f.take, f.path + ": " + f.failure});
        const auto it = closing_.find(f.take);
        if (it != closing_.end()) it->second.take.files.push_back(std::move(f));
    }
}

std::vector<Session::ClosedTake> Session::closed_takes() {
    collect_closed();
    std::vector<ClosedTake> out;
    for (auto it = closing_.begin(); it != closing_.end();) {
        if (it->first != recording_take_ && it->second.take.files.size() >= it->second.expected) {
            out.push_back(std::move(it->second.take));
            it = closing_.erase(it);
        } else {
            ++it;
        }
    }
    return out;
}

bool Session::wait_for_callback() const {
    // The other half of process()'s entry store: either that callback loads
    // Stopped, or this load sees it in flight.
    const uint64_t seq = callback_seq_.load(std::memory_order_seq_cst);
    if ((seq & 1) == 0) return true;
    // A callback lasts a period; a second is a backend that has hung. What
    // it writes after this is dropped and counted: stop() closes its take's
    // files below, and the next start_recording() opens the next take's,
    // whose open record only a later callback pushes, so no slot claims
    // those samples (test_callback_stalled_past_the_bound).
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    while (callback_seq_.load(std::memory_order_acquire) == seq) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::microseconds(50));
    }
    return true;
}

namespace {

// Past the 4 GB limit every armed track fails together; one line with a
// count says that better than eighteen.
std::string describe_failures(const std::string& first, int more) {
    if (more == 0) return first;
    return first + " (and " + std::to_string(more) + " more track" +
           (more == 1 ? "" : "s") + ")";
}

}  // namespace

std::string Session::take_failure() const {
    std::string first;
    int more = 0;
    const auto add = [&first, &more](const std::string& said) {
        if (first.empty()) {
            first = said;
        } else {
            ++more;
        }
    };
    if (newest_take_ == 0) return first;
    for (const FailedFile& f : failed_files_) {
        if (f.take == newest_take_) add(f.what);
    }
    for (const auto& t : tracks_) {
        for (int slot = 0; slot < Track::kWriterSlots; ++slot) {
            // The disk thread owns the writer while the slot holds a take.
            // failed() is an acquire load, so failure() is settled once it
            // is true; path() was set by this thread when it opened the file.
            if (t->slot_take(slot) != newest_take_) continue;
            WavWriter& w = t->writer(slot);
            if (!w.failed()) continue;
            const std::string said = w.path() + ": " + w.failure();
            // Closed and collected, but its slot not yet given back.
            const bool collected =
                std::any_of(failed_files_.begin(), failed_files_.end(),
                            [&said](const FailedFile& f) { return f.what == said; });
            if (!collected) add(said);
        }
    }
    return first.empty() ? first : describe_failures(first, more);
}

bool Session::stop(std::string* error) {
    const uint64_t end = transport_->playhead();
    transport_->set_state(TransportState::Stopped);
    if (!wait_for_callback()) {
        std::fprintf(stderr,
                     "sonora: the audio callback did not return within 1 s of the"
                     " stop; what it still records is dropped\n");
    }
    // Joins the disk thread and drains what is left, close records
    // included. After this line nothing else uses the writers.
    disk_->stop();
    // Files no close record reached: no callback ran after the store above.
    disk_->close_all();
    collect_closed();
    keep_origin(end);
    recording_take_ = 0;
    hold_playback_loop();

    // Every file is closed and collected, so only failed_files_ speaks.
    const std::string why = take_failure();
    failed_files_.clear();
    newest_take_ = 0;
    if (why.empty()) return true;
    std::fprintf(stderr, "sonora: take failed, %s\n", why.c_str());
    if (error) *error = why;
    return false;
}

namespace {

// Mono: ((1 -+ pan) / 2) ^ exponent, which is the plan's pan law at centre
// and 1 / 0 at the extremes. Stereo: balance, unity at centre, because each
// side already carries its own channel.
void pan_gains(float pan, bool stereo, float exponent, float& l, float& r) noexcept SONORA_RT {
    if (pan < -1.0f) pan = -1.0f;
    if (pan > 1.0f) pan = 1.0f;
    if (stereo) {
        l = pan > 0.0f ? 1.0f - pan : 1.0f;
        r = pan < 0.0f ? 1.0f + pan : 1.0f;
        return;
    }
    l = std::pow((1.0f - pan) * 0.5f, exponent);
    r = std::pow((1.0f + pan) * 0.5f, exponent);
}

// Region gain times its fades at timeline frame t. Frame i of an L-frame
// fade in is at i / L, of a fade out at 1 - i / L, so the two sides of a
// crossfade sum to one (linear, s-curve) or in power (equal power).
float segment_gain(const PlanSegment& s, int64_t t) noexcept SONORA_RT {
    float g = s.gain;
    if (t < s.fade_in_end) {
        const float x = static_cast<float>(t - s.start) / static_cast<float>(s.fade_in_end - s.start);
        g *= fade_in_gain(s.fade_in_shape, x);
    }
    if (t >= s.fade_out_start) {
        const float x = static_cast<float>(t - s.fade_out_start) /
                        static_cast<float>(s.end - s.fade_out_start);
        g *= fade_in_gain(s.fade_out_shape, 1.0f - x);
    }
    return g;
}

// Where a ramp of `len` frames centred on `at` stands at frame f: 0 before
// it, 1 after. Frame i of the ramp is at i / len, as a fade's is.
float monitor_ramp(uint64_t f, uint64_t at, uint32_t len) noexcept SONORA_RT {
    if (at == PunchRange::kOpenEnd) return 0.0f;
    const int64_t start = static_cast<int64_t>(at) - static_cast<int64_t>(len / 2);
    const auto x = static_cast<int64_t>(f);
    if (x < start) return 0.0f;
    if (x >= start + static_cast<int64_t>(len)) return 1.0f;
    return static_cast<float>(x - start) / static_cast<float>(len);
}

// Auto monitoring under a punch at frame f: 0 playback, 1 input, ramping
// up around A and back down around B.
float punch_position(uint64_t f, uint64_t a, uint64_t b, uint32_t len) noexcept SONORA_RT {
    const float rise = monitor_ramp(f, a, len);
    const float fall = 1.0f - monitor_ramp(f, b, len);
    return rise < fall ? rise : fall;
}

// Whether that ramp changes anywhere in [from, from + n).
bool monitor_ramp_touches(uint64_t at, uint32_t len, uint64_t from,
                          uint32_t n) noexcept SONORA_RT {
    if (at == PunchRange::kOpenEnd) return false;
    const int64_t start = static_cast<int64_t>(at) - static_cast<int64_t>(len / 2);
    const auto first = static_cast<int64_t>(from);
    const int64_t last = first + static_cast<int64_t>(n) - 1;
    return start <= last && start + static_cast<int64_t>(len) >= first;
}

// Adds `run` frames of `data`, which play at timeline frame t, to `d` under
// the segment's clip gain line (and its fades when `faded`). The line is
// linear between points, so each stretch inside one pair of points is a
// straight ramp: one search per stretch, not per frame.
void add_with_gain_line(const PlanAutoPoint* p, uint32_t n, const PlanSegment& s, int64_t t,
                        int64_t run, bool faded, const float* data, float* d) noexcept SONORA_RT {
    int64_t i = 0;
    while (i < run) {
        const int64_t src = s.source_offset + (t + i - s.start);
        int64_t len = run - i;
        float g0 = p[n - 1].value;
        float slope = 0.0f;
        if (src < p[0].at) {
            g0 = p[0].value;
            if (p[0].at - src < len) len = p[0].at - src;
        } else if (src < p[n - 1].at) {
            // p[lo].at <= src < p[lo + 1].at: a step's second point wins.
            uint32_t lo = 0;
            uint32_t hi = n - 1;
            while (hi - lo > 1) {
                const uint32_t mid = lo + (hi - lo) / 2;
                if (p[mid].at <= src) {
                    lo = mid;
                } else {
                    hi = mid;
                }
            }
            slope = (p[hi].value - p[lo].value) / static_cast<float>(p[hi].at - p[lo].at);
            g0 = p[lo].value + slope * static_cast<float>(src - p[lo].at);
            if (p[hi].at - src < len) len = p[hi].at - src;
        }
        for (int64_t j = 0; j < len; ++j) {
            const float g = g0 + slope * static_cast<float>(j);
            d[i + j] += data[i + j] * g * (faded ? segment_gain(s, t + i + j) : s.gain);
        }
        i += len;
    }
}

}  // namespace

void Session::process(const backend::AudioBlock& raw) noexcept SONORA_RT {
    // Per thread, and a backend may call from a new thread after a
    // reactivation, so it is checked every block.
    const FlushDenormals flush_denormals;
    // Odd from here. Before the transport is read, and seq_cst: with stop()'s
    // seq_cst store of Stopped and its seq_cst load of this count, either
    // this callback loads Stopped or stop() sees it in flight
    // (Transport::load_word). Weakened, both could miss.
    callback_seq_.fetch_add(1, std::memory_order_seq_cst);
    // ADR-0009 §4.1: the block count, then the plan, before anything reads
    // either. A new plan is told by its epoch, never its address.
    const PlaybackPlan* plan = plans_->acquire();
    // Every reader below sees the inputs aligned across devices.
    const backend::AudioBlock block = device_pad_->inputs(raw, plan->devices);
    step_meter_reset();
    monitor_tap_.begin_block();
    if (plan->epoch != seen_epoch_) {
        seen_epoch_ = plan->epoch;
        reseek_ = true;
        plan_valid_ = plan_in_bounds(*plan);
        adopt_param_order(*plan);
        adopt_graph_plan(*plan);
        adopt_track_widths(*plan);
        follow_track_owners(*plan);
        if (plan_valid_) {
            edge_ramps_.adopt(*plan, delay_lines_);
        } else {
            edge_ramps_.clear();
        }
        snap_mix_ = false;
        for (std::size_t e = 0; e < tracks_.size(); ++e) {
            const bool named = e < plan->track_mix_count && plan->track_mix[e].track != 0;
            // A plan with no owners says nothing of who stayed: every row
            // of one that carries a mix starts at its target, as before
            // owners existed.
            snap_row_[e] = plan->mix_serial != 0 && (snap_row_[e] != 0 || !named) ? 1 : 0;
            snap_mix_ = snap_mix_ || snap_row_[e] != 0;
        }
        auto_new_plan_ = true;
        // The monitor ramps too: what an engine track was sending belonged
        // to the track that was on it.
        for (std::size_t e = 0; snap_mix_ && e < tracks_.size(); ++e) {
            if (snap_row_[e] != 0) monitor_stamp_[e] = 0;
        }
    }
    ++callbacks_;
    // The disk misses of this block are the ones after this (ADR-0306).
    block_misses_ = misses_.load(std::memory_order_relaxed);

    const uint32_t nframes = block.nframes;
    const Transport::Word word = transport_->load_word();
    if (word_hook_ != nullptr) word_hook_(word_hook_context_);
    // ADR-0020 §3: a count-off holds its take, rolling and recording nothing.
    const bool counting = click_->begin_block(word, plan_valid_);
    const bool recording = !counting && word.state == TransportState::Recording;
    const bool rolling = !counting && word.state != TransportState::Stopped;
    // A take is one contiguous span of the timeline. engine/control sends no
    // locate during one, but one it posted just before the take began can
    // still be queued. Once the take has its first frame such a locate is
    // acknowledged, so nothing waits on it, and dropped.
    if (!recording) origin_take_ = kNoWindow;
    // A take numbered as the last one this callback saw, with no Stopped
    // block between them (stop(), a folder switch, the next take: ADR-0018
    // §1), would pass for that take still running and open nothing. stop()
    // closed that take's files, so its windows are dropped here without a
    // Close.
    if (recording && word.start != recording_start_) {
        recording_start_ = word.start;
        if (origin_take_ == word.take) origin_take_ = kNoWindow;
        for (std::size_t i = 0; i < tracks_.size(); ++i) {
            if (window_take_[i] == word.take) window_take_[i] = kNoWindow;
        }
    }
    const bool take_started = recording && origin_take_ == word.take;

    RtCommand cmd{};
    while (commands_->read(&cmd, 1) == 1) {
        // In order with the locates: one posted after a range lands under it.
        if (cmd.kind == RtCommand::Kind::Loop) {
            play_loop_from_ = cmd.frame;
            play_loop_to_ = cmd.to;
            transport_->note_loop();
            continue;
        }
        if (cmd.kind != RtCommand::Kind::Locate) continue;
        if (take_started) {
            locates_dropped_.fetch_add(1, std::memory_order_relaxed);
        } else {
            transport_->set_playhead(cmd.frame);
            reseek_ = true;
        }
        transport_->note_locate();
    }
    // The running take's range is never overwritten, and a drain takes no
    // more than the ring holds, so this callback's records each find a slot
    // other than it, however many takes the control thread started since
    // the word was loaded (PR #81 review, N1, N2).
    const bool punched = recording && word.punched;
    const uint32_t keep = punched ? newest_punch(word.take) : punch_slots_;
    PunchRecord punch{};
    for (uint32_t k = 0; k < punch_slots_ && punches_->read(&punch, 1) == 1; ++k) {
        if (punch_next_ == keep) punch_next_ = punch_next_ + 1 == punch_slots_ ? 0 : punch_next_ + 1;
        punch_table_[punch_next_] = punch;
        punch_stored_[punch_next_] = ++punch_count_;
        punch_next_ = punch_next_ + 1 == punch_slots_ ? 0 : punch_next_ + 1;
    }
    punch_ = &kWholeTake;
    if (punched) {
        const uint32_t slot = newest_punch(word.take);
        if (slot < punch_slots_) {
            punch_ = &punch_table_[slot];
        } else {
            punch_ = &kNoCapture;
            if (!take_started) punches_lost_.fetch_add(1, std::memory_order_relaxed);
        }
    }

    // After the take's state is loaded and the locates applied, and before
    // the capture: a runner that stalls here is the callback descheduled
    // across stop() and the next take (test_take_boundaries).
    // insert_chain_runner.h: once per callback, whole callback, or not at
    // all. A zero-frame callback mixes nothing, so it would reach begin()
    // and never end(); it is not a chain block, bypassed or otherwise.
    // The period's start as the backend's server stamped it: the callback
    // reads no clock (contracts/backend, callback_ns). A period it could not
    // stamp carries the last stamp forward by the last period.
    uint64_t callback_ns = block.callback_ns;
    if (callback_ns == 0 && last_callback_ns_ != 0 && cfg_.sample_rate != 0) {
        callback_ns = last_callback_ns_ +
                      static_cast<uint64_t>(last_nframes_) * 1'000'000'000ull / cfg_.sample_rate;
    }
    last_callback_ns_ = callback_ns;
    last_nframes_ = nframes;
    runner_ = nullptr;
    skip_runner_ = nullptr;
    if (plan_valid_ && plan->last_insert_node != kNoNode && nframes > 0) {
        ChainRunner* const r = chains_.load(std::memory_order_acquire);
        skip_runner_ = r;
        // A runner with a fixed block runs only callbacks of that size
        // (contracts/plugin: every block is block_frames); in any other
        // period its bound chains play silence, counted, until
        // engine/control has rebuilt the client for the new period.
        const uint32_t fixed = r != nullptr ? r->block_frames() : 0;
        if (r != nullptr && nframes <= max_block_ && (fixed == 0 || nframes == fixed)) {
            runner_ = r;
            runner_->begin(callback_ns);
        } else if (r != nullptr) {
            chain_bypassed_.fetch_add(1, std::memory_order_relaxed);
        }
    }
    // Every parameter change posted before this callback, at most the
    // ring's capacity: what a producer adds meanwhile waits for the next.
    // Drained only in a callback whose chains run (RT re-audit of #60's
    // merge): a zero-frame callback, one of another size or a plan with no
    // chain leaves them queued for the next that runs, where nothing would
    // re-seed a change dropped here. Behind the changes held for a plan not
    // yet adopted, which were posted first. Sorted by node; what was posted
    // for an earlier plan, or that no node of this plan runs, is dropped,
    // counted, never handed to a node of another plan.
    params_count_ = params_held_;
    if (runner_ != nullptr) {
        params_count_ += static_cast<uint32_t>(param_commands_->read(
            params_.get() + params_held_, param_commands_->capacity() - params_held_));
    }
    gather_params();

    // Meter every input, armed or not, so the UI shows signal before anyone
    // hits record.
    const std::size_t metered = std::min<std::size_t>(tracks_.size(), live_tracks());
    for (std::size_t i = 0; i < metered; ++i) {
        const uint32_t c = mix_view(*plan, i).input;
        const float* in = c < block.input_count ? block.inputs[c] : nullptr;
        if (!in) continue;
        float peak = 0.0f;
        for (uint32_t f = 0; f < nframes; ++f) {
            const float a = in[f] < 0.0f ? -in[f] : in[f];
            if (a > peak) peak = a;
        }
        tracks_[i]->report_peak(peak);
    }

    // Settled for the block once the locates are applied.
    const uint64_t playhead = transport_->playhead();
    const bool first = recording && !take_started;
    if (first) {
        // Fixed for the take: L plus the plan's compensation, as
        // begin_take() latched them (ADR-0019, update 2026-12-03).
        take_latency_ = punch_->loop_to > punch_->loop_from
                            ? 0
                            : take_latency_total_.load(std::memory_order_relaxed);
    }
    // The input that lines up with timeline frame t arrives at playhead
    // t + L, so the take's timeline range is captured that much later.
    capture_from_ = punch_->capture_from > PunchRange::kOpenEnd - take_latency_
                        ? PunchRange::kOpenEnd
                        : punch_->capture_from + take_latency_;
    capture_to_ = punch_->capture_to > PunchRange::kOpenEnd - take_latency_
                      ? PunchRange::kOpenEnd
                      : punch_->capture_to + take_latency_;
    if (first) {
        origin_take_ = word.take;
        // Its first sample, in timeline frames: the range's start, or this
        // block's if that has passed (capture()). kNoCapture's open end is
        // kNoOrigin, and stays it.
        const uint64_t origin = capture_from_ == PunchRange::kOpenEnd ? kNoOrigin
                                : capture_from_ > playhead ? capture_from_ - take_latency_
                                                           : playhead - take_latency_;
        take_origin_.store(origin, std::memory_order_release);
        loop_wrap_count_ = 0;
    }
    // A loop take's playhead wraps from B to A inside the block (ADR-0016
    // §2), and so does a roll's under the playback loop, marking no wrap.
    // start_loop() and set_loop() hold B - A to at least max_block_ frames,
    // so a callback within that bound wraps at most once; a longer one is
    // followed all the same. Any other take is one contiguous span.
    loop_from_ = 0;
    loop_to_ = 0;
    block_wraps_ = 0;
    if (!recording && rolling && play_loop_to_ > play_loop_from_ && playhead < play_loop_to_) {
        loop_from_ = play_loop_from_;
        loop_to_ = play_loop_to_;
    }
    if (recording && punch_->loop_to > punch_->loop_from && playhead < punch_->loop_to) {
        loop_from_ = punch_->loop_from;
        loop_to_ = punch_->loop_to;
        const uint64_t to_end = loop_to_ - playhead;
        if (to_end <= nframes) {
            block_wrap_offset_ = static_cast<uint32_t>(to_end);
            block_wraps_ = 1 + static_cast<uint32_t>((nframes - to_end) / (loop_to_ - loop_from_));
        }
    }
    // Post-roll (set_roll_end()): decided before the mix, so this block
    // renders as the roll it loaded, cut at the end. Under a playback loop
    // it applies only while the end comes no later than the wrap point: a
    // loop set further on must not stop a roll from ever ending, and an end
    // past B is never reached once the roll wraps (ADR-0016).
    play_until_ = nframes;
    bool roll_stops = false;
    if (word.state == TransportState::Rolling) {
        uint64_t end = roll_end_.load(std::memory_order_acquire);
        if (end != kNoRollEnd && end <= playhead + nframes && (loop_to_ == 0 || end <= loop_to_) &&
            transport_->stop_roll()) {
            play_until_ = end > playhead ? static_cast<uint32_t>(end - playhead) : 0;
            roll_stops = true;
            roll_end_.compare_exchange_strong(end, kNoRollEnd, std::memory_order_acq_rel);
        }
    }
    take_punched_ = punched;
    // Off-speed only for a plain roll: a loop, a take or a post-roll counts
    // timeline frames one for one (ADR-0033 §3).
    const float ratio = varispeed_.load(std::memory_order_relaxed);
    vs_on_ = rolling && !recording && !roll_stops && loop_to_ == 0 && ratio != 1.0f;
    vs_ratio_ = ratio;
    capture(block, recording, word.take, word.start, playhead, first);
    if (block_wraps_ != 0) {
        loop_wrap_count_ += block_wraps_;
        loop_wraps_.store(loop_wrap_count_, std::memory_order_release);
    }
    // Said every block from here until the control thread ends the take;
    // kWholeTake and kNoCapture end at kOpenEnd, which no block reaches.
    if (punched && playhead + nframes >= capture_to_) {
        punch_passed_.store(word.take, std::memory_order_release);
    }

    // Mix state, read once per block and ramped across it from what the
    // last block ended on (ADR-0009 §4.5). Solo, mute and gain fold into one
    // coefficient per side, so each ramps to and from zero like a fader.
    bool any_solo = false;
    for (std::size_t e = 0; e < tracks_.size(); ++e) any_solo = any_solo || mix_view(*plan, e).solo;
    // Soloing an aux solos what feeds it, through the plan being played, so a
    // reroute at a swap changes the implicit solo in the same callback
    // (ADR-0024 §4). Each flag is loaded once, and feeds_solo() reads the
    // copy: a solo cleared between two loads would make the callback see a
    // solo with nothing feeding it, and mute every unsoloed track for a
    // block (ADR-0148 §1).
    bool aux_solo = false;
    for (uint32_t b = 0; b < max_buses_; ++b) {
        aux_solo_[b] = aux_[b].solo.load(std::memory_order_relaxed) ? 1 : 0;
        aux_solo = aux_solo || aux_solo_[b] != 0;
    }
    if (solo_hook_ != nullptr) solo_hook_(solo_hook_context_);
    std::memset(feeds_track_.get(), 0, tracks_.size());
    if (aux_solo) {
        any_solo = true;
        if (plan_valid_) feeds_solo(*plan);
    }
    for (std::size_t e = 0; e < tracks_.size(); ++e) {
        const TrackMixView v = mix_view(*plan, e);
        const float level = v.gain;
        const bool open = !(v.mute || (any_solo && !v.solo && !v.solo_safe && feeds_track_[e] == 0));
        const float g = open ? level * v.vca : 0.0f;
        const float pan = v.pan;
        float l = 0.0f;
        float r = 0.0f;
        track_pan_gains(e, pan, plan->pan_exponent, l, r);
        track_target_[2 * e] = g * l;
        track_target_[2 * e + 1] = g * r;
        track_open_[e] = open ? 1.0f : 0.0f;
        track_vca_[e] = v.vca;
        track_level_[e] = level;
        track_pan_[e] = pan;
        track_trim_[e] = v.trim;
    }
    for (std::size_t e = 0; snap_mix_ && e < tracks_.size(); ++e) {
        if (snap_row_[e] == 0) continue;
        track_gain_[2 * e] = track_target_[2 * e];
        track_gain_[2 * e + 1] = track_target_[2 * e + 1];
    }
    // Before the sends: they follow a lane's value at the callback's start
    // (ADR-0027 §2).
    // A pass is one roll, and becomes one undo step (ADR-0027 §3). Its end
    // is published after every write it holds.
    if (rolling && !pass_rolling_) {
        ++auto_pass_;
        auto_pass_epoch_ = plan->epoch;
        auto_pass_now_.store(auto_pass_, std::memory_order_release);
    }
    if (!rolling && pass_rolling_) auto_passes_ended_.store(auto_pass_, std::memory_order_release);
    pass_rolling_ = rolling;
    const uint32_t unlatch = auto_unlatch_.load(std::memory_order_acquire);
    if (unlatch != auto_unlatch_seen_) {
        auto_unlatch_seen_ = unlatch;
        std::memset(auto_latched_.get(), 0, tracks_.size());
        // The returns too: the Load's tracks may reuse the old ids.
        for (std::size_t k = 0; k < kAutoParams * tracks_.size(); ++k) return_at_[k] = kNoReturn;
        unlatch_floor_ = auto_unlatch_epoch_.load(std::memory_order_relaxed);
        unlatch_quiet_ = true;
    }
    if (plan_valid_) {
        automation_targets(*plan, rolling, playhead);
        if (unlatch_quiet_ && seen_epoch_ > unlatch_floor_) unlatch_quiet_ = false;
        // At the frame automation_targets() starts the callback's lanes at.
        gather_lanes(*plan, auto_start_);
    } else {
        std::memset(track_auto_.get(), 0, tracks_.size());
    }
    bus_target_ = bus_gain_.load(std::memory_order_relaxed);
    // Indices from a plan that is not in bounds are never followed.
    if (plan_valid_) send_targets(*plan);
    // A track's sends moved with it: what a send state ramped from belonged
    // to the track that was on its row (ADR-0023 section 4).
    if (snap_mix_) {
        snap_mix_ = false;
        const auto tracks_n = static_cast<uint32_t>(tracks_.size());
        for (uint32_t ei = 0; plan_valid_ && ei < plan->edge_count; ++ei) {
            const uint32_t k = plan->edges[ei].send;
            if (k == kNoSend || k / kStripSendSlots >= tracks_n) continue;
            if (snap_row_[k / kStripSendSlots] == 0) continue;
            send_gain_[2 * k] = send_target_[2 * k];
            send_gain_[2 * k + 1] = send_target_[2 * k + 1];
        }
        std::memset(snap_row_.get(), 0, tracks_.size());
    }

    if (playhead != expected_playhead_) reseek_ = true;
    block_frames_ = nframes;
    if (!plan_valid_) {
        for (uint32_t o = 0; o < block.output_count; ++o) {
            std::memset(block.outputs[o], 0, nframes * sizeof(float));
        }
        invalid_plan_blocks_.fetch_add(1, std::memory_order_relaxed);
    }
    // Under varispeed a chunk reads n * ratio source frames and one more to
    // interpolate: it is cut so those fit vs_buf_.
    uint32_t chunk_max = max_block_;
    uint64_t vs_from = playhead;
    if (vs_on_) {
        if (reseek_) vs_phase_ = 0.0;
        const uint32_t whole = static_cast<uint32_t>(std::ceil(vs_ratio_));
        chunk_max = max_block_ > 2 + whole ? (max_block_ - 2) / whole : 1;
    } else {
        vs_phase_ = 0.0;
    }
    for (uint32_t off = 0; plan_valid_ && off < nframes;) {
        const uint32_t n = nframes - off < chunk_max ? nframes - off : chunk_max;
        block_done_ = off;
        mix(*plan, block, off, n, rolling, recording,
            vs_on_ ? vs_from : loop_frame(playhead, off));
        edge_ramps_.advance(n);
        reseek_ = false;
        off += n;
        if (vs_on_) {
            const double reached = vs_phase_ + static_cast<double>(n) * vs_ratio_;
            const double whole = std::floor(reached);
            vs_from += static_cast<uint64_t>(whole);
            vs_phase_ = reached - whole;
        }
    }
    // Once for every begin(), after the whole mix (ADR-0012 §7.2 step 3):
    // inside the last InsertChain node it was skipped whenever a late
    // worker's fence dropped that node, and the hosts got no tick.
    if (runner_ != nullptr) runner_->end();
    // An automated fader left its last applied coefficient in track_target_.
    for (std::size_t i = 0; i < 2 * tracks_.size(); ++i) track_gain_[i] = track_target_[i];
    for (std::size_t e = 0; e < tracks_.size(); ++e) {
        track_auto_last_[e] = track_auto_[e];
        track_open_last_[e] = track_open_[e] * track_vca_[e];
    }
    bus_applied_ = bus_target_;
    if (plan_valid_) {
        for (uint32_t ei = 0; ei < plan->edge_count; ++ei) {
            const uint32_t k = plan->edges[ei].send;
            if (k == kNoSend) continue;
            send_gain_[2 * k] = send_target_[2 * k];
            send_gain_[2 * k + 1] = send_target_[2 * k + 1];
        }
    }
    for (uint32_t i = 0; i < 2 * max_buses_; ++i) aux_gain_[i] = aux_target_[i];

    // The click counts timeline frames at speed 1; off-speed it is silent
    // rather than wrong (ADR-0033 §3).
    if (plan_valid_ && !vs_on_) {
        // Behind the playhead by the plan's compensation, as the mix is
        // heard, so the performer's click lines up with it (ADR-0019,
        // update 2026-12-03).
        click_->render(*plan, block, rolling, playhead, play_until_, loop_from_, loop_to_,
                       plan->compensation_frames);
    }
    // After the mix, on the monitor outputs only; a count-off is a take
    // starting, so it ends the preview too (ADR-0260 �5).
    if (LoopPreviewVoice* preview = loop_preview_.load(std::memory_order_acquire)) {
        const uint32_t out_l = plan_valid_ ? plan->monitor_out[0] : 0;
        const uint32_t out_r = plan_valid_ ? plan->monitor_out[1] : 1;
        preview->render(block, out_l, out_r, word.state == TransportState::Recording);
    }

    params_count_ = 0;
    // After the mix, which it overwrites on its own output while it runs.
    probe_->process(block);

    // A roll that stops on B stays on B rather than wrapping to A.
    const uint64_t next = vs_on_ && plan_valid_ ? vs_from
                          : roll_stops          ? playhead + play_until_
                          : rolling             ? loop_frame(playhead, play_until_)
                                                : playhead;
    if (vs_on_ && plan_valid_) {
        transport_->set_playhead(next);
    } else if (rolling && loop_to_ != 0 && !roll_stops) {
        transport_->set_playhead(next);
    } else if (rolling) {
        transport_->advance(play_until_);
    }
    expected_playhead_ = next;
    auto_next_ = next;
    if (plan_valid_ && rolling && loop_to_ > loop_from_ && !roll_stops &&
        auto_start_ + play_until_ >= loop_to_) {
        auto_wrapped_ = true;
    }
    device_pad_->outputs(block, plan->devices);
    // Release is enough here, not at entry: a stop() whose load reads this
    // value reads it before the next callback's seq_cst entry in the single
    // total order, so that callback's transport load sees Stopped.
    callback_seq_.fetch_add(1, std::memory_order_release);
}

void Session::capture(const backend::AudioBlock& block, bool recording, uint32_t take,
                      uint32_t start, uint64_t playhead, bool first) noexcept SONORA_RT {
    const uint32_t nframes = block.nframes;
    // The frames of this block the take records: its range, cut to the
    // block. Empty before the range and after it.
    const uint64_t end = playhead + nframes;
    const uint64_t from = capture_from_ > playhead ? capture_from_ : playhead;
    const uint64_t to = capture_to_ < end ? capture_to_ : end;
    const bool in_range = recording && from < to;
    // Started too late to record anything (the files open after
    // start_punch() checked the playhead, and the transport rolls on).
    // Without a window no close record would ever reach these files, which
    // stop() alone would then close.
    const bool passed = first && playhead >= capture_to_;
    for (std::size_t i = 0; i < tracks_.size(); ++i) {
        Track& t = *tracks_[i];
        uint32_t& window = window_take_[i];
        const bool wanted = in_range && t.rec_armed() && (!take_punched_ || t.in_punch_take());
        CaptureBoundary b{};
        b.track = static_cast<uint32_t>(i);
        // Timeline frames are the playhead's less the take's L (ADR-0019 §2).
        b.timeline = playhead > take_latency_ ? playhead - take_latency_ : 0;
        // A take started over another closes it and opens itself on the
        // same sample: nothing lost or repeated between the two files.
        if (window != kNoWindow && (!wanted || window != take)) {
            b.kind = CaptureBoundary::Kind::Close;
            b.take = window;
            b.start = window_start_[i];
            b.at = captured_[i];
            // Lost, the file ends where the next window opens, or at stop().
            if (boundaries_->write(&b, 1) != 1) {
                boundary_overruns_.fetch_add(1, std::memory_order_relaxed);
            }
            window = kNoWindow;
        }
        if (passed && t.rec_armed() && (!take_punched_ || t.in_punch_take())) {
            b.kind = CaptureBoundary::Kind::Open;
            b.take = take;
            b.start = start;
            b.at = captured_[i];
            if (boundaries_->write(&b, 1) == 1) {
                b.kind = CaptureBoundary::Kind::Close;
                if (boundaries_->write(&b, 1) != 1) {
                    boundary_overruns_.fetch_add(1, std::memory_order_relaxed);
                }
            } else {
                boundary_overruns_.fetch_add(1, std::memory_order_relaxed);
                t.note_overrun();
            }
            continue;
        }
        if (wanted && window == kNoWindow) {
            b.kind = CaptureBoundary::Kind::Open;
            b.take = take;
            b.start = start;
            b.at = captured_[i];
            b.timeline = from - take_latency_;
            // A late open, after a loop take's first wraps, numbers its file's
            // passes from the take's count, not from 1. This block's own
            // wraps follow the open.
            b.ordinal = loop_wrap_count_;
            if (boundaries_->write(&b, 1) == 1) {
                window = take;
                window_start_[i] = start;
            } else {
                // Tried again next block: the take starts late on this track.
                // If it ends first (punch_out(), a take over it, its range),
                // there is no retry: the slot opened for it stays held, its
                // file empty, and closed_takes() holds the take back, until
                // this track's next open or stop() closes it.
                boundary_overruns_.fetch_add(1, std::memory_order_relaxed);
                t.note_overrun();
            }
        }
        if (window == kNoWindow) continue;

        // Capture is pre-fader by design: the fader is a monitoring decision
        // and must not be baked into the recorded file.
        const uint32_t c = t.input();
        const float* in = c < block.input_count ? block.inputs[c] : nullptr;
        const uint64_t block_start = captured_[i];
        if (in) {
            const auto count = static_cast<std::size_t>(to - from);
            const std::size_t wrote = t.capture_ring().write(in + (from - playhead), count);
            captured_[i] += wrote;
            if (wrote < count) t.note_overrun();
        }
        // After the samples before it, as an Open or a Close is. A loop
        // take captures its whole block, so the sample at the wrap's offset
        // is block_start plus that offset; the one that lines up with A
        // arrives `latency` samples later (ADR-0016 C7).
        for (uint32_t k = 0; k < block_wraps_ && window == take; ++k) {
            b.kind = CaptureBoundary::Kind::Wrap;
            b.take = window;
            b.start = window_start_[i];
            b.ordinal = loop_wrap_count_ + 1 + k;
            b.at = block_start + block_wrap_offset_ +
                   static_cast<uint64_t>(k) * (loop_to_ - loop_from_) + punch_->latency;
            b.timeline = loop_from_;
            // Lost, its place in the take's wrap list stays empty, and
            // engine/control places that pass by loop length (ADR-0016 §5).
            if (boundaries_->write(&b, 1) != 1) {
                boundary_overruns_.fetch_add(1, std::memory_order_relaxed);
            }
        }
        // The out point: the file closes at its frame, in band, and the
        // transport rolls on.
        if (to == capture_to_) {
            b.kind = CaptureBoundary::Kind::Close;
            b.take = window;
            b.start = window_start_[i];
            b.at = captured_[i];
            b.timeline = to - take_latency_;
            if (boundaries_->write(&b, 1) != 1) {
                boundary_overruns_.fetch_add(1, std::memory_order_relaxed);
            }
            window = kNoWindow;
        }
    }
}

float Session::wide_trim(std::size_t e, float exponent) const noexcept SONORA_RT {
    // ADR-0367: a widened mono track keeps the mono pan law's centre level,
    // so adding a level-neutral widening insert does not add 3 dB a side.
    return tracks_[e]->channels() < 2 && track_wide_[e] != 0 ? std::pow(0.5f, exponent) : 1.0f;
}

void Session::track_pan_gains(std::size_t e, float pan, float exponent, float& l, float& r) const noexcept SONORA_RT {
    pan_gains(pan, pans_stereo(e), exponent, l, r);
    const float trim = wide_trim(e, exponent);
    l *= trim;
    r *= trim;
}

void Session::adopt_param_order(const PlaybackPlan& plan) noexcept SONORA_RT {
    // The previous plan's entries only: O(chains), never the whole table.
    for (uint32_t o = 0; o < order_chains_; ++o) store_order_[order_store_[o]] = kNoNode;
    order_chains_ = 0;
    if (!plan_valid_) return;
    for (uint32_t ni = 0; ni < plan.node_count; ++ni) {
        const PlanNode& node = plan.nodes[ni];
        node_order_[ni] = kNoNode;
        // Only a node the runner can run takes changes: unbound and silent
        // chains drop theirs, as does a second node naming the same store
        // (a plan the builder never makes).
        if (node.kind != NodeKind::InsertChain || node.channel_slot == kNoChannelSlot ||
            node.channel_slot == kSilentChannelSlot || node.param_store >= max_param_stores_ ||
            store_order_[node.param_store] != kNoNode || order_chains_ >= max_order_) {
            continue;
        }
        store_order_[node.param_store] = order_chains_;
        order_store_[order_chains_] = node.param_store;
        order_node_[order_chains_] = ni;
        order_lanes_[order_chains_] = node.plugin_lane_count;
        node_order_[ni] = order_chains_++;
    }
    // In bounds: plan_in_bounds() held the total to max_plugin_lanes_.
    std::memset(lane_has_sent_.get(), 0, plan.plugin_lane_count);
}

void Session::gather_params() noexcept SONORA_RT {
    uint32_t dropped = 0;
    for (uint32_t o = 0; o < order_chains_; ++o) order_count_[o] = 0;
    if (runner_ == nullptr) {
        // Nothing was drained (process()): the changes wait in the ring.
        dropped = 0;
    } else {
        for (uint32_t i = 0; i < params_count_; ++i) {
            const RtCommand& c = params_[i];
            // Posted for an earlier plan: its store may name another chain
            // now (PR #77 RT audit M1). For a later one: held, below.
            if (c.epoch != seen_epoch_) {
                if (c.epoch < seen_epoch_) ++dropped;
                continue;
            }
            const uint32_t o = c.store < max_param_stores_ ? store_order_[c.store] : kNoNode;
            if (o == kNoNode) {
                ++dropped;
            } else {
                ++order_count_[o];
            }
        }
        // Each node's posted changes, then room for every one of its lanes,
        // which gather_lanes() appends: at most the ring's capacity plus
        // max_plugin_lanes_ in all, node_params_'s size.
        uint32_t at = 0;
        for (uint32_t o = 0; o < order_chains_; ++o) {
            order_first_[o] = at;
            order_pos_[o] = at;
            at += order_count_[o] + order_lanes_[o];
        }
        // Stable: each node's changes keep the order they were posted in.
        // Those for a later plan move to the front, in order, never past
        // the one being read.
        uint32_t held = 0;
        for (uint32_t i = 0; i < params_count_; ++i) {
            const RtCommand c = params_[i];
            if (c.epoch != seen_epoch_) {
                if (c.epoch > seen_epoch_) params_[held++] = c;
                continue;
            }
            const uint32_t o = c.store < max_param_stores_ ? store_order_[c.store] : kNoNode;
            if (o != kNoNode) node_params_[order_pos_[o]++] = ChainParamEvent{c.instance, c.param, 0, c.value};
        }
        params_held_ = held;
    }
    if (dropped != 0) {
        params_dropped_.store(params_dropped_.load(std::memory_order_relaxed) + dropped,
                              std::memory_order_relaxed);
    }
}

void Session::gather_lanes(const PlaybackPlan& plan, uint64_t frame) noexcept SONORA_RT {
    if (runner_ == nullptr) return;
    // The frame the chain's input carries: the host applies a change tagged
    // with a block to the input submitted with it, so a lane drawn at frame
    // t reaches the audio at t. The chain's latency delays both alike.
    const auto t = static_cast<int64_t>(frame);
    for (uint32_t o = 0; o < order_chains_; ++o) {
        if (order_lanes_[o] == 0) continue;
        const PlanNode& node = plan.nodes[order_node_[o]];
        const Track::Automation mode = mix_view(plan, plan.tracks[node.track].engine_track).automation;
        // Off plays the knobs; Write plays the live values, and a plugin
        // parameter has no touch to write from yet, so its knob too. Touch
        // and Latch play the lane until a touch exists to override it.
        const bool plays = mode != Track::Automation::Off && mode != Track::Automation::Write;
        // A posted change for this node may be for an automated parameter:
        // every lane goes after it, so the lane, not the knob, is what the
        // host keeps (ADR-0027 §2: an automated parameter's static value is
        // ignored).
        const bool posted = order_count_[o] != 0;
        for (uint32_t k = 0; k < node.plugin_lane_count; ++k) {
            const uint32_t li = node.first_plugin_lane + k;
            if (!plays) {
                lane_has_sent_[li] = 0;
                continue;
            }
            const PlanPluginLane& lane = plan.plugin_lanes[li];
            const float v = auto_lane_value(plan.auto_points + lane.first, lane.count, t);
            // post_plugin_param's rule: a NaN would reach the store and the
            // host's table, and as it equals nothing it would be resent every
            // callback. The builder carries no non-finite point and finite
            // ones interpolate to a finite value, so only a plan built
            // elsewhere gets here; checked on the value, which costs nothing
            // per point. The host keeps the last value it had.
            if (!std::isfinite(v)) continue;
            if (!posted && lane_has_sent_[li] != 0 && lane_sent_[li] == v) continue;
            lane_sent_[li] = v;
            lane_has_sent_[li] = 1;
            node_params_[order_first_[o] + order_count_[o]++] =
                ChainParamEvent{lane.instance, lane.param, 0, v};
        }
    }
}

void Session::step_meter_reset() noexcept SONORA_RT {
    const uint32_t gen = meter_reset_gen_.load(std::memory_order_acquire);
    if (gen != meter_reset_seen_) {
        meter_reset_seen_ = gen;
        meter_reset_next_ = 0;
    }
    // Each meter clears its histograms inside its own process() of this
    // callback, so the flags raised here are the callback's whole share.
    // The master, the tracks, then the returns (ADR-0244).
    const std::size_t total = tracks_.size() + 1 + max_buses_;
    for (uint32_t budget = kMeterResetsPerCallback; budget != 0 && meter_reset_next_ < total;
         --budget, ++meter_reset_next_) {
        if (meter_reset_next_ == 0) {
            master_meter_.request_reset();
        } else if (meter_reset_next_ <= tracks_.size()) {
            track_meters_[meter_reset_next_ - 1].request_reset();
        } else {
            aux_meters_[meter_reset_next_ - 1 - tracks_.size()].request_reset();
        }
    }
}

void Session::mix(const PlaybackPlan& plan, const backend::AudioBlock& block, uint32_t offset,
                  uint32_t n, bool rolling, bool recording, uint64_t from) noexcept SONORA_RT {
    ++mix_stamp_;
    // A backend buffer holds whatever its last cycle left; HardwareOut
    // overwrites its two below and every PathOut adds into its channels.
    for (uint32_t o = 0; o < block.output_count; ++o) {
        std::memset(block.outputs[o] + offset, 0, n * sizeof(float));
    }
    pass_ = MixPass{&plan, &block, offset, n, rolling, recording, from, mix_stamp_};
    mix_graph();
}

void Session::mix_node(const MixPass& pass, uint32_t ni) noexcept SONORA_RT {
    const PlaybackPlan& plan = *pass.plan;
    const backend::AudioBlock& block = *pass.block;
    const uint32_t offset = pass.offset;
    const uint32_t n = pass.n;
    const bool rolling = pass.rolling;
    const bool recording = pass.recording;
    const uint64_t from = pass.from;
    const float inv_block = 1.0f / static_cast<float>(block_frames_);
    float* const tb[2] = {track_buf_.get(), track_buf_.get() + max_block_};
    {
        const PlanNode& node = plan.nodes[ni];
        float* const out[2] = {scratch(node.scratch_buffer, 0), scratch(node.scratch_buffer, 1)};
        float* const L = out[0];
        float* const R = out[1];

        switch (node.kind) {
            case NodeKind::TrackOut: {
                if (plan.tracks[node.track].engine_track >= plan.live_tracks) {
                    std::memset(L, 0, n * sizeof(float));
                    std::memset(R, 0, n * sizeof(float));
                    return;
                }
                const bool stereo =
                    render_source(plan, node, block, offset, n, rolling, recording, from, tb);
                const float* const in[2] = {tb[0], tb[1]};
                const PlanTrack& pt = plan.tracks[node.track];
                apply_track_fader(plan, pt, stereo, in, out, n, from, 0);
                track_meters_[pt.engine_track].process(out, n);
                monitor_tap_.feed(TapSource::Track, pt.engine_track, out, n);
                return;
            }
            case NodeKind::TrackSource: {
                const bool stereo =
                    render_source(plan, node, block, offset, n, rolling, recording, from, out);
                // A mono source feeds a stereo-planed chain; the copy keeps
                // side 1 defined for a runner that reads it anyway.
                if (!stereo) std::memcpy(R, L, n * sizeof(float));
                return;
            }
            case NodeKind::InsertChain: {
                // The signal edge is delayed only to meet a key bus's late
                // sum (ADR-0058 §2); the rest of compensation sits on the
                // edges into the bus. Delayed here, into the node's own
                // planes, which the runner may read in place.
                const PlanEdge& signal = plan.edges[node.first_input_edge];
                const float* in[2] = {node_out(pass, signal.from_node, 0), node_out(pass, signal.from_node, 1)};
                if (signal.delay_frames != 0) {
                    std::memset(L, 0, n * sizeof(float));
                    std::memset(R, 0, n * sizeof(float));
                    sum_edge(plan, signal, in, out, n);
                    in[0] = L;
                    in[1] = R;
                }
                const bool silent = node.channel_slot == kSilentChannelSlot;
                bool played = false;
                if (runner_ != nullptr && node.channel_slot != kNoChannelSlot && !silent) {
                    played = true;
                    // runner_ is set only for a callback mixed whole, so
                    // this runs once per node per callback, with the
                    // changes gather_params() sorted to it.
                    const uint32_t o = node_order_[ni];
                    const uint32_t k = o < order_chains_ ? order_count_[o] : 0;
                    const ChainParamEvent* events = k != 0 ? node_params_.get() + order_first_[o] : nullptr;
                    if (node.key_channels == 0) {
                        runner_->run(node, in, out, n, events, k);
                    } else {
                        // No key edge: the bus is gone, and the key is
                        // silence, never the chain's own signal.
                        const uint32_t ks = key_source(plan, node);
                        const float* key[2] = {nullptr, nullptr};
                        if (ks != kNoNode) {
                            key[0] = node_out(pass, ks, 0);
                            key[1] = node_out(pass, ks, 1);
                        }
                        // A mono chain's side 1 is free until it copies
                        // side 0 there after the run.
                        if (ks != kNoNode && node.key_channels == 1 && node.channels == 1) {
                            mono_key(key[0], key[1], R, n);
                            key[0] = R;
                        }
                        runner_->run_keyed(node, in, key, out, n, events, k);
                    }
                } else if (node.channel_slot == kNoChannelSlot && runner_ != nullptr &&
                           node.prev_channel_slot != kNoChannelSlot) {
                    // The chain's last insert left: its host is played out
                    // into the dry signal (ADR-0012, amendment of 2026-11-29).
                    runner_->tail(node, in, out, n);
                } else if (node.channel_slot == kNoChannelSlot) {
                    // Unbound: laid out with latency 0, so dry is aligned.
                    if (in[0] != L) std::memcpy(L, in[0], n * sizeof(float));
                    if (in[1] != R) std::memcpy(R, in[1], n * sizeof(float));
                } else {
                    // Laid out silent, or bound but not run this callback
                    // (no runner, a callback the runner does not take): the
                    // plan delays every other path by this chain's latency,
                    // so dry would reach the bus that much early (PR #59
                    // re-review). Silence, as for a miss (ADR-0012 §3),
                    // faded by the runner from the node's last sample when
                    // there is one (#68 review item 4).
                    if (skip_runner_ != nullptr) {
                        skip_runner_->skip(node, out, n);
                    } else {
                        std::memset(L, 0, n * sizeof(float));
                        std::memset(R, 0, n * sizeof(float));
                    }
                    std::atomic<uint64_t>& c = silent ? silent_chain_blocks_ : unrun_chain_blocks_;
                    c.store(c.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
                }
                // A return's or the Master's chain is no track's (ADR-0244).
                if (rolling && node.strip == ChainStrip::Track) {
                    if (TrackTap* tap = track_tap_.load(std::memory_order_acquire)) {
                        if (tap->engine_track() == plan.tracks[node.track].engine_track) {
                            if (played) {
                                tap->push(L, R, n, chain_lag(plan, node));
                            } else {
                                tap->unplayed(n);
                            }
                        }
                    }
                }
                return;
            }
            case NodeKind::TrackFader: {
                const uint32_t ci = plan.edges[node.first_input_edge].from_node;
                const PlanNode& chain = plan.nodes[ci];
                const float* const in[2] = {node_out(pass, ci, 0), node_out(pass, ci, 1)};
                const PlanTrack& pt = plan.tracks[node.track];
                // The chain's output is its latency late: the lanes follow
                // the audio they scale (ADR-0027 §2).
                apply_track_fader(plan, pt, plan_track_out(pt) >= 2, in, out, n, from,
                                  chain_lag(plan, chain));
                track_meters_[pt.engine_track].process(out, n);
                monitor_tap_.feed(TapSource::Track, pt.engine_track, out, n);
                return;
            }
            case NodeKind::AuxSum: {
                // Every input is a send (ADR-0022 §5), in the builder's
                // order, which is the summing order.
                std::memset(L, 0, n * sizeof(float));
                std::memset(R, 0, n * sizeof(float));
                for (uint32_t k = 0; k < node.input_edge_count; ++k) {
                    const PlanEdge& edge = plan.edges[node.first_input_edge + k];
                    const PlanNode& src = plan.nodes[edge.from_node];
                    const float* const in[2] = {node_out(pass, edge.from_node, 0),
                                                node_out(pass, edge.from_node, 1)};
                    if (edge.send == kNoSend) {
                        sum_routed(plan, node.first_input_edge + k, in, out, n);
                        continue;
                    }
                    // A return sends from its sum or its chain, both stereo.
                    const bool from_track = src.kind != NodeKind::AuxSum &&
                                            !(src.kind == NodeKind::InsertChain &&
                                              src.strip != ChainStrip::Track);
                    // After a widening insert the send reads both sides
                    // (ADR-0367); before the chain, the track's own width.
                    const uint16_t width = src.kind == NodeKind::InsertChain
                                               ? node_out_channels(src)
                                               : plan.tracks[src.track].channels;
                    const bool mono = from_track && width < 2;
                    // A chain's output is its latency late, as for the
                    // fader after it.
                    const uint32_t lag =
                        src.kind == NodeKind::InsertChain ? chain_lag(plan, src) : 0;
                    sum_send(plan, edge, mono, in, out, n, from, lag);
                }
                sum_ghosts(pass, ni, out, n);
                return;
            }
            case NodeKind::AuxFader: {
                const uint32_t src = plan.edges[node.first_input_edge].from_node;
                const float* const in0 = node_out(pass, src, 0);
                const float* const in1 = node_out(pass, src, 1);
                const uint32_t b = node.track;
                const float l0 = aux_gain_[2 * b];
                const float r0 = aux_gain_[2 * b + 1];
                const float dl = aux_target_[2 * b] - l0;
                const float dr = aux_target_[2 * b + 1] - r0;
                for (uint32_t i = 0; i < n; ++i) {
                    const float a = static_cast<float>(block_done_ + i + 1) * inv_block;
                    L[i] = in0[i] * (l0 + dl * a);
                    R[i] = in1[i] * (r0 + dr * a);
                }
                if (node.main_side != 0) fold_to_side(node.main_side, L, R, n);
                // plan_in_bounds() held b below max_buses_. One AuxFader per
                // bus in a plan, so one writer per meter a callback.
                aux_meters_[b].process(out, n);
                monitor_tap_.feed(TapSource::Bus, b, out, n);
                return;
            }
            case NodeKind::BusSum:
            case NodeKind::HardwareOut:
            case NodeKind::PathOut:
                break;
        }

        // BusSum, HardwareOut and PathOut: the sum of their input edges, each
        // through its delay line when it has a delay.
        std::memset(L, 0, n * sizeof(float));
        std::memset(R, 0, n * sizeof(float));
        for (uint32_t k = 0; k < node.input_edge_count; ++k) {
            const PlanEdge& edge = plan.edges[node.first_input_edge + k];
            // An idle track's silence adds nothing (ADR-0271). Only through
            // no delay line: a line's contents still have to play out.
            const PlanNode& src = plan.nodes[edge.from_node];
            if (edge.delay_line == kNoDelayLine && src.kind == NodeKind::TrackOut &&
                plan.tracks[src.track].engine_track >= plan.live_tracks) {
                continue;
            }
            const float* const in[2] = {node_out(pass, edge.from_node, 0),
                                        node_out(pass, edge.from_node, 1)};
            sum_routed(plan, node.first_input_edge + k, in, out, n);
        }
        sum_ghosts(pass, ni, out, n);
        if (node.kind == NodeKind::PathOut) {
            // Straight to the interface: no Master gain, meter or tap.
            add_path_out(block.outputs, block.output_count, offset, node.hardware_out,
                         node.hardware_width, L, R, n);
            return;
        }
        if (node.kind != NodeKind::HardwareOut) return;

        const float b0 = bus_applied_;
        const float db = bus_target_ - b0;
        for (uint32_t i = 0; i < n; ++i) {
            const float g = b0 + db * static_cast<float>(block_done_ + i + 1) * inv_block;
            L[i] *= g;
            R[i] *= g;
        }
        master_meter_.process(out, n);
        monitor_tap_.feed(TapSource::Master, 0, out, n);
        if (plan.monitor_out[0] < block.output_count) {
            std::memcpy(block.outputs[plan.monitor_out[0]] + offset, L, n * sizeof(float));
        }
        if (plan.monitor_out[1] < block.output_count) {
            std::memcpy(block.outputs[plan.monitor_out[1]] + offset, R, n * sizeof(float));
        }
        if (rolling) {
            if (MasterTap* tap = master_tap_.load(std::memory_order_acquire)) {
                // ADR-0306: a chunk the disk did not serve is silence in
                // the file; the bounce names where. Once per block.
                const uint64_t misses = misses_.load(std::memory_order_relaxed);
                if (misses != block_misses_) {
                    block_misses_ = misses;
                    tap->mark(from, kDropoutDisk);
                }
                tap->push(L, R, n, from);
            }
        }
    }
}

bool Session::render_source_raw(const PlaybackPlan& plan, const PlanNode& node,
                            const backend::AudioBlock& block, uint32_t offset, uint32_t n,
                            bool rolling, bool recording, uint64_t from,
                            float* const out[2]) noexcept SONORA_RT {
    const PlanTrack& pt = plan.tracks[node.track];
    const uint32_t e = pt.engine_track;
    const TrackMixView v = mix_view(plan, e);
    const Track::Monitor mon = v.monitor;
    const bool armed = v.armed;
    // Input Only (ADR-0043): an armed track is the input, always.
    const bool input_only = armed && mon != Track::Monitor::Off &&
                            input_only_.load(std::memory_order_relaxed);
    // A track that sits a punch take out (TrackPunch) is not recording in it.
    const bool in_take = recording && (!take_punched_ || tracks_[e]->in_punch_take());
    // Auto: the input while armed and stopped or recording, playback
    // otherwise; in a take, the punch points say where, frame by frame.
    const bool by_punch =
        mon == Track::Monitor::Auto && armed && rolling && in_take && !input_only;
    const float fixed = mon == Track::Monitor::Input || input_only ||
                                (mon == Track::Monitor::Auto && armed && !rolling)
                            ? 1.0f
                            : 0.0f;
    const PunchRecord& p = *punch_;
    // A punch with no crossfade still never cuts: it gets the monitor ramp,
    // centred on A and B like any other punch crossfade.
    const uint32_t xf = p.crossfade != 0 ? p.crossfade : cfg_.playback.monitor_ramp_frames;
    const float first =
        by_punch ? punch_position(from, p.monitor_in, p.monitor_out, xf) : fixed;

    float& pos = monitor_pos_[e];
    if (monitor_stamp_[e] == 0 || monitor_stamp_[e] + 1 < callbacks_) pos = first;
    monitor_stamp_[e] = callbacks_;

    const bool steady = !by_punch || !(monitor_ramp_touches(p.monitor_in, xf, from, n) ||
                                       monitor_ramp_touches(p.monitor_out, xf, from, n));
    const float* in = v.input < block.input_count ? block.inputs[v.input] : nullptr;
    if (steady && pos == first && pos == 1.0f) {
        if (in) {
            std::memcpy(out[0], in + offset, n * sizeof(float));
        } else {
            std::memset(out[0], 0, n * sizeof(float));
        }
        return false;
    }
    const bool play = rolling && mon != Track::Monitor::Off;
    if (steady && pos == first && pos == 0.0f) {
        if (play) {
            render_playback(plan, node.track, from, n, out);
            cut_at_roll_end(out, offset, n);
            return pt.channels >= 2;
        }
        std::memset(out[0], 0, n * sizeof(float));
        return false;
    }

    // A switch under way: both sources, crossfaded. The position moves at
    // most a ramp's step a frame, so a step in the target (a mode switched,
    // a take started on the fly) becomes a ramp, and a punch's crossfade,
    // never steeper than the step, is followed exactly.
    uint32_t len = cfg_.playback.monitor_ramp_frames;
    if (by_punch && xf != 0 && (len == 0 || xf < len)) len = xf;
    const float step = len == 0 ? 1.0f : 1.0f / static_cast<float>(len);
    const FadeCurve shape = by_punch ? p.shape : FadeCurve::Linear;
    bool stereo = false;
    if (play) {
        render_playback(plan, node.track, from, n, out);
        cut_at_roll_end(out, offset, n);
        stereo = pt.channels >= 2;
    } else {
        std::memset(out[0], 0, n * sizeof(float));
        std::memset(out[1], 0, n * sizeof(float));
    }
    for (uint32_t i = 0; i < n; ++i) {
        const float goal =
            by_punch ? punch_position(from + i, p.monitor_in, p.monitor_out, xf) : fixed;
        const float d = goal - pos;
        pos += d > step ? step : (d < -step ? -step : d);
        // Settled at 0 or 1, fade_in_gain returns before any sin or cos:
        // the curve costs only on the ramp's own frames (PR #81 audit, N4).
        const float g_in = fade_in_gain(shape, pos);
        const float g_play = fade_in_gain(shape, 1.0f - pos);
        const float x = in ? in[offset + i] : 0.0f;
        out[0][i] = g_in * x + g_play * out[0][i];
        if (stereo) out[1][i] = g_in * x + g_play * out[1][i];
    }
    return stereo;
}

void Session::cut_at_roll_end(float* const out[2], uint32_t offset,
                              uint32_t n) const noexcept SONORA_RT {
    if (play_until_ >= offset + n) return;
    const uint32_t keep = play_until_ > offset ? play_until_ - offset : 0;
    // Side 1 too, whether or not the track is stereo: a mono track's side 1
    // is never read, so clearing it costs a memset and saves a branch.
    std::memset(out[0] + keep, 0, (n - keep) * sizeof(float));
    std::memset(out[1] + keep, 0, (n - keep) * sizeof(float));
}

void Session::apply_fader(uint32_t e, bool stereo, const float* const in[2], float* const out[2],
                          uint32_t n) noexcept SONORA_RT {
    const float inv_block = 1.0f / static_cast<float>(block_frames_);
    const float l0 = track_gain_[2 * e];
    const float r0 = track_gain_[2 * e + 1];
    const float dl = track_target_[2 * e] - l0;
    const float dr = track_target_[2 * e + 1] - r0;
    const float* right_in = stereo ? in[1] : in[0];
    for (uint32_t i = 0; i < n; ++i) {
        const float a = static_cast<float>(block_done_ + i + 1) * inv_block;
        out[0][i] = in[0][i] * (l0 + dl * a);
        out[1][i] = right_in[i] * (r0 + dr * a);
    }
}

void Session::automation_targets(const PlaybackPlan& plan, bool rolling,
                                 uint64_t playhead) noexcept SONORA_RT {
    const uint64_t start = rolling ? loop_frame(playhead, 0) : playhead;
    const bool new_plan = auto_new_plan_;
    const bool jumped = new_plan || start != auto_next_;
    auto_new_plan_ = false;
    // A new plan leaves the audio where it was: only a stop, a jump or a
    // new loop makes the frames behind A the timeline's again.
    if (!rolling || start != auto_next_ || loop_from_ != auto_loop_from_ ||
        loop_to_ != auto_loop_to_) {
        auto_wrapped_ = false;
    }
    auto_loop_from_ = loop_from_;
    auto_loop_to_ = loop_to_;
    auto_start_ = start;
    auto_rolling_ = rolling;
    std::memset(track_auto_.get(), 0, tracks_.size());
    std::memcpy(auto_trim_last_.get(), auto_trim_.get(), tracks_.size());
    std::memset(auto_trim_.get(), 0, tracks_.size());
    constexpr uint8_t kAbsolute = (1u << kAutoVolume) | (1u << kAutoPan);
    constexpr uint8_t kTrimmed = (1u << kAutoPan) | (1u << kAutoTrim);
    // Every engine track, not only those with audio in the plan: a pass
    // writes an empty track's lanes as well.
    for (uint32_t e = 0; e < tracks_.size(); ++e) {
        auto_live_last_[e] = auto_live_[e];
        const TrackMixView view = mix_view(plan, e);
        const Track::Automation mode = view.automation;
        // What plays its live value instead of its lane (ADR-0027 §3):
        // Touch while held, Latch from a touch until the roll stops, Write
        // always. Stopped, a Latch touch holds only while held. In Trim and
        // WriteTrim the fader is the trim fader (§8): the volume lane plays
        // as in Read, the trim and the pan as in Touch and Write.
        const bool trim_mode =
            mode == Track::Automation::Trim || mode == Track::Automation::WriteTrim;
        const auto held = static_cast<uint8_t>(view.touched & (trim_mode ? kTrimmed : kAbsolute));
        uint8_t live = 0;
        if (mode == Track::Automation::Latch && rolling) {
            auto_latched_[e] = static_cast<uint8_t>(auto_latched_[e] | held);
        } else {
            auto_latched_[e] = 0;
        }
        if (mode == Track::Automation::Touch || mode == Track::Automation::Trim) live = held;
        if (mode == Track::Automation::Latch) live = static_cast<uint8_t>(held | auto_latched_[e]);
        if (mode == Track::Automation::Write) live = kAbsolute;
        if (mode == Track::Automation::WriteTrim) live = kTrimmed;
        auto_live_[e] = live;
        // Stamped before a lane overwrites track_level_ and track_pan_,
        // which still hold the static, live values.
        if (rolling && live != 0) stamp_writes(e, live, start);
        for (uint32_t p = 0; p < kAutoParams; ++p) {
            const uint8_t bit = static_cast<uint8_t>(1u << p);
            int64_t& at = return_at_[e * kAutoParams + p];
            const auto s = static_cast<int64_t>(start);
            // A new plan ends the return (ADR-0131 §4): its static may have
            // moved under it, and `jumped` ramps the track to its target over
            // this callback.
            if (!rolling || new_plan || (live & bit) != 0 || start != auto_next_ ||
                (at != kNoReturn && (s < at || s >= at + touch_return_frames_))) {
                at = kNoReturn;
            }
            const std::size_t k = static_cast<std::size_t>(e) * kAutoParams + p;
            if ((live & bit) != 0) live_value_[k] = live_param(e, p);
            const bool released =
                rolling && !unlatch_quiet_ &&
                (mode == Track::Automation::Touch || mode == Track::Automation::Trim) &&
                (auto_live_last_[e] & bit) != 0 && (live & bit) == 0;
            if (!released) continue;
            // What the last live callback played: the release may arrive
            // with the static already back in the atomic, and the return
            // starts where the audio was.
            const float heard = live_value_[k];
            // The write marks the release whether or not a lane plays it
            // back: the pass then knows the run ended there by a release.
            AutomationWrite w{};
            w.pass = auto_pass_;
            w.epoch = auto_pass_epoch_;
            w.track_id = auto_owner_[e];
            w.frame = start;
            w.track = e;
            w.param = static_cast<uint8_t>(p);
            w.value = heard;
            push_write(w);
            // lane_param() is its one reader, on a lane or, with none, on
            // the static value (return_to_).
            at = s;
            return_from_[k] = p == kAutoPan     ? heard
                              : p == kAutoTrim ? auto_trim_db_of_gain(heard)
                                               : auto_db_of_gain(heard);
        }
    }
    for (uint32_t pi = 0; pi < plan.track_count; ++pi) {
        const PlanTrack& pt = plan.tracks[pi];
        const uint32_t e = pt.engine_track;
        if (e >= tracks_.size()) continue;
        const uint8_t live = auto_live_[e];
        if (mix_view(plan, e).automation == Track::Automation::Off) continue;
        uint8_t flags = 0;
        if (pt.auto_count[kAutoVolume] != 0) flags |= 1u << kAutoVolume;
        if (pt.auto_count[kAutoPan] != 0) flags |= 1u << kAutoPan;
        if (pt.auto_count[kAutoTrim] != 0) flags |= 1u << kAutoTrim;
        // A Touch released with no lane glides to the static value
        // (ADR-0027 §8), on the lane path so that it is the same function
        // of the frame as the return the writer writes. The static is read
        // each callback, so an edit mid-return moves its end.
        bool return_moved = false;
        for (uint32_t p = 0; p < kAutoParams; ++p) {
            const std::size_t k = static_cast<std::size_t>(e) * kAutoParams + p;
            if (pt.auto_count[p] != 0 || return_at_[k] == kNoReturn) continue;
            const float fixed = static_param(plan, e, p);
            const auto bit = static_cast<uint8_t>(1u << p);
            return_moved = return_moved || ((track_auto_last_[e] & bit) != 0 && fixed != return_to_[k]);
            return_to_[k] = fixed;
            flags = static_cast<uint8_t>(flags | bit);
        }
        flags = static_cast<uint8_t>(flags & ~live);
        // A trim plays on the volume's lane path, the volume's own lane or
        // the fader under it (ADR-0027 §8): one gain per frame, summed in
        // dB, on the same grid and through the same sends as the volume.
        constexpr auto kVolume = static_cast<uint8_t>(1u << kAutoVolume);
        constexpr auto kTrim = static_cast<uint8_t>(1u << kAutoTrim);
        const bool trim_live = (live & kTrim) != 0;
        const uint8_t trim =
            trim_live ? kTrimLive : ((flags & kTrim) != 0 ? kTrimLane : kTrimNone);
        const auto vol_lane = static_cast<uint8_t>(flags & kVolume);
        if (trim != kTrimNone) flags = static_cast<uint8_t>(flags | kVolume);
        flags = static_cast<uint8_t>(flags & ~kTrim);
        if (flags == 0) continue;
        track_auto_[e] = flags;
        auto_vol_lane_[e] = vol_lane != 0 ? 1 : 0;
        auto_trim_[e] = trim;
        const float trim_db = auto_trim_db_of_gain(track_trim_[e]);
        const bool trim_moved = trim == kTrimLive && auto_trim_last_[e] == kTrimLive &&
                                trim_db != auto_trim_db_[e];
        auto_trim_db_[e] = trim_db;
        // Only the parameter the lane leaves static: the fader moving under a
        // lane changes nothing heard, and a crossfade would bend the lane.
        // Last callback's values are still here, and a track that was not
        // automated with these flags then ramps on the flags alone. A fader
        // under a trim is heard, so it ramps as a static fader does.
        const bool static_moved =
            (vol_lane == 0 && track_level_[e] != auto_level_[e]) ||
            ((flags & (1u << kAutoPan)) == 0 && track_pan_[e] != auto_pan_[e]);
        auto_level_[e] = track_level_[e];
        auto_pan_[e] = track_pan_[e];
        // A moved track starts at its lane, as a static fader starts at its
        // target (ADR-0023 §4).
        track_ramp_[e] = snap_row_[e] == 0 &&
                         (jumped || static_moved || return_moved || trim_moved ||
                          flags != track_auto_last_[e] || trim != auto_trim_last_[e] ||
                          track_open_[e] * track_vca_[e] != track_open_last_[e]);
        const auto t = static_cast<int64_t>(start);
        if ((flags & (1u << kAutoVolume)) != 0) {
            track_level_[e] = auto_gain_of_db(lane_param(plan, pt, e, kAutoVolume, t));
        }
        if ((flags & (1u << kAutoPan)) != 0) track_pan_[e] = lane_param(plan, pt, e, kAutoPan, t);
    }
}

float Session::lane_param(const PlaybackPlan& plan, const PlanTrack& pt, uint32_t e, uint32_t p,
                          int64_t t) const noexcept SONORA_RT {
    ++lane_evals_;
    const std::size_t row = static_cast<std::size_t>(e) * kAutoParams;
    if (p != kAutoVolume) return lane_or_return(plan, pt, row + p, p, t);
    const float volume = auto_vol_lane_[e] != 0 ? lane_or_return(plan, pt, row + p, p, t)
                                                : auto_db_of_gain(auto_level_[e]);
    // Constant over the callback when live, a function of t on a lane: the
    // sum is still one function of t for the grid and the block cuts.
    switch (auto_trim_[e]) {
        case kTrimLive: return volume + auto_trim_db_[e];
        case kTrimLane: return volume + lane_or_return(plan, pt, row + kAutoTrim, kAutoTrim, t);
        default: return volume;
    }
}

float Session::lane_or_return(const PlaybackPlan& plan, const PlanTrack& pt, std::size_t k,
                              uint32_t p, int64_t t) const noexcept SONORA_RT {
    // No lane: only a return reaches here (automation_targets()), toward
    // the static value.
    const float lane = pt.auto_count[p] != 0
                           ? auto_lane_value(plan.auto_points + pt.auto_first[p], pt.auto_count[p], t)
                           : return_to_[k];
    const int64_t at = return_at_[k];
    if (at == kNoReturn || t < at - kAutoGridFrames || t >= at + touch_return_frames_) return lane;
    // The grid point before the release: the frames between it and the
    // next interpolate from the value released, not from the lane.
    if (t < at) return return_from_[k];
    // A function of t alone, as the lane is, so the grid and the block cuts
    // play it as they play the lane.
    const float x = static_cast<float>(t - at) / static_cast<float>(touch_return_frames_);
    return return_from_[k] + (lane - return_from_[k]) * x;
}

float Session::live_param(uint32_t e, uint32_t p) const noexcept SONORA_RT {
    if (p == kAutoPan) return track_pan_[e];
    return p == kAutoTrim ? track_trim_[e] : track_level_[e];
}

void Session::push_write(const AutomationWrite& w) noexcept SONORA_RT {
    if (auto_writes_->write(&w, 1) != 1) {
        auto_write_overruns_.fetch_add(1, std::memory_order_relaxed);
    }
}

void Session::stamp_writes(uint32_t e, uint8_t bits, uint64_t start) noexcept SONORA_RT {
    const bool looping = loop_to_ > loop_from_;
    for (uint32_t p = 0; p < kAutoParams; ++p) {
        if ((bits & (1u << p)) == 0) continue;
        AutomationWrite w{};
        w.pass = auto_pass_;
        w.epoch = auto_pass_epoch_;
        w.track_id = auto_owner_[e];
        w.track = e;
        w.param = static_cast<uint8_t>(p);
        w.value = live_param(e, p);
        uint64_t at = start;
        uint32_t left = play_until_;
        // A loop shorter than the block would wrap many times over the same
        // frames; the first wraps already say all of it.
        for (int span_no = 0; left > 0 && span_no < 4; ++span_no) {
            uint32_t span = left;
            const bool wraps = looping && at < loop_to_ && at + span > loop_to_;
            if (wraps) span = static_cast<uint32_t>(loop_to_ - at);
            w.frame = at;
            w.frames = span;
            push_write(w);
            left -= span;
            at = wraps ? loop_from_ : at + span;
        }
    }
}

const Session::LaneGrid& Session::lane_grid(const PlaybackPlan& plan, const PlanTrack& pt,
                                            uint32_t e, int64_t t,
                                            uint8_t want) noexcept SONORA_RT {
    const auto cell = static_cast<uint64_t>(t / kAutoGridFrames) & (lane_grid_slots_ - 1);
    LaneGrid& g = lane_grid_[static_cast<std::size_t>(e) * lane_grid_slots_ + cell];
    const auto row = static_cast<uint32_t>(&pt - plan.tracks);
    if (g.stamp != mix_stamp_ || g.t != t || g.row != row) {
        g.stamp = mix_stamp_;
        g.t = t;
        g.row = row;
        g.have = 0;
    }
    const auto missing = static_cast<uint8_t>(want & ~g.have);
    if ((missing & (1u << kAutoVolume)) != 0) {
        g.gain = auto_gain_of_db(lane_param(plan, pt, e, kAutoVolume, t));
    }
    if ((missing & (1u << kAutoPan)) != 0) {
        track_pan_gains(e, lane_param(plan, pt, e, kAutoPan, t), plan.pan_exponent, g.pan_l,
                  g.pan_r);
    }
    g.have = static_cast<uint8_t>(g.have | missing);
    return g;
}

void Session::auto_gains(const PlaybackPlan& plan, const PlanTrack& pt, uint32_t e, int64_t t,
                         float& l, float& r) noexcept SONORA_RT {
    if (fresh_lanes_) {
        auto_gains_fresh(plan, pt, e, t, l, r);
        return;
    }
    constexpr unsigned kLanes = (1u << kAutoVolume) | (1u << kAutoPan);
    const auto flags = static_cast<uint8_t>(track_auto_[e] & kLanes);
    const LaneGrid& g = lane_grid(plan, pt, e, t, flags);
    const float level = (flags & (1u << kAutoVolume)) != 0 ? g.gain : auto_level_[e];
    if ((flags & (1u << kAutoPan)) != 0) {
        l = g.pan_l;
        r = g.pan_r;
    } else {
        track_pan_gains(e, auto_pan_[e], plan.pan_exponent, l, r);
    }
    l *= level;
    r *= level;
}

void Session::auto_gains_fresh(const PlaybackPlan& plan, const PlanTrack& pt, uint32_t e,
                               int64_t t, float& l, float& r) const noexcept SONORA_RT {
    const uint8_t flags = track_auto_[e];
    float level = auto_level_[e];
    float pan = auto_pan_[e];
    if ((flags & (1u << kAutoVolume)) != 0) {
        level = auto_gain_of_db(lane_param(plan, pt, e, kAutoVolume, t));
    }
    if ((flags & (1u << kAutoPan)) != 0) pan = lane_param(plan, pt, e, kAutoPan, t);
    // The pan law as the static fader takes it, so a flat lane plays what
    // the same fader would.
    track_pan_gains(e, pan, plan.pan_exponent, l, r);
    l *= level;
    r *= level;
}

void Session::apply_track_fader(const PlaybackPlan& plan, const PlanTrack& pt, bool stereo,
                                const float* const in[2], float* const out[2], uint32_t n,
                                uint64_t from, uint32_t lag) noexcept SONORA_RT {
    const uint32_t e = pt.engine_track;
    if (track_auto_[e] == 0) {
        apply_fader(e, stereo, in, out, n);
        return;
    }
    const auto loop_a = static_cast<int64_t>(loop_from_);
    const auto loop_b = static_cast<int64_t>(loop_to_);
    const bool looping = loop_b > loop_a;
    int64_t t = lane_frame(from, lag);
    const bool ramp = track_ramp_[e] != 0;
    const float open = track_open_[e] * track_vca_[e];
    const float inv_block = 1.0f / static_cast<float>(block_frames_);
    const float l0 = track_gain_[2 * e];
    const float r0 = track_gain_[2 * e + 1];
    const float* right_in = stereo ? in[1] : in[0];
    constexpr float kInvGrid = 1.0f / static_cast<float>(kAutoGridFrames);
    int64_t grid = -1;
    float c0l = 0.0f;
    float c0r = 0.0f;
    float c1l = 0.0f;
    float c1r = 0.0f;
    float tl = 0.0f;
    float tr = 0.0f;
    for (uint32_t i = 0; i < n; ++i) {
        const int64_t g0 = t - t % kAutoGridFrames;
        if (g0 != grid) {
            // The same function of the same frame, so reusing the far end
            // gives the bits a fresh evaluation would.
            if (g0 == grid + kAutoGridFrames) {
                c0l = c1l;
                c0r = c1r;
            } else {
                auto_gains(plan, pt, e, g0, c0l, c0r);
            }
            auto_gains(plan, pt, e, g0 + kAutoGridFrames, c1l, c1r);
            grid = g0;
        }
        const float x = static_cast<float>(t - g0) * kInvGrid;
        tl = open * (c0l + (c1l - c0l) * x);
        tr = open * (c0r + (c1r - c0r) * x);
        float gl = tl;
        float gr = tr;
        if (ramp) {
            const float a = static_cast<float>(block_done_ + i + 1) * inv_block;
            gl = l0 + (tl - l0) * a;
            gr = r0 + (tr - r0) * a;
        }
        out[0][i] = in[0][i] * gl;
        out[1][i] = right_in[i] * gr;
        if (auto_rolling_ && ++t == loop_b && looping) t = loop_a;
    }
    // Where the next callback's crossfade, if any, starts from.
    if (n != 0 && block_done_ + n == block_frames_) {
        track_target_[2 * e] = tl;
        track_target_[2 * e + 1] = tr;
    }
}

int64_t Session::lane_frame(uint64_t from, uint32_t lag) const noexcept SONORA_RT {
    // Stopped, every frame takes the lane at the playhead.
    const auto t = static_cast<int64_t>(auto_rolling_ ? from : auto_start_);
    const auto l = static_cast<int64_t>(lag);
    if (l == 0) return t;
    const auto loop_a = static_cast<int64_t>(loop_from_);
    const auto loop_b = static_cast<int64_t>(loop_to_);
    // Wrapped in an earlier callback, or earlier in this one.
    const bool wrapped = auto_wrapped_ || auto_start_ + block_done_ >= loop_to_;
    if (auto_rolling_ && loop_b > loop_a && wrapped && t >= loop_a && t < loop_b) {
        // Back across the wrap: what plays L frames after A came from the
        // end of the loop.
        const int64_t len = loop_b - loop_a;
        int64_t x = (t - loop_a - l) % len;
        if (x < 0) x += len;
        return loop_a + x;
    }
    // The first pass from the loop start: those frames were taken in
    // before A, so they play the lane before A, not the loop end's.
    return t > l ? t - l : 0;
}

uint32_t Session::newest_punch(uint32_t take) const noexcept SONORA_RT {
    uint32_t found = punch_slots_;
    for (uint32_t k = 0; k < punch_slots_; ++k) {
        if (punch_table_[k].take != take || punch_stored_[k] == 0) continue;
        if (found == punch_slots_ || punch_stored_[k] > punch_stored_[found]) found = k;
    }
    return found;
}

float Session::static_param(const PlaybackPlan& plan, uint32_t e,
                            uint32_t p) const noexcept SONORA_RT {
    // A trim with no lane returns to 0 dB, the trim of no lane.
    if (p == kAutoTrim) return 0.0f;
    const Track& t = *tracks_[e];
    float gain = 0.0f;
    float pan = 0.0f;
    if (plan.mix_serial != 0 && e < plan.track_mix_count && t.mix_serial() != plan.mix_serial) {
        gain = plan.track_mix[e].gain;
        pan = plan.track_mix[e].pan;
    } else {
        gain = t.static_gain();
        pan = t.static_pan();
    }
    return p == kAutoPan ? pan : auto_db_of_gain(gain);
}

Session::TrackMixView Session::mix_view(const PlaybackPlan& plan,
                                        std::size_t e) const noexcept SONORA_RT {
    const Track& t = *tracks_[e];
    TrackMixView v;
    if (plan.mix_serial != 0 && e < plan.track_mix_count && t.mix_serial() != plan.mix_serial) {
        const PlanTrackMix& m = plan.track_mix[e];
        v.gain = m.gain;
        v.pan = m.pan;
        v.mute = m.mute;
        v.solo = m.solo;
        v.solo_safe = m.solo_safe;
        v.armed = m.armed;
        // Read before plan_in_bounds() has judged the plan, so a value no
        // Monitor names is taken as Off rather than trusted.
        v.monitor = m.monitor <= static_cast<uint8_t>(Track::Monitor::Off)
                        ? static_cast<Track::Monitor>(m.monitor)
                        : Track::Monitor::Off;
        v.input = m.input;
        v.automation = m.automation <= static_cast<uint8_t>(Track::Automation::WriteTrim)
                           ? static_cast<Track::Automation>(m.automation)
                           : Track::Automation::Off;
        v.touched = m.touched;
        v.trim = m.trim;
        v.vca = m.vca;
        v.filters = m.filters;
        return v;
    }
    v.touched = t.touched();
    v.trim = t.trim();
    v.filters = t.filters();
    v.gain = t.gain();
    v.pan = t.pan();
    v.mute = t.muted();
    v.solo = t.soloed();
    v.solo_safe = t.solo_safe();
    v.armed = t.rec_armed();
    v.monitor = t.monitor();
    v.input = t.input();
    v.automation = t.automation();
    v.vca = t.vca_gain();
    return v;
}

void Session::follow_track_owners(const PlaybackPlan& plan) noexcept SONORA_RT {
    const auto n = static_cast<uint32_t>(tracks_.size());
    const auto owner = [&](uint32_t e) {
        return e < plan.track_mix_count ? plan.track_mix[e].track : uint64_t{0};
    };
    uint8_t* const latched = auto_moved_.get();
    uint8_t* const live = auto_moved_.get() + n;
    // Once per plan. A track still on its row is found without a scan, so a
    // plan that moves nothing costs n compares; each moved or new track
    // scans the last plan's n rows, up to n * n (16k at 128 tracks) for a
    // Load or a reversal (#262 review L1).
    for (uint32_t e = 0; e < n; ++e) {
        const uint64_t id = owner(e);
        uint32_t from = n;
        if (id == 0) {
            // A plan that names no track (or a row past the document) keeps
            // the row's state only where the last plan named none there.
            if (auto_owner_[e] == 0) from = e;
        } else if (auto_owner_[e] == id) {
            from = e;
        } else {
            for (uint32_t j = 0; j < n && from == n; ++j) {
                if (auto_owner_[j] == id) from = j;
            }
        }
        latched[e] = from < n ? auto_latched_[from] : 0;
        // Last callback's live bits too, or the track leaving a row would
        // read as a release of the one arriving on it.
        live[e] = from < n ? auto_live_[from] : 0;
        // With them the value they played, which their release returns from,
        // and a return under way: it is the track's, not the row's.
        for (uint32_t p = 0; p < kAutoParams; ++p) {
            const std::size_t k = e * kAutoParams + p;
            const std::size_t f = static_cast<std::size_t>(from) * kAutoParams + p;
            live_moved_[k] = from < n ? live_value_[f] : 0.0f;
            return_at_moved_[k] = from < n ? return_at_[f] : kNoReturn;
            return_moved_[2 * k] = from < n ? return_from_[f] : 0.0f;
            return_moved_[2 * k + 1] = from < n ? return_to_[f] : 0.0f;
        }
        snap_row_[e] = from != e ? 1 : 0;
    }
    for (uint32_t e = 0; e < n; ++e) {
        auto_latched_[e] = latched[e];
        auto_live_[e] = live[e];
        for (uint32_t p = 0; p < kAutoParams; ++p) {
            const std::size_t k = e * kAutoParams + p;
            live_value_[k] = live_moved_[k];
            return_at_[k] = return_at_moved_[k];
            return_from_[k] = return_moved_[2 * k];
            return_to_[k] = return_moved_[2 * k + 1];
        }
        auto_owner_[e] = owner(e);
    }
}

bool Session::plan_in_bounds(const PlaybackPlan& plan) noexcept SONORA_RT {
    ++bounds_pass_;
    // node_order_ has an entry per node. The builder gives every node its
    // own scratch buffer, which implies this; a plan whose nodes share
    // buffers does not, and would index past it (PR #77 RT audit L4).
    if (plan.node_count > scratch_buffers_) return false;
    if (plan.last_insert_node != kNoNode &&
        (plan.last_insert_node >= plan.node_count ||
         plan.nodes[plan.last_insert_node].kind != NodeKind::InsertChain)) {
        return false;
    }
    for (uint32_t t = 0; t < plan.track_count; ++t) {
        const PlanTrack& pt = plan.tracks[t];
        if (pt.engine_track >= tracks_.size()) return false;
        if (pt.first_segment > plan.segment_count ||
            pt.segment_count > plan.segment_count - pt.first_segment) {
            return false;
        }
        for (uint32_t k = 0; k < kAutoParams; ++k) {
            if (pt.auto_first[k] > plan.auto_point_count ||
                pt.auto_count[k] > plan.auto_point_count - pt.auto_first[k]) {
                return false;
            }
        }
    }
    // Plugin lanes (ADR-0027 §5): node_params_ has room for this many beside
    // a full ring, and lane_sent_ an entry each.
    if (plan.plugin_lane_count > max_plugin_lanes_) return false;
    for (uint32_t li = 0; li < plan.plugin_lane_count; ++li) {
        const PlanPluginLane& lane = plan.plugin_lanes[li];
        if (lane.count == 0 || lane.first > plan.auto_point_count ||
            lane.count > plan.auto_point_count - lane.first) {
            return false;
        }
    }
    // gather_params() reserves each node's count, so ranges that overlap
    // would reserve past node_params_: the counts must sum to no more than
    // the lanes there are.
    uint32_t node_lanes = 0;
    // One Master chain per plan; per bus, one AuxFader and one chain
    // (ADR-0244): each writes state of its own, a meter or a host channel.
    bool master_chain_seen = false;
    for (uint32_t ni = 0; ni < plan.node_count; ++ni) {
        const PlanNode& node = plan.nodes[ni];
        if (node.scratch_buffer >= scratch_buffers_) return false;
        if (node.plugin_lane_count != 0 &&
            (node.kind != NodeKind::InsertChain || node.first_plugin_lane > plan.plugin_lane_count ||
             node.plugin_lane_count > plan.plugin_lane_count - node.first_plugin_lane ||
             node.plugin_lane_count > plan.plugin_lane_count - node_lanes)) {
            return false;
        }
        node_lanes += node.plugin_lane_count;
        if (node.first_input_edge > plan.edge_count ||
            node.input_edge_count > plan.edge_count - node.first_input_edge) {
            return false;
        }
        switch (node.kind) {
            case NodeKind::TrackOut:
            case NodeKind::TrackSource: {
                if (node.track >= plan.track_count) return false;
                // In bounds: every plan track's engine track was checked above.
                uint64_t& seen = source_seen_[plan.tracks[node.track].engine_track];
                if (seen == bounds_pass_) return false;
                seen = bounds_pass_;
                break;
            }
            case NodeKind::TrackFader:
                if (node.track >= plan.track_count) return false;
                if (node.input_edge_count != 1) return false;
                break;
            case NodeKind::InsertChain:
                // The signal, and a keyed chain's key when its bus exists.
                // ADR-0367: one plane widened to two, nothing else; the key
                // is as wide as the chain at its keyed insert.
                if (node.out_channels > 2 || (node.out_channels != 0 && node.out_channels < node.channels)) {
                    return false;
                }
                if (node.key_channels > node_out_channels(node)) return false;
                if (node.input_edge_count != 1 && (node.input_edge_count != 2 || node.key_channels == 0)) {
                    return false;
                }
                // ADR-0244: a return's chain names an engine bus, the
                // Master's none; neither is keyed nor carries a plugin lane,
                // which gather_lanes() reads a plan track for.
                switch (node.strip) {
                    case ChainStrip::Track:
                        if (node.track >= plan.track_count) return false;
                        break;
                    case ChainStrip::Bus: {
                        if (node.track >= max_buses_) return false;
                        uint64_t& seen = aux_chain_seen_[node.track];
                        if (seen == bounds_pass_) return false;
                        seen = bounds_pass_;
                        if (node.key_channels != 0 || node.plugin_lane_count != 0) return false;
                        break;
                    }
                    case ChainStrip::Master:
                        if (master_chain_seen) return false;
                        master_chain_seen = true;
                        if (node.key_channels != 0 || node.plugin_lane_count != 0) return false;
                        break;
                    default:
                        return false;
                }
                break;
            case NodeKind::AuxSum:
                if (node.track >= max_buses_) return false;
                break;
            case NodeKind::AuxFader: {
                if (node.track >= max_buses_) return false;
                if (node.input_edge_count != 1) return false;
                uint64_t& seen = aux_fader_seen_[node.track];
                if (seen == bounds_pass_) return false;
                seen = bounds_pass_;
                break;
            }
            case NodeKind::BusSum:
            case NodeKind::HardwareOut:
                break;
            case NodeKind::PathOut:
                if (node.input_edge_count != 1) return false;
                break;
            default:
                return false;
        }
        for (uint32_t k = 0; k < node.input_edge_count; ++k) {
            const PlanEdge& edge = plan.edges[node.first_input_edge + k];
            if (edge.from_node >= plan.node_count || edge.to_node >= plan.node_count) return false;
        }
    }
    // Every edge, not only those some node lists: send_targets() walks them
    // all. A send leaves a pre-fader node, whose track says mono or stereo.
    for (uint32_t ei = 0; ei < plan.edge_count; ++ei) {
        const PlanEdge& edge = plan.edges[ei];
        if (edge.send == kNoSend) continue;
        if (edge.send >= send_states_ || edge.from_node >= plan.node_count ||
            edge.to_node >= plan.node_count) {
            return false;
        }
        const NodeKind from = plan.nodes[edge.from_node].kind;
        if (from != NodeKind::TrackSource && from != NodeKind::InsertChain &&
            from != NodeKind::AuxSum) {
            return false;
        }
    }
    return true;
}

void Session::feeds_solo(const PlaybackPlan& plan) noexcept SONORA_RT {
    std::memset(feeds_node_.get(), 0, plan.node_count);
    for (uint32_t ni = 0; ni < plan.node_count; ++ni) {
        const PlanNode& node = plan.nodes[ni];
        if (node.kind == NodeKind::AuxFader && node.track < max_buses_ && aux_solo_[node.track] != 0) {
            feeds_node_[ni] = 1;
        }
    }
    // Edges go from an earlier node to a later one, so one pass from the end
    // reaches everything upstream of a soloed return.
    for (uint32_t ni = plan.node_count; ni-- > 0;) {
        if (feeds_node_[ni] == 0) continue;
        const PlanNode& node = plan.nodes[ni];
        const bool strip = node.kind == NodeKind::TrackOut || node.kind == NodeKind::TrackSource ||
                           (node.kind == NodeKind::InsertChain && node.strip == ChainStrip::Track) ||
                           node.kind == NodeKind::TrackFader;
        if (strip) feeds_track_[plan.tracks[node.track].engine_track] = 1;
        for (uint32_t k = 0; k < node.input_edge_count; ++k) {
            feeds_node_[plan.edges[node.first_input_edge + k].from_node] = 1;
        }
    }
}

void Session::sum_edge(const PlaybackPlan& plan, const PlanEdge& edge, const float* const in[2],
                       float* const out[2], uint32_t n) noexcept SONORA_RT {
    // kNoDelayLine is past the pool too: the builder left the edge
    // undelayed, and reported it.
    if (edge.delay_frames == 0 || edge.delay_line >= delay_lines_) {
        for (uint32_t i = 0; i < n; ++i) {
            out[0][i] += in[0][i];
            out[1][i] += in[1][i];
        }
        return;
    }
    const uint32_t line = edge.delay_line;
    const uint64_t pair =
        edge_pair(plan.nodes[edge.from_node].stable_id, plan.nodes[edge.to_node].stable_id);
    // Another edge's past is in it, or this edge's with a hole where it went
    // unwritten: forget it in O(1) rather than clear 2 x max_delay samples
    // here. Pieces of one callback share its stamp.
    if (line_owner_[line] != pair || line_stamp_[line] + 1 < callbacks_) {
        line_owner_[line] = pair;
        line_filled_[line] = 0;
    }
    line_stamp_[line] = callbacks_;
    float* const ring = delay_.get() + static_cast<std::size_t>(line) * 2 * delay_len_;
    const uint32_t d = edge.delay_frames < delay_len_ ? edge.delay_frames : delay_len_ - 1;
    uint32_t pos = delay_pos_[line];
    uint32_t filled = line_filled_[line];
    for (uint32_t i = 0; i < n; ++i) {
        ring[pos] = in[0][i];
        ring[delay_len_ + pos] = in[1][i];
        if (filled < delay_len_) ++filled;
        // A frame d back that this edge never wrote is silence.
        if (filled > d) {
            const uint32_t rp = pos >= d ? pos - d : pos + delay_len_ - d;
            out[0][i] += ring[rp];
            out[1][i] += ring[delay_len_ + rp];
        }
        pos = pos + 1 == delay_len_ ? 0 : pos + 1;
    }
    delay_pos_[line] = pos;
    line_filled_[line] = filled;
}

void Session::sum_routed(const PlaybackPlan& plan, uint32_t ei, const float* const in[2],
                         float* const out[2], uint32_t n) noexcept SONORA_RT {
    const uint32_t s = edge_ramps_.fading_in(plan, ei);
    if (s == EdgeRamps::kNone) {
        sum_edge(plan, plan.edges[ei], in, out, n);
        return;
    }
    sum_faded(plan, plan.edges[ei], s, false, in, out, n);
}

void Session::sum_ghosts(const MixPass& pass, uint32_t ni, float* const out[2], uint32_t n) noexcept SONORA_RT {
    for (uint32_t k = 0; k < edge_ramps_.ghost_count(); ++k) {
        const PlanEdge& ghost = edge_ramps_.ghost_edge(k);
        if (ghost.to_node != ni) continue;
        const float* const in[2] = {node_out(pass, ghost.from_node, 0), node_out(pass, ghost.from_node, 1)};
        sum_faded(*pass.plan, ghost, edge_ramps_.ghost_strip(k), true, in, out, n);
    }
}

void Session::sum_faded(const PlaybackPlan& plan, const PlanEdge& edge, uint32_t s, bool out_fade,
                        const float* const in[2], float* const out[2], uint32_t n) noexcept SONORA_RT {
    float* const f[2] = {fade_buf_.get(), fade_buf_.get() + max_block_};
    // Before the line, not after: what is already in a line plays out as
    // it was, and two routes PDC aligns cross on the same output frame.
    for (uint32_t i = 0; i < n; ++i) {
        const float a = edge_ramps_.gain(s, i);
        const float g = out_fade ? 1.0f - a : a;
        f[0][i] = in[0][i] * g;
        f[1][i] = in[1][i] * g;
    }
    const float* const faded[2] = {f[0], f[1]};
    sum_edge(plan, edge, faded, out, n);
}

void Session::send_lane_gains(const PlaybackPlan& plan, const PlanTrack& pt, uint32_t k, int64_t t,
                              float sl_l, float sl_r, float& l, float& r) noexcept SONORA_RT {
    if (fresh_lanes_) {
        send_lane_gains_fresh(plan, pt, k, t, l, r);
        return;
    }
    const SendLane& sl = send_lane_[k];
    const LaneGrid& g = lane_grid(plan, pt, pt.engine_track, t, sl.bits);
    const float fader = (sl.bits & (1u << kAutoVolume)) != 0 ? g.gain : sl.fader;
    if ((sl.bits & (1u << kAutoPan)) != 0) {
        l = g.pan_l;
        r = g.pan_r;
    } else {
        l = sl_l;
        r = sl_r;
    }
    l *= fader;
    r *= fader;
}

void Session::send_lane_gains_fresh(const PlaybackPlan& plan, const PlanTrack& pt, uint32_t k,
                                    int64_t t, float& l, float& r) const noexcept SONORA_RT {
    const SendLane& sl = send_lane_[k];
    const uint32_t e = pt.engine_track;
    float fader = sl.fader;
    float pan = sl.pan;
    if ((sl.bits & (1u << kAutoVolume)) != 0) {
        fader = auto_gain_of_db(lane_param(plan, pt, e, kAutoVolume, t));
    }
    if ((sl.bits & (1u << kAutoPan)) != 0) pan = lane_param(plan, pt, e, kAutoPan, t);
    track_pan_gains(e, pan, plan.pan_exponent, l, r);
    l *= fader;
    r *= fader;
}

void Session::sum_send(const PlaybackPlan& plan, const PlanEdge& edge, bool mono,
                       const float* const in[2], float* const out[2], uint32_t n, uint64_t from,
                       uint32_t lag) noexcept SONORA_RT {
    const uint32_t k = edge.send;
    const float inv_block = 1.0f / static_cast<float>(block_frames_);
    const SendLane& sl = send_lane_[k];
    const uint32_t row = plan.nodes[edge.from_node].track;
    if (sl.bits != 0 && row < plan.track_count &&
        plan.tracks[row].engine_track == k / kStripSendSlots) {
        // The fader's grid and the same lane frames (apply_track_fader()),
        // so a post-fader send is the fader's curve times its level.
        const PlanTrack& pt = plan.tracks[row];
        const auto loop_a = static_cast<int64_t>(loop_from_);
        const auto loop_b = static_cast<int64_t>(loop_to_);
        const bool looping = loop_b > loop_a;
        int64_t t = lane_frame(from, lag);
        const bool ramp = sl.ramp != 0;
        const float l0 = send_gain_[2 * k];
        const float r0 = send_gain_[2 * k + 1];
        const float* right_in = mono ? in[0] : in[1];
        float* const tb[2] = {track_buf_.get(), track_buf_.get() + max_block_};
        constexpr float kInvGrid = 1.0f / static_cast<float>(kAutoGridFrames);
        float sl_l = 0.0f;
        float sl_r = 0.0f;
        if ((sl.bits & (1u << kAutoPan)) == 0) {
            track_pan_gains(pt.engine_track, sl.pan, plan.pan_exponent, sl_l, sl_r);
        }
        int64_t grid = -1;
        float c0l = 0.0f;
        float c0r = 0.0f;
        float c1l = 0.0f;
        float c1r = 0.0f;
        float tl = 0.0f;
        float tr = 0.0f;
        // By runs of frames within one grid cell and before the wrap, with
        // the members read once, since tb could alias them: at 10 sends a
        // track the per-frame loop below was most of what the lanes cost
        // once their evaluations were shared (PR #271 audit, F1). The same
        // expressions per frame; that loop stays as the test's reference.
        const bool rolling = auto_rolling_;
        const uint32_t done = block_done_;
        const float g = sl.g;
        for (uint32_t i = 0; !fresh_lanes_ && i < n;) {
            const int64_t g0 = t - t % kAutoGridFrames;
            if (g0 != grid) {
                if (g0 == grid + kAutoGridFrames) {
                    c0l = c1l;
                    c0r = c1r;
                } else {
                    send_lane_gains(plan, pt, k, g0, sl_l, sl_r, c0l, c0r);
                }
                send_lane_gains(plan, pt, k, g0 + kAutoGridFrames, sl_l, sl_r, c1l, c1r);
                grid = g0;
            }
            // Stopped, t stays put and one run takes the rest.
            uint32_t run = n - i;
            if (rolling) {
                int64_t cell = g0 + kAutoGridFrames - t;
                if (looping && t < loop_b && loop_b - t < cell) cell = loop_b - t;
                if (cell < static_cast<int64_t>(run)) run = static_cast<uint32_t>(cell);
            }
            const int64_t at = t - g0;
            const int64_t step = rolling ? 1 : 0;
            const float dl = c1l - c0l;
            const float dr = c1r - c0r;
            float* const o0 = tb[0] + i;
            float* const o1 = tb[1] + i;
            const float* const i0 = in[0] + i;
            const float* const i1 = right_in + i;
            if (ramp) {
                for (uint32_t j = 0; j < run; ++j) {
                    const float x = static_cast<float>(at + step * j) * kInvGrid;
                    const float jl = g * (c0l + dl * x);
                    const float jr = g * (c0r + dr * x);
                    const float a = static_cast<float>(done + i + j + 1) * inv_block;
                    o0[j] = i0[j] * (l0 + (jl - l0) * a);
                    o1[j] = i1[j] * (r0 + (jr - r0) * a);
                }
            } else {
                for (uint32_t j = 0; j < run; ++j) {
                    const float x = static_cast<float>(at + step * j) * kInvGrid;
                    o0[j] = i0[j] * (g * (c0l + dl * x));
                    o1[j] = i1[j] * (g * (c0r + dr * x));
                }
            }
            const float x = static_cast<float>(at + step * (run - 1)) * kInvGrid;
            tl = g * (c0l + dl * x);
            tr = g * (c0r + dr * x);
            i += run;
            if (rolling) {
                t += run;
                if (t == loop_b && looping) t = loop_a;
            }
        }
        for (uint32_t i = 0; fresh_lanes_ && i < n; ++i) {
            const int64_t g0 = t - t % kAutoGridFrames;
            if (g0 != grid) {
                if (g0 == grid + kAutoGridFrames) {
                    c0l = c1l;
                    c0r = c1r;
                } else {
                    send_lane_gains(plan, pt, k, g0, sl_l, sl_r, c0l, c0r);
                }
                send_lane_gains(plan, pt, k, g0 + kAutoGridFrames, sl_l, sl_r, c1l, c1r);
                grid = g0;
            }
            const float x = static_cast<float>(t - g0) * kInvGrid;
            tl = sl.g * (c0l + (c1l - c0l) * x);
            tr = sl.g * (c0r + (c1r - c0r) * x);
            float gl = tl;
            float gr = tr;
            if (ramp) {
                const float a = static_cast<float>(block_done_ + i + 1) * inv_block;
                gl = l0 + (tl - l0) * a;
                gr = r0 + (tr - r0) * a;
            }
            tb[0][i] = in[0][i] * gl;
            tb[1][i] = right_in[i] * gr;
            if (auto_rolling_ && ++t == loop_b && looping) t = loop_a;
        }
        // Where the next callback's crossfade, if any, starts from.
        if (n != 0 && block_done_ + n == block_frames_) {
            send_target_[2 * k] = tl;
            send_target_[2 * k + 1] = tr;
        }
        const float* const scaled[2] = {tb[0], tb[1]};
        sum_edge(plan, edge, scaled, out, n);
        return;
    }
    const float l0 = send_gain_[2 * k];
    const float r0 = send_gain_[2 * k + 1];
    const float dl = send_target_[2 * k] - l0;
    const float dr = send_target_[2 * k + 1] - r0;
    const float* right_in = mono ? in[0] : in[1];
    // track_buf_ is free here: only a TrackOut uses it, within its own node.
    float* const tb[2] = {track_buf_.get(), track_buf_.get() + max_block_};
    for (uint32_t i = 0; i < n; ++i) {
        const float a = static_cast<float>(block_done_ + i + 1) * inv_block;
        tb[0][i] = in[0][i] * (l0 + dl * a);
        tb[1][i] = right_in[i] * (r0 + dr * a);
    }
    const float* const scaled[2] = {tb[0], tb[1]};
    sum_edge(plan, edge, scaled, out, n);
}

void Session::send_targets(const PlaybackPlan& plan) noexcept SONORA_RT {
    const auto tracks_n = static_cast<uint32_t>(tracks_.size());
    for (uint32_t b = 0; b < max_buses_; ++b) {
        const AuxState& a = aux_[b];
        const float gain = a.gain.load(std::memory_order_relaxed);
        const float pan = a.pan.load(std::memory_order_relaxed);
        const bool open = !a.mute.load(std::memory_order_relaxed);
        float l = 0.0f;
        float r = 0.0f;
        pan_gains(pan, true, plan.pan_exponent, l, r);
        aux_open_[b] = open ? 1.0f : 0.0f;
        aux_level_[b] = gain;
        aux_pan_[b] = pan;
        aux_target_[2 * b] = open ? gain * l : 0.0f;
        aux_target_[2 * b + 1] = open ? gain * r : 0.0f;
    }
    for (uint32_t ni = 0; ni < plan.node_count; ++ni) {
        const PlanNode& node = plan.nodes[ni];
        if (node.kind != NodeKind::AuxFader) continue;
        const uint32_t b = node.track;
        if (aux_stamp_[b] + 1 < callbacks_) {
            aux_gain_[2 * b] = 0.0f;
            aux_gain_[2 * b + 1] = 0.0f;
        }
        aux_stamp_[b] = callbacks_;
    }
    for (uint32_t ei = 0; ei < plan.edge_count; ++ei) {
        const uint32_t k = plan.edges[ei].send;
        if (k == kNoSend) continue;
        const uint32_t dest = plan.nodes[plan.edges[ei].to_node].stable_id;
        const uint32_t strip = k / kStripSendSlots;
        float level = 0.0f;
        float own_pan = 0.0f;
        bool follow = true;
        bool mute = false;
        bool pre = false;
        // A track's sends are keyed by its row: while the track lags a plan
        // that moved it, the plan holds them (ADR-0023 section 4).
        if (strip < tracks_n && plan.mix_serial != 0 && k < plan.send_mix_count &&
            tracks_[strip]->mix_serial() != plan.mix_serial) {
            const PlanSendMix& m = plan.send_mix[k];
            level = m.level;
            own_pan = m.pan;
            follow = m.follow_pan;
            mute = m.mute;
            pre = m.pre;
        } else {
            const SendState& s = sends_[k];
            level = s.level.load(std::memory_order_relaxed);
            own_pan = s.pan.load(std::memory_order_relaxed);
            follow = s.follow_pan.load(std::memory_order_relaxed);
            mute = s.mute.load(std::memory_order_relaxed);
            pre = s.pre.load(std::memory_order_relaxed);
        }
        float open = 0.0f;
        float fader = 0.0f;
        float strip_pan = 0.0f;
        float vca = 1.0f;
        bool stereo = true;
        if (strip < tracks_n) {
            open = track_open_[strip];
            vca = track_vca_[strip];
            fader = track_level_[strip];
            strip_pan = track_pan_[strip];
            stereo = pans_stereo(strip);
        } else {
            const uint32_t b = strip - tracks_n;
            open = aux_open_[b];
            fader = aux_level_[b];
            strip_pan = aux_pan_[b];
        }
        // Pre-fader is post-insert and pre-pan, and still silenced by its
        // strip's mute, as Pro Tools' default (ADR-0022 §6).
        const float g = mute ? 0.0f : level * open * (pre ? 1.0f : fader * vca);
        float l = 0.0f;
        float r = 0.0f;
        pan_gains(follow ? strip_pan : own_pan, stereo, plan.pan_exponent, l, r);
        if (strip < tracks_n) {
            l *= wide_trim(strip, plan.pan_exponent);
            r *= wide_trim(strip, plan.pan_exponent);
        }
        send_target_[2 * k] = g * l;
        send_target_[2 * k + 1] = g * r;
        const bool fresh = send_stamp_[k] + 1 < callbacks_ || send_dest_[k] != dest;
        if (fresh) {
            send_gain_[2 * k] = 0.0f;
            send_gain_[2 * k + 1] = 0.0f;
        }
        send_stamp_[k] = callbacks_;
        send_dest_[k] = dest;
        // What of the send follows its track's lanes (ADR-0027 §8): the
        // fader unless pre-fader, the pan if it follows the track's.
        // track_level_ and track_pan_ hold the lane's value at the
        // callback's start where one plays, the static value elsewhere.
        const uint8_t flags = strip < tracks_n ? track_auto_[strip] : 0;
        uint8_t bits = 0;
        if (!pre) bits |= static_cast<uint8_t>(flags & (1u << kAutoVolume));
        if (follow) bits |= static_cast<uint8_t>(flags & (1u << kAutoPan));
        SendLane next;
        next.g = mute ? 0.0f : level * open * (pre ? 1.0f : vca);
        next.fader = (bits & (1u << kAutoVolume)) != 0 ? 0.0f : (pre ? 1.0f : fader);
        next.pan = (bits & (1u << kAutoPan)) != 0 ? 0.0f : (follow ? strip_pan : own_pan);
        next.bits = bits;
        SendLane& sl = send_lane_[k];
        // As the fader's crossfade: whatever of it changed but the lanes,
        // or the fader's own reasons (a jump, the lanes starting).
        const bool changed = fresh || next.g != sl.g || next.fader != sl.fader ||
                             next.pan != sl.pan || bits != sl.bits ||
                             (bits != 0 && track_ramp_[strip] != 0);
        const bool snapped = snap_mix_ && strip < tracks_n && snap_row_[strip] != 0;
        next.ramp = changed && !snapped ? 1 : 0;
        sl = next;
    }
}

// The segments under [from, from + n), found from a cursor that only moves
// forward while rolling; reset by binary search after a locate, a new plan
// or a jump in the playhead.
uint64_t Session::loop_frame(uint64_t playhead, uint64_t off) const noexcept SONORA_RT {
    const uint64_t f = playhead + off;
    if (loop_to_ <= loop_from_ || f < loop_to_) return f;
    return loop_from_ + (f - loop_to_) % (loop_to_ - loop_from_);
}

void Session::render_track(const PlaybackPlan& plan, uint32_t plan_track, uint64_t from,
                           uint32_t n, float* const out[2]) noexcept SONORA_RT {
    // Split where the playhead wraps: the cursor reseeks at A by
    // itself, since the span after the wrap does not start where it ended.
    uint64_t at = from;
    for (uint32_t done = 0; done < n;) {
        uint32_t span = n - done;
        if (loop_to_ > loop_from_ && at < loop_to_ && at + span > loop_to_) {
            span = static_cast<uint32_t>(loop_to_ - at);
        }
        float* const part[2] = {out[0] + done, out[1] + done};
        render_span(plan, plan_track, at, span, part);
        done += span;
        at += span;
        if (loop_to_ > loop_from_ && at == loop_to_) at = loop_from_;
    }
}

void Session::render_playback(const PlaybackPlan& plan, uint32_t plan_track, uint64_t from,
                              uint32_t n, float* const out[2]) noexcept SONORA_RT {
    if (!vs_on_) {
        render_track(plan, plan_track, from, n, out);
        return;
    }
    float* const src[2] = {vs_buf_.get(), vs_buf_.get() + max_block_};
    const double last = vs_phase_ + static_cast<double>(n - 1) * vs_ratio_;
    render_track(plan, plan_track, from, static_cast<uint32_t>(last) + 2, src);
    for (int ch = 0; ch < 2; ++ch) {
        for (uint32_t i = 0; i < n; ++i) {
            const double p = vs_phase_ + static_cast<double>(i) * vs_ratio_;
            const auto k = static_cast<uint32_t>(p);
            const auto frac = static_cast<float>(p - k);
            out[ch][i] = src[ch][k] + (src[ch][k + 1] - src[ch][k]) * frac;
        }
    }
}

void Session::render_span(const PlaybackPlan& plan, uint32_t plan_track, uint64_t from,
                          uint32_t n, float* const out[2]) noexcept SONORA_RT {
    std::memset(out[0], 0, n * sizeof(float));
    std::memset(out[1], 0, n * sizeof(float));
    const PlanTrack& pt = plan.tracks[plan_track];
    const PlanSegment* segs = plan.segments + pt.first_segment;
    const uint32_t count = pt.segment_count;
    const auto t0 = static_cast<int64_t>(from);
    const int64_t t1 = t0 + n;
    uint32_t& c = cursor_[plan_track];
    if (reseek_ || cursor_frame_[plan_track] != from) {
        // Segment ends never decrease along a track, crossfades included.
        uint32_t lo = 0;
        uint32_t hi = count;
        while (lo < hi) {
            const uint32_t mid = lo + (hi - lo) / 2;
            if (segs[mid].end <= t0) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        c = lo;
    }
    if (c > count) c = count;
    for (uint32_t i = c; i < count && segs[i].start < t1; ++i) {
        render_segment(plan, segs[i], from, n, out);
    }
    while (c < count && segs[c].end <= t1) ++c;
    cursor_frame_[plan_track] = static_cast<uint64_t>(t1);
}

void Session::render_segment(const PlaybackPlan& plan, const PlanSegment& seg, uint64_t from,
                             uint32_t n, float* const out[2]) noexcept SONORA_RT {
    const auto t0 = static_cast<int64_t>(from);
    const int64_t a = seg.start > t0 ? seg.start : t0;
    const int64_t b = seg.end < t0 + n ? seg.end : t0 + n;
    if (a >= b) return;
    const int64_t chunk = plan.chunk_frames;
    const uint32_t channels = seg.channels < 2 ? seg.channels : 2;
    for (uint32_t ch = 0; ch < channels; ++ch) {
        float* const dst = out[ch];
        int64_t t = a;
        while (t < b) {
            const int64_t src = seg.source_offset + (t - seg.start);
            const int64_t k = src / chunk;
            const int64_t within = src - k * chunk;
            const int64_t run = b - t < chunk - within ? b - t : chunk - within;
            const uint32_t slot = chunk_slot_of(seg, ch, static_cast<uint64_t>(k));
            const uint32_t buf = slot == kNoChunk ? kNoChunk : load_chunk_slot(plan, slot);
            if (buf == kNoChunk) {
                // Silence, already there, and counted: never a wait.
                misses_.fetch_add(1, std::memory_order_relaxed);
            } else {
                const float* data = reader_->chunk_data(buf) + within;
                const bool faded = t < seg.fade_in_end || t + run > seg.fade_out_start;
                float* d = dst + (t - t0);
                if (seg.gain_count > 0) {
                    add_with_gain_line(plan.auto_points + seg.gain_first, seg.gain_count, seg, t,
                                       run, faded, data, d);
                } else if (!faded && seg.gain == 1.0f) {
                    for (int64_t i = 0; i < run; ++i) d[i] += data[i];
                } else if (!faded) {
                    for (int64_t i = 0; i < run; ++i) d[i] += data[i] * seg.gain;
                } else {
                    for (int64_t i = 0; i < run; ++i) d[i] += data[i] * segment_gain(seg, t + i);
                }
            }
            t += run;
        }
    }
}

}  // namespace sonora
