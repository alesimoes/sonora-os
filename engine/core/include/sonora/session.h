// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "sonora/automation_write.h"
#include "sonora/click.h"
#include "sonora/disk_reader.h"
#include "sonora/disk_thread.h"
#include "sonora/edge_ramp.h"
#include "sonora/dsp/meter.h"
#include "sonora/dsp/track_filter_bank.h"
#include "sonora/dsp/track_input_stage.h"
#include "sonora/fade_curve.h"
#include "sonora/graph_schedule.h"
#include "sonora/chain_runner.h"
#include "sonora/latency_probe.h"
#include "sonora/loop_preview_voice.h"
#include "sonora/master_tap.h"
#include "sonora/direct_monitor.h"
#include "sonora/balance_tap.h"
#include "sonora/monitor_section.h"
#include "sonora/monitor_tap.h"
#include "sonora/track_tap.h"
#include "sonora/plan_exchange.h"
#include "sonora/process_callback.h"
#include "sonora/ringbuffer.h"
#include "sonora/rt.h"
#include "sonora/strip_automation.h"
#include "sonora/track.h"
#include "sonora/transport.h"

namespace sonora {

class GraphWorkerPool;
class DevicePad;

// The playback path's fixed maxima and cache sizing (ADR-0009 §4.3, §4.5).
// Everything here is allocated when the session is created; a plan that
// needs more is refused by the builder, naming the limit.
// 2 ms: long enough that a step is no click, short enough that an attack
// just after a cut keeps its edge.
constexpr uint32_t default_declick_frames(uint32_t sample_rate) { return sample_rate / 500; }

struct PlaybackConfig {
    // ADR-0009 Unverified 1 settles both; placeholders until then.
    uint32_t chunk_frames = 16384;
    double window_seconds = 4.0;
    // 0: two plans' windows for every track channel, each at the playhead
    // and at a loop's start (DiskReader::hold_loop()), plus a margin. While
    // a new loop range waits for its start the playing plan holds a third,
    // the old start, which the pending plan's share covers when no edit is
    // pending; with one, the change waits for the swap.
    uint32_t pool_chunks = 0;
    // Every take file a run registers; an entry holds no descriptor (the
    // reader opens a bounded few), so this is memory only. 1024 was within
    // reach of one owner session of hundreds of takes.
    uint32_t max_sources = 16384;
    uint32_t max_segments = 65536;          // per plan
    uint32_t max_chunk_slots = 1u << 20;    // per plan
    // A larger block is mixed in pieces of this size.
    uint32_t max_block_frames = 1024;
    // Plugin delay compensation (ADR-0012 §7.3): the most one edge is
    // delayed, and the most edges one plan delays (auditor L3). 0 frames
    // allocates no delay line. The pool is never larger than the most edges
    // a plan of this graph can delay: one per track and per bus return into
    // the bus, and one per send. Not sized for every send: at 16384 frames a
    // line is 128 KiB, and 18 tracks with 32 buses could ask for 550. The
    // bus's own edges are served first (compensate()), and 18 + 32 fit in
    // 128 with lines to spare for the sends; a send left without one plays
    // early and is counted in undelayed_edges (test_sends). These defaults
    // size a test session; the engine and the bounce use pdc_limits.h, a
    // line for every track and return (2026-12-08).
    uint32_t max_delay_frames = 16384;
    uint32_t max_delayed_edges = 128;
    // Per-device alignment (ADR-0289 §3): the input and output channels a
    // DevicePad can delay, by up to max_device_pad_frames each. 0: one
    // device, nothing allocated, every block passed through.
    uint32_t device_pad_inputs = 0;
    uint32_t device_pad_outputs = 0;
    uint32_t max_device_pad_frames = 0;
    // Aux buses a plan may carry (ADR-0022 §8). Sizes the scratch buffers
    // and the send and return state; a plan with more is refused.
    uint32_t max_buses = 32;
    uint32_t command_capacity = 64;
    // Plugin parameter changes queued for the audio thread (ADR-0012 §5.1),
    // in a ring of their own so a knob drag never holds a locate back. The
    // ring is drained every callback, so this bounds what can be posted in
    // one period, across every chain.
    uint32_t plugin_param_capacity = 256;
    // Parameter stores a plan may name: engine/plugin_client's
    // ClientConfig::max_stores. Sizes the store-to-node index the audio
    // thread builds when it adopts a plan (#68 RT audit N1).
    uint32_t max_param_stores = 256;
    // Plugin parameter lanes a plan may carry, over every chain (ADR-0027
    // §5). Sizes what one callback can hand the chains beside the posted
    // changes; a plan with more is refused.
    uint32_t max_plugin_lanes = 1024;
    // Punched takes started (start_punch()) faster than the audio thread
    // drains them: one more is refused, never waited on.
    uint32_t punch_capacity = 8;
    // How long a change of a track's monitor source takes (input to
    // playback and back, a mode switched, a take started or punched out on
    // the fly): a ramp from the frame it takes effect, never a step at a
    // block boundary, which clicks. A punch's own crossfade replaces it at
    // the punch points (PunchRange). 0 switches at once.
    uint32_t monitor_ramp_frames = 64;
    // How long the plan smooths a clip edge that is a hard cut (ADR-0386).
    // engine/control applies it as it builds a plan; the audio thread only
    // meets the fades. 0: none, so a test hears the document sample for
    // sample. The engine sets default_declick_frames().
    uint32_t declick_frames = 0;
    // The pan law of the plan the session starts with, before engine/control
    // publishes one: session-format.md's default. A different law in the
    // first published plan would be heard as a ramp in its first block.
    float pan_law_db = -3.0f;
    // ADR-0063: threads that run parallel-safe mix nodes beside the audio
    // thread. 0 is the serial walk, today's output, until the bare-metal
    // measurement settles a default (Unverified 1).
    uint32_t graph_workers = 0;
    // SCHED_FIFO priority of the workers, one below the audio thread's
    // (§5); 0 keeps the creating thread's policy.
    int graph_worker_priority = 0;
    float graph_deadline_fraction = kGraphDeadlineFraction;
};

// A sample-accurate event for the audio thread, drained at block start
// (ADR-0007 §2). Trivial, so the ring can hold it as bytes.
struct RtCommand {
    // Append-only.
    enum class Kind : uint32_t { None = 0, Locate = 1, PluginParam = 2, Loop = 3 };
    Kind kind;
    uint64_t frame;  // Locate; Loop: A
    uint64_t to;     // Loop: B
    // PluginParam: the chain's parameter store (the index its plan node
    // carries), the instance in the chain, the dense parameter index or
    // plugin::kBypassParam, and the format-native value (ADR-0012 §5.2).
    // `epoch`: the plan whose `store` the change was posted for (PR #77 RT
    // audit M1).
    uint64_t epoch;
    uint32_t store;
    uint32_t instance;
    uint32_t param;
    float value;
};

// Where a take records and where Auto monitoring hears it, in timeline
// frames, sample-accurate inside a block (timeline-model.md, "Punch in"):
// capture over [capture_from, capture_to), the punch range [A, B) plus its
// handles; an armed Auto track switches from playback to its input at A
// (monitor_in) and back at B (monitor_out), each a crossfade of `crossfade`
// frames and `shape`, centred on the point: the crossfade the take will be
// placed with, so what is heard while punching is what plays back after.
// A crossfade of 0 is never a cut: it gets PlaybackConfig::
// monitor_ramp_frames, centred on each point the same way.
struct PunchRange {
    static constexpr uint64_t kOpenEnd = ~uint64_t{0};
    uint64_t capture_from = 0;
    uint64_t capture_to = kOpenEnd;
    uint64_t monitor_in = 0;
    uint64_t monitor_out = kOpenEnd;
    uint32_t crossfade = 0;
    FadeCurve shape = FadeCurve::Linear;
    // Pre-roll: where a take started with the transport stopped is located
    // first, A less the pre-roll. engine/control's to act on; the session
    // does not locate.
    uint64_t start = 0;
    // Post-roll: the roll end start_punch() sets (set_roll_end()), B plus
    // the post-roll. kOpenEnd rolls on after the punch-out.
    uint64_t roll_end = kOpenEnd;
};

// A loop take (ADR-0016 §1, §2): it records from `start`, A less the
// pre-roll, through every wrap of the playhead from B back to A, until it
// is stopped. In timeline frames.
struct LoopRange {
    uint64_t from = 0;   // A
    uint64_t to = 0;     // B
    uint64_t start = 0;  // at most A
    // The input latency L in frames: a wrap's boundary record counts the
    // capture to the sample that lines up with A, which arrives L frames
    // after the playhead wraps (C7). The session's input_latency() (ADR-0019).
    uint32_t latency = 0;
    // The pass handle H: B - A shorter than this is refused (C4).
    uint32_t handle = 0;
};

// A take file's bext Description (session-format.md, "BWF metadata, both
// ways"): "sonora take=<n> track=<id> punch=<A>-<B> id=<session id>
// session=<name>", with " track=<id>" left out when `track_id` is 0,
// " punch=<A>-<B>", the monitored range, only for a punch, and " id=..."
// only when `session_id` is not empty. A loop take says " loop=<A>-<B>" in
// its place (ADR-0016 §4). The name is last and is the rest of
// the field, because a name may hold spaces and "=": "Demo punch=0-48000"
// must not read as a punch. At most 255 bytes, so the field keeps its NUL;
// a name that does not fit is cut on a UTF-8 character boundary.
std::string take_description(int take, uint64_t track_id, const std::string& session,
                             const PunchRange* punch, const LoopRange* loop = nullptr,
                             const std::string& session_id = {}, uint32_t latency = 0);
// The loop range a Description written by take_description() gives, read
// from before its " session=", so a session name cannot fake one. False
// when it is not a loop take's.
bool loop_of_description(const std::string& description, uint64_t& from, uint64_t& to);

// Everything a Description written by take_description() says: what places
// a take recovery finds unplaced (session-format.md, "Crash recovery").
struct TakeDescription {
    int take = 0;
    uint64_t track_id = 0;   // 0 when the field is left out
    bool punched = false;
    bool looped = false;
    uint64_t from = 0;       // the punch or loop range [from, to)
    uint64_t to = 0;
    // The round-trip L its file was captured with (ADR-0019), so recovery
    // can say the file is already compensated; 0 when the field is left
    // out, as it is for L = 0 and for a take written before it.
    uint32_t latency = 0;
    std::string session_id;  // empty for a take written before session ids
    std::string session;
};
// Fields are read from before " session=", one word at a time, and the
// name is the rest. False, `out` unspecified, for anything
// take_description() could not have written: another program's text, a
// field it does not write, an empty range, both a punch and a loop.
bool parse_take_description(const std::string& description, TakeDescription& out);

struct SessionConfig {
    std::string name = "Untitled";
    // The folder the session starts in; Session::folder() is the one in use.
    std::string dir;
    uint32_t sample_rate = 48000;
    // The engine's track capacity, fixed for the session's life (ADR-0271):
    // a document track plays and records on the engine track at its
    // position, so a session or New Tracks past this many cannot play.
    // Idle engine tracks cost the callback a few scalar stores each. The
    // engine starts at 256 (--max-tracks); 8 here keeps tests and offline
    // sessions small.
    int track_count = 8;
    // The tracks an engine_document() starts with: one per capture channel
    // found at start, or --tracks N. 0 or more than track_count: all of them.
    int initial_tracks = 0;
    int document_tracks() const {
        return initial_tracks > 0 && initial_tracks < track_count ? initial_tracks : track_count;
    }
    // Loudness (BS.1770) and true-peak on every track's meter, not only the
    // master's. Built with the session either way; off, a track meter is
    // peak only and costs almost nothing in the callback.
    bool track_loudness = false;
    uint16_t channels_per_track = 1;
    WavWriter::Format format = WavWriter::Format::Int24;
    // Seconds of headroom in each capture ring before an overrun is possible.
    double ring_seconds = 4.0;
    // Capture boundary records the disk thread may fall behind by. 0: eight
    // per track, at least 64, plus the Wrap records a loop take pushes
    // while the disk thread stalls for disk_stall_seconds. A full ring is an
    // overrun, never a wait.
    uint32_t boundary_records = 0;
    // The longest the disk thread is assumed to stop draining (one sync on
    // a slow stick). The shortest loop is one max_block_frames block, so a
    // loop take pushes at most one Wrap per track per block: the ring holds
    // that many for this long. 0.5 s is a placeholder until ADR-0009
    // Unverified 8 measures the sync.
    double disk_stall_seconds = 0.5;
    // How often the disk thread checkpoints every open take: header patched
    // to the frames written, data synced (WavWriter::checkpoint()). With the
    // capture ring's depth this is the stated loss window per track at a
    // power cut (session-format.md, "Crash recovery"). 2 s is the spec's
    // placeholder until the sync's cost on a stick is measured (ADR-0009
    // Unverified 8).
    double sync_seconds = 2.0;
    // The passes a loop take places (ADR-0016 O2). The take records on past
    // it; the wrap list each closed file carries is sized to it here, and
    // the wraps after it are on disk only.
    uint32_t loop_pass_cap = 99;
    // AutoMatch (ADR-0027 §8): how long a released Touch parameter glides
    // back, clamped to [kMinTouchReturnMs, kMaxTouchReturnMs]. An engine
    // preference, as in Pro Tools, not a session setting; 250 ms is Pro
    // Tools' default.
    static constexpr uint32_t kMinTouchReturnMs = 10;
    static constexpr uint32_t kMaxTouchReturnMs = 5000;
    uint32_t touch_return_ms = 250;
    PlaybackConfig playback;
    // Tests only: runs the mix's levels instead of the scheduler
    // playback.graph_workers would make (graph_schedule_fake.h injects
    // stalls). Not owned; it must outlive the session.
    GraphScheduler* graph_scheduler = nullptr;
};

// Owns the tracks, the transport and the disk thread. The audio backend calls
// process() from its own real-time thread, through ProcessCallback; it never
// sees Session itself. Final because the base has no virtual destructor.
class Session final : public backend::ProcessCallback {
public:
    // The highest take number a session writes. Four digits is far more
    // takes than a session holds, and a bound is what lets the folder scan
    // ignore a stray "Audio 1_20261012.wav" instead of numbering after it.
    static constexpr int kMaxTake = 9999;

    // Throws std::runtime_error, with the reason, when the graph workers
    // PlaybackConfig::graph_workers asks for cannot start (ADR-0063 §6: a
    // session never falls back to serial behind the operator's back).
    explicit Session(SessionConfig cfg);
    // With the chain runner injected at construction, as set_insert_chains()
    // right after would: the offline bounce builds its session around a
    // render runner (ADR-0305), the live engine keeps installing its own
    // later. Not owned; same lifetime rule as set_insert_chains().
    Session(SessionConfig cfg, ChainRunner* chains);
    ~Session();

    bool create_dirs();

    // One more than the highest take number among the files in the session's
    // audio folder that are named exactly as start_recording() names them
    // for any track the session could have -- "Audio 12_05.wav" counts even
    // when the session is reopened with 8 tracks -- so a take is never
    // numbered like one already on disk and no stray file can push the
    // count. Can return kMaxTake + 1, which start_recording() refuses with
    // a reason.
    // Reads the directory: never call it from the audio thread.
    int next_free_take() const;

    // Opens a file per armed track and records into it, from the start of
    // the audio thread's next block. Stopped, the transport starts rolling;
    // rolling, the take starts where it is (punch in on the fly); during a
    // take, that take ends and this one starts on the same frame, with no
    // frame lost or repeated between them. The take's origin (its files'
    // TimeReference) is the timeline frame of its first recorded sample,
    // which only the audio thread knows, and reaches the files through the
    // disk thread. All or nothing: if any armed track's file cannot be
    // created -- above all because it already exists -- nothing is
    // recorded, the files this call created are removed, and `error`, if
    // given, says which file and why.
    bool start_recording(int take_number, std::string* error = nullptr);
    // start_recording(), recording only inside `range`: the take's files
    // are opened now, when the punch is armed, and the audio thread opens
    // and closes each track's capture window at the range's frames. Past
    // capture_to the files close while the transport rolls on, still
    // Recording, until follow_punch_out(), punch_out() or stop() ends the
    // take; closed_takes() reports it then. A range wholly behind the
    // take's first block closes the files at once, empty. Refused, with nothing opened, when the range is empty,
    // when its monitored part [monitor_in, monitor_out) is not inside what
    // it captures, or when that monitored part ends at or before the
    // playhead: past monitor_out only handle is left, which is placed
    // nowhere (add_closed_take()). A capture_from
    // already passed records from the audio thread's next block.
    bool start_punch(int take_number, const PunchRange& range, std::string* error = nullptr);
    // start_recording(), as a loop take (ADR-0016): the take records from
    // loop.start, located there first wherever the playhead is, and the
    // audio thread wraps the playhead from B to A until stop(), marking
    // each wrap in band on every armed track. Each file gets a wrap list
    // next to it (WrapSidecar). Refused, with nothing opened, during a
    // take, for an empty range, a start after A, or a loop shorter than
    // its handle or than one block (PlaybackConfig::max_block_frames), so
    // no callback within that bound holds two wraps.
    bool start_loop(int take_number, const LoopRange& loop, std::string* error = nullptr);
    // Ends the running take and leaves the transport rolling (punch out on
    // the fly). The audio thread ends it at its next block; the disk thread
    // closes its files after that, and closed_takes() reports it. False if
    // no take is running.
    bool punch_out();
    // Ends the running punched take as punch_out() does once the audio
    // thread has recorded it up to capture_to, or found its range already
    // behind its first block: its files are closed in band, and a transport
    // left in Recording would show a take while nothing records (Pro Tools'
    // record button drops out at the punch-out). True if it ended it.
    // Control thread, every turn.
    bool follow_punch_out();
    // Stops the transport and closes every open file, waiting for the
    // callback in flight, if any, to finish first. Returns false if the
    // newest take failed on any track -- the one it ends, or the one last
    // punched out while rolling; a disk error, or the file reaching the
    // 4 GB WAV limit -- and `error`, if given, says which file and why. An
    // earlier take's failure is not repeated: closed_takes() reported it,
    // and a later take started since. The files are closed either way, and one that reached
    // the limit is valid up to its last whole frame. Leaves the disk thread
    // stopped; disk().start() before the next take.
    bool stop(std::string* error = nullptr);

    // A take whose files are all closed, each with the length it has on
    // disk ("take closed, length N").
    struct ClosedTake {
        int take = 0;
        std::vector<DiskThread::ClosedFile> files;
        // Started by start_punch(), with this range: it is placed over
        // [monitor_in, monitor_out) only, not over all it captured.
        bool punched = false;
        PunchRange punch;
        // Started by start_loop(), with this range; each file's wraps are
        // in DiskThread::ClosedFile::wraps.
        bool looped = false;
        LoopRange loop;
        // The wraps the audio thread made in it, whatever reached the files:
        // a file's list shorter than this, or holding a lost wrap, lost
        // records to a full boundary ring (ADR-0016 §5).
        uint32_t loop_wraps = 0;
        // The frame its first block recorded from (take_origin()), or
        // kNoOrigin if it ended before the audio thread ran a block of it.
        // With no frame in any file, what says why nothing was captured.
        uint64_t origin = kNoOrigin;
        // The playhead when the control thread ended it, read before the
        // transport left Recording, so no block it counts went unrecorded:
        // past capture_from with no frame captured is an overrun, not an
        // early stop. kNoOrigin until it ends.
        uint64_t end = kNoOrigin;
        // The round trip its files were compensated by (ADR-0019 §2): a
        // plain or punched take captured this much later on the playhead
        // than the timeline frames its files are labelled with. A loop
        // take's is loop.latency, applied to its wraps instead, and this
        // says the same.
        uint32_t latency = 0;
    };
    // The takes closed since the last call, oldest first: by stop(), or by
    // the disk thread after punch_out() or a take started over it. Control
    // thread. With the disk thread not running, drains on this thread.
    std::vector<ClosedTake> closed_takes();
    // The take being recorded, as the control thread last set it; 0 if none.
    int recording_take() const { return recording_take_; }
    // Whether any take's files are still open or not yet collected by
    // closed_takes(): the running take, and one punched out or started
    // over whose close the disk thread has not reported. Control thread.
    bool takes_closing() const { return !closing_.empty(); }
    // A take other than the running one whose files are not all in yet (a
    // punch-out, a take started over): its number, or 0. Its files are
    // placed on the tracks by row, so nothing may move until it is in
    // (ADR-0023 §5). Control thread.
    int closing_take() const;
    // Whether that take was started by start_loop(). Control thread.
    bool loop_take_running() const { return recording_take_ != 0 && loop_running_; }
    // Empty, or which file of the newest take failed and why, in the words
    // stop() will use: the running take's, or, after a punch-out, the take
    // just ended, until the next take starts (ADR-0007: the next clean take
    // clears the alert). Writing stops at the failure, so the operator is
    // told now rather than when the transport stops. Control thread;
    // allocates.
    std::string take_failure() const;

    // Transport while not recording. play() rolls from the playhead;
    // stop_playback() stops a roll and leaves a take alone (stop() ends
    // one). Control thread.
    void play();
    void stop_playback();

    // Varispeed (ADR-0033): a roll plays `ratio` times as fast, pitch
    // following, as tape does. Linear interpolation between source frames.
    // Refused, changing nothing, outside [kMinVarispeed, kMaxVarispeed] or
    // when not finite. Applies to a plain roll only: a take, a playback loop
    // and a post-roll play at 1.0. 1.0 on every session open. Control thread.
    static constexpr float kMinVarispeed = 0.5f;
    static constexpr float kMaxVarispeed = 2.0f;
    bool set_varispeed(float ratio, std::string* error = nullptr);
    float varispeed() const { return varispeed_.load(std::memory_order_relaxed); }

    // Post-roll: a roll stops at `frame`. The audio thread plays the frames
    // before it, silences the rest of that block's playback, leaves the
    // playhead on it (or where it is, if already past) and stops the
    // transport, then clears the end. Only a roll: a take is never stopped
    // by it, and once its punch-out leaves the transport rolling past the
    // end, the next block stops it. Ignored while a loop wraps (ADR-0016:
    // post-roll does not apply while looping). start_punch() sets the
    // range's roll_end; start_recording() and start_loop() clear it.
    // Control thread.
    static constexpr uint64_t kNoRollEnd = ~uint64_t{0};
    void set_roll_end(uint64_t frame) { roll_end_.store(frame, std::memory_order_release); }
    uint64_t roll_end() const { return roll_end_.load(std::memory_order_acquire); }

    // The round trip L in frames, from a sample the callback writes to the
    // sample it reads back (ADR-0019): the input sample that lines up with
    // timeline frame t arrives at playhead t + L. A plain or punched take
    // captures its timeline range L frames later on the playhead and labels
    // its files with the frames they line up with, so its TimeReference is
    // P0 - L (session-format.md); a loop take counts its wraps with it
    // (ADR-0016 §2). Monitoring is not moved by it. The audio thread reads
    // it at a take's first block. Refused, changing nothing, during a take
    // and above one second. Control thread.
    bool set_input_latency(uint32_t frames, std::string* error = nullptr);
    uint32_t input_latency() const { return input_latency_.load(std::memory_order_relaxed); }
    // Measures L through a cable from an output to an input; the session
    // runs it at the end of every callback (latency_probe.h). The result is
    // not applied: the caller decides, and set_input_latency() does it.
    LatencyProbe& latency_probe() { return *probe_; }
    // The click and the count-off (ADR-0020). A take started with the
    // transport stopped counts off first while Click::count_off() is on.
    Click& click() { return *click_; }

    // Queues a locate for the audio thread, which applies it at the start of
    // a block. False if the queue is full. engine/control sends it only once
    // the target's window is resident (ADR-0009 §4.4).
    bool post_locate(uint64_t frame);

    // The playback loop (engine.transport.loop): rolling and not recording,
    // a block that starts before B wraps the playhead from B to A at the
    // sample; one that starts at or past B plays on. [0, 0) clears it. The
    // range reaches the audio thread only once the reader has its start
    // resident (pump_loop(), ADR-0009 §4.4); until then the range sent last
    // plays on, still held. Refused, leaving the loop as it was, for a range
    // shorter than one block (PlaybackConfig::max_block_frames), so no
    // callback within that bound wraps twice. A take is one contiguous span
    // and does not wrap at it; a loop take wraps at its own range. A range
    // set during any take is held and sent when it ends. Control thread.
    bool set_loop(uint64_t from, uint64_t to, std::string* error = nullptr);
    // Sends the range set_loop() set last once its start is resident; a
    // full queue leaves it for the next call. Control thread, every turn.
    void pump_loop();
    // Whether that range is not sent yet.
    bool loop_pending() const { return !(loop_wanted_ == loop_sent_); }

    // Queues a plugin parameter change for the audio thread (ADR-0012
    // §5.1), for the plan published with `epoch`, whose node names `store`.
    // At the start of the next callback that runs chains under that plan it
    // is handed, at offset 0 and in the order posted, to that InsertChain
    // node, which keeps it in the store and tags it with the block it
    // submits. A callback that runs no chain (zero frames, another size,
    // mixed in pieces, no chain in the plan, no runner) leaves it queued,
    // and so does one still on an earlier plan than `epoch` (published,
    // not yet adopted). Dropped and counted in plugin_params_dropped(),
    // never handed to another plan's node: one posted for a plan the audio
    // thread has since replaced, whose store may now be another chain's
    // (PR #77 RT audit M1); and one no runnable node of its plan takes (no
    // bound node names the store, or it is silent). The control thread
    // seeds a new chain's store from the document, and re-posts or reseeds
    // when the count moves. False when refused: epoch 0 (no plan), no
    // store, a store past PlaybackConfig::max_param_stores, a value that is
    // not finite, or the queue full. Control thread; never waits.
    bool post_plugin_param(uint64_t epoch, uint32_t store, uint32_t instance, uint32_t param, float value);
    // Changes the audio thread drained and had no node of their plan to
    // hand to.
    uint64_t plugin_params_dropped() const {
        return params_dropped_.load(std::memory_order_relaxed);
    }

    // Sends and aux returns (ADR-0022 §6): mix state, read once per block
    // and ramped across it like a fader. A send's state is at strip *
    // kStripSendSlots + slot: strip t is engine track t, strip tracks + b
    // is engine bus b. Linear gains; pan -1 to 1. Out of range is ignored.
    // Control thread.
    void set_send(uint32_t strip, uint32_t slot, float level, float pan, bool follow_pan,
                  bool mute, bool pre);
    // `solo` solos what feeds the bus as well (ADR-0024 §4); the return itself
    // is never muted by a solo.
    void set_aux(uint32_t bus, float gain, float pan, bool mute, bool solo = false);
    // A solo left on a bus slot the document no longer has would mute the
    // rest while every replica shows none, as a track's does.
    void set_aux_solo(uint32_t bus, bool solo);
    // A fader ride on a send or an aux return (ADR-0022 update of
    // 2026-10-31): the level or gain alone, the rest of the strip's state
    // left as the document set it. Out of range is ignored. Control thread.
    void set_send_level(uint32_t strip, uint32_t slot, float level);
    void set_aux_gain(uint32_t bus, float gain);
    // What the audio thread reads next; 0 out of range. Any thread.
    float send_level(uint32_t strip, uint32_t slot) const;
    float aux_gain(uint32_t bus) const;
    uint32_t max_buses() const { return max_buses_; }
    // An aux return's or the Master's automation mode, a Track::Automation
    // with no trim mode, and its fader touched (ADR-0027 §10). Strip b is
    // aux bus b, master_strip() the Master. Control thread.
    void set_strip_automation(uint32_t strip, uint8_t mode) { strips_->set_mode(strip, mode); }
    void set_strip_touched(uint32_t strip, bool held) { strips_->set_touched(strip, held); }
    uint32_t master_strip() const { return strips_->master(); }

    // Input Only Monitoring (ADR-0043), against Auto Input: with it on, an
    // armed track that is not monitor-Off is heard from its input whatever the
    // transport does, a punch included. Read once per block by the audio
    // thread; any thread sets it.
    bool input_only() const { return input_only_.load(std::memory_order_relaxed); }
    void set_input_only(bool on) { input_only_.store(on, std::memory_order_relaxed); }

    // The engine tracks the document has (ADR-0271); the rest are idle
    // capacity, and the callback meters no input for them. All of them
    // until the control thread says otherwise.
    uint32_t live_tracks() const { return live_tracks_.load(std::memory_order_relaxed); }
    // A track that falls idle (a delete) would otherwise show its last
    // peak for ever: nothing meters it again.
    void set_live_tracks(uint32_t n) {
        const uint32_t was = live_tracks_.exchange(n, std::memory_order_relaxed);
        for (uint32_t i = n; i < was && i < tracks_.size(); ++i) {
            tracks_[i]->take_peak();
            reset_meter(static_cast<int>(i));
        }
    }

    // Monitor bus gain, linear. Mix state, ramped per block.
    void set_bus_gain(float g) { bus_gain_.store(g, std::memory_order_relaxed); }
    float bus_gain() const { return bus_gain_.load(std::memory_order_relaxed); }
    // N1 meters (ADR-0011 §1.3, ADR-0013 amendment of 2026-11-03), built
    // and prepared by the constructor and never again, so the audio thread
    // never meets a meter being sized. Channel 0 left, 1 right. A track's
    // meter reads what it sends the bus, after its fader and before the bus
    // gain, peak only; the master's reads the bus after the bus gain, with
    // loudness and true-peak. The readers are the meter's own, lock-free;
    // take_peak() clears, so the state publisher is their one taker.
    dsp::TrackMeter& track_meter(std::size_t track) { return track_meters_[track]; }
    std::size_t track_meter_count() const { return tracks_.size(); }
    dsp::TrackMeter& master_meter() { return master_meter_; }
    // The loudness monitor's one switchable tap (ADR-0354), off by default.
    MonitorTap& monitor_tap() { return monitor_tap_; }
    // The Reference view's many-strip tap (ADR-0419), off by default.
    BalanceTap& balance_tap() { return balance_tap_; }
    // Mute and mono on the monitor outputs, and low latency monitoring
    // (ADR-0394): what the operator hears, never what is bounced.
    MonitorSection& monitor_section() { return monitor_section_; }
    DirectMonitor& direct_monitor() { return direct_; }
    // An aux return's meter (ADR-0244), by engine bus, below max_buses():
    // what the return sends on, after its fader, peak only.
    dsp::TrackMeter& aux_meter(uint32_t bus) { return aux_meters_[bus]; }
    // The operator's "reset all meters" (any thread). The audio thread
    // restarts at most kMeterResetsPerCallback meters per callback, the
    // master first, so 64 stereo loudness meters (66.6 us of histogram
    // clearing each) never fall in one callback. A second request while a
    // pass runs starts the pass again.
    static constexpr uint32_t kMeterResetsPerCallback = 4;
    void reset_meters() noexcept { meter_reset_gen_.fetch_add(1, std::memory_order_release); }
    // One meter, at once: a track by engine index, or the master (-1).
    void reset_meter(int track) noexcept {
        if (track < 0) {
            master_meter_.request_reset();
        } else if (static_cast<std::size_t>(track) < tracks_.size()) {
            track_meters_[static_cast<std::size_t>(track)].request_reset();
        }
    }
    // Spans the audio thread played as silence because their chunk was not
    // resident. Each one is an audible hole.
    uint64_t playback_misses() const { return misses_.load(std::memory_order_relaxed); }
    // Locates the audio thread dropped because a take had already started.
    uint64_t locates_dropped() const { return locates_dropped_.load(std::memory_order_relaxed); }
    // Capture boundary records the audio thread could not push because the
    // disk thread had fallen behind. A lost open delays that track's take
    // by a block and is counted as an overrun on it too; if the take ends
    // before the retry, its file on that track stays open, empty, and
    // closed_takes() holds the take back, until the track's next open or
    // stop(). A lost close ends the file where the next take starts, or at
    // stop().
    uint64_t boundary_overruns() const {
        return boundary_overruns_.load(std::memory_order_relaxed);
    }
    // Punched takes the audio thread held no range for, which recorded
    // nothing. Zero by construction; counted so a broken bound is seen.
    uint64_t punches_lost() const { return punches_lost_.load(std::memory_order_relaxed); }

    // Live automation writes (ADR-0027 §3): each block a written parameter
    // plays its live value while rolling, the audio thread stamps what it
    // applied. Control thread: up to `max` writes, oldest first.
    std::size_t take_automation_writes(AutomationWrite* out, std::size_t max) {
        return auto_writes_->read(out, max);
    }
    // The last pass whose roll has ended: once this reaches a pass and the
    // writes are drained after reading it, the pass has every write it had.
    uint64_t automation_passes_ended() const {
        return auto_passes_ended_.load(std::memory_order_acquire);
    }
    // The pass of the roll now playing, or of the last one; 0 before any.
    uint64_t automation_pass() const { return auto_pass_now_.load(std::memory_order_acquire); }
    // A Load while rolling: from the next callback no track plays a Latch
    // touched before it, nor goes on with a Touch return begun before it.
    // Clear the touched flags first, or one still held latches again.
    // Publisher thread: a release seen before a plan newer than the last
    // one published here is the Load's and starts no return.
    void forget_latches() {
        auto_unlatch_epoch_.store(plans_->last_epoch(), std::memory_order_relaxed);
        auto_unlatch_.fetch_add(1, std::memory_order_release);
    }
    // Writes the audio thread dropped on a full ring: a gap in a pass.
    uint64_t automation_write_overruns() const {
        return auto_write_overruns_.load(std::memory_order_relaxed);
    }
    // How long a released Touch parameter takes to return to its lane, or
    // to its static value where it has none: SessionConfig::touch_return_ms.
    uint32_t touch_return_frames() const { return touch_return_frames_; }

    // Recorded samples no file took (DiskThread::dropped_samples()): above
    // all, a callback that outlasted stop()'s 1 s bound.
    uint64_t dropped_samples() const { return disk_->dropped_samples(); }

    // The timeline frame of the running or last take's first recorded
    // sample, or kNoOrigin before the audio thread has recorded one.
    static constexpr uint64_t kNoOrigin = ~uint64_t{0};
    uint64_t take_origin() const { return take_origin_.load(std::memory_order_acquire); }

    // --- real-time safe: called from the audio callback ---
    // block.inputs[i] feeds track i; a null input, or a track past
    // block.input_count, is unconnected. The current plan's graph mixes
    // every track into the monitor bus, which goes to
    // outputs[plan.monitor_out[0..1]]; every other output is written silent.
    void process(const backend::AudioBlock& block) noexcept SONORA_RT override;

    Transport& transport() { return *transport_; }
    const std::vector<std::unique_ptr<Track>>& tracks() const { return tracks_; }
    const SessionConfig& config() const { return cfg_; }
    // The active session folder (ADR-0018 §1): takes, their wrap lists and
    // next_free_take() resolve against it, and engine/control reads it for
    // sources, plugin states and flushes. SessionConfig::dir until
    // set_folder(). Shared, never a reference to a member: a reader keeps
    // the folder it was given. Control thread.
    std::shared_ptr<const std::string> folder() const { return folder_; }
    // Empty, or why the active folder may not change now: a take is open,
    // or one is closing (a file the disk thread holds, or a take
    // closed_takes() has not yet collected). A take closes into the folder
    // it was opened in. Control thread.
    std::string folder_change_refusal() const;
    // Makes `path` the active folder, unless folder_change_refusal() says
    // why not. Locks, creates and recovers nothing: engine/control's
    // ActiveFolder::enter() does, and then calls this. Control thread.
    bool set_folder(std::string path, std::string& why);
    // The name a take's files give in their Description: config().name until
    // set, then the document's (PlaybackController::show()). Control thread.
    const std::string& session_name() const { return session_name_; }
    void set_session_name(std::string name) { session_name_ = std::move(name); }
    // The document's session id, which each take's Description carries
    // from the next take on. Control thread.
    const std::string& session_id() const { return session_id_; }
    void set_session_id(std::string id) { session_id_ = std::move(id); }
    DiskThread& disk() { return *disk_; }
    // The plan exchange and the disk reader, for engine/control's publisher.
    PlanExchange& plans() { return *plans_; }
    DiskReader& reader() { return *reader_; }
    int64_t window_frames() const { return window_frames_; }
    // The delay-line pool the builder assigns from, and the longest delay
    // one line holds.
    uint32_t delay_lines() const { return delay_lines_; }
    uint32_t max_delay_frames() const { return delay_len_ ? delay_len_ - 1 : 0; }
    // How long a rerouted strip's crossfade lasts (ADR-0202).
    uint32_t edge_ramp_frames() const { return edge_ramps_.ramp_frames(); }

    // What InsertChain nodes run; with null, a bound chain plays silence
    // and an unbound one passes through (insert_chain_runner.h). Not
    // owned: a runner must outlive every callback that can have loaded it,
    // so replace or clear it while the backend is active only if the old
    // one is kept until a callback has passed. The release store publishes
    // whatever the runner set up before the call.
    void set_insert_chains(ChainRunner* runner) {
        chains_.store(runner, std::memory_order_release);
    }
    // Real-time bounce (ui.mixer.bounce): while set, every rolled frame the
    // master outputs gets is also pushed to the tap. Not owned; clear it and
    // let a callback pass (stop the transport) before freeing the tap.
    void set_master_tap(MasterTap* tap) { master_tap_.store(tap, std::memory_order_release); }
    // Render in place (ADR-0051): while set, every rolled frame the chain of
    // the tap's track plays is also pushed to it, and every frame that chain
    // did not play is counted. Same rules as set_master_tap().
    void set_track_tap(TrackTap* tap) { track_tap_.store(tap, std::memory_order_release); }
    // The loop preview (ADR-0260): while set, its voice is added to the
    // monitor outputs after the mix, every callback. Same rules as
    // set_master_tap(): not owned, cleared and a callback passed before the
    // voice is freed.
    void set_loop_preview(LoopPreviewVoice* voice) {
        loop_preview_.store(voice, std::memory_order_release);
    }
    // Callbacks whose chains did not run because the callback was longer
    // than max_block_frames, or not the runner's block_frames
    // (insert_chain_runner.h).
    uint64_t chain_bypassed_blocks() const {
        return chain_bypassed_.load(std::memory_order_relaxed);
    }
    // Node blocks a bound InsertChain node played as silence because it was
    // not run: no runner installed, or a callback the runner does not take.
    // Never dry: the plan compensates for the chain's latency, so its input
    // would be early. Faded by the runner's skip() when there is a runner.
    // One per node per mixed slice.
    uint64_t unrun_chain_blocks() const {
        return unrun_chain_blocks_.load(std::memory_order_relaxed);
    }
    // Node blocks played silent because the plan lays the chain out at
    // kSilentChannelSlot (down, or starting with the session). One per node
    // per mixed slice.
    uint64_t silent_chain_blocks() const {
        return silent_chain_blocks_.load(std::memory_order_relaxed);
    }
    // Callbacks played silent because the plan failed the audio thread's
    // bounds check when it was adopted. A plan from the builder never does.
    uint64_t invalid_plan_blocks() const {
        return invalid_plan_blocks_.load(std::memory_order_relaxed);
    }
    // ADR-0063, from any thread: the graph workers running beside the audio
    // thread (0: serial); node blocks dropped at the deadline, and skipped
    // while a node is down; worker results that came after their drop.
    uint32_t graph_workers() const;
    GraphDropCounts graph_drops() const;
    uint64_t graph_late_results() const;
    // Node blocks dropped because a worker abandoned at a deadline still
    // held the node's index, scratch buffer or track (graph_session.cpp).
    uint64_t graph_fenced() const { return graph_fenced_.load(std::memory_order_relaxed); }

private:
    // Only a test defines it, to reach word_hook_.
    friend struct SessionTestAccess;
    // The GraphNodeWork the scheduler calls (graph_session.cpp).
    friend class SessionGraphWork;
    // Called by process() right after it has loaded the transport and
    // before it drains anything, so a test can land the control thread's
    // calls exactly there. Set only while no callback runs.
    using WordHook = void (*)(void* context) noexcept SONORA_RT;
    WordHook word_hook_ = nullptr;
    void* word_hook_context_ = nullptr;
    // Called by process() right after it has taken the callback's aux solo
    // flags, so a test can clear a solo between that and anything that
    // reads them again (ADR-0148 §1). Set only while no callback runs.
    WordHook solo_hook_ = nullptr;
    void* solo_hook_context_ = nullptr;

    // No take: a track with no capture window, a punch record for none.
    static constexpr uint32_t kNoWindowTake = ~uint32_t{0};
    // A take's PunchRange as it travels to the audio thread, tagged with
    // its take. Trivial, so the ring can hold it as bytes. A loop take's
    // captures and hears all of the take, and wraps over [loop_from,
    // loop_to) when loop_to > loop_from.
    struct PunchRecord {
        uint32_t take;
        uint32_t crossfade;
        FadeCurve shape;
        uint64_t capture_from;
        uint64_t capture_to;
        uint64_t monitor_in;
        uint64_t monitor_out;
        uint64_t loop_from;
        uint64_t loop_to;
        uint32_t latency;
    };
    // What a take started without a range records and hears: all of it.
    static constexpr PunchRecord kWholeTake = {kNoWindowTake, 0, FadeCurve::Linear, 0,
                                               PunchRange::kOpenEnd, 0, PunchRange::kOpenEnd,
                                               0, 0, 0};
    // A punched take whose range the audio thread does not hold, which the
    // table's sizing rules out: it records nothing and hears playback,
    // rather than recording outside a range it cannot see.
    static constexpr PunchRecord kNoCapture = {kNoWindowTake,        0, FadeCurve::Linear,
                                               PunchRange::kOpenEnd, PunchRange::kOpenEnd,
                                               PunchRange::kOpenEnd, PunchRange::kOpenEnd,
                                               0, 0, 0};

    // start_recording(), start_punch() and start_loop(); `range` and
    // `loop` null for a whole take.
    bool begin_take(int take_number, const PunchRange* range, const LoopRange* loop,
                    std::string* error);
    // The timeline frame `off` frames into a block that starts at
    // `playhead`, with this block's loop applied.
    uint64_t loop_frame(uint64_t playhead, uint64_t off) const noexcept SONORA_RT;
    // render_track() for a span the timeline does not wrap inside.
    void render_span(const PlaybackPlan& plan, uint32_t plan_track, uint64_t from, uint32_t n,
                     float* const out[2]) noexcept SONORA_RT;
    // The backend's channel `c` in this block; nullptr when it has none.
    static const float* input_of(const backend::AudioBlock& block, uint32_t c) noexcept SONORA_RT {
        return c < block.input_count ? block.inputs[c] : nullptr;
    }
    // Every live track's input peak, the louder side of a stereo one.
    void meter_inputs(const PlaybackPlan& plan, const backend::AudioBlock& block) noexcept SONORA_RT;
    // Appends frames [first, first + count) of track i's inputs to its
    // capture ring at the window's width. Whole frames only: a ring with less
    // room is an overrun, counted, and takes the frames that fit.
    void write_capture(std::size_t i, const backend::AudioBlock& block, uint32_t first,
                       uint32_t count) noexcept SONORA_RT;
    // The capture windows: boundary records and the frames inside them,
    // opened and closed at punch_'s frames.
    // `first`: the take's first block.
    void capture(const backend::AudioBlock& block, bool recording, uint32_t take,
                 uint32_t start, uint64_t playhead, bool first) noexcept SONORA_RT;
    // The running take's origin and `end` into its closing_ entry, before
    // recording_take_ moves on.
    void keep_origin(uint64_t end);
    // Pulls the disk thread's closed files into closing_.
    void collect_closed();
    // The playback loop into the reader: the range set last, with the one
    // the audio thread plays until that is sent. Not during any take: a
    // loop take's own range is held, and a plain one records through B.
    void hold_playback_loop();
    // Until the callback running now, if one is, has returned, or 1 s has
    // passed. False on the timeout.
    bool wait_for_callback() const;

    void mix(const PlaybackPlan& plan, const backend::AudioBlock& block, uint32_t offset,
             uint32_t n, bool rolling, bool recording, uint64_t playhead) noexcept SONORA_RT;
    // What one mix() call's nodes read, so a node runs from its index alone,
    // on whichever thread the scheduler gives it (ADR-0063).
    struct MixPass {
        const PlaybackPlan* plan = nullptr;
        const backend::AudioBlock* block = nullptr;
        uint32_t offset = 0;
        uint32_t n = 0;
        bool rolling = false;
        bool recording = false;
        uint64_t from = 0;
        uint64_t stamp = 0;  // mix_stamp_ of the mix() call
    };
    MixPass pass_;
    // Node `ni` of pass.plan, into its scratch buffer. A worker passes its
    // own copy of the pass, never pass_, which the next mix() rewrites.
    void mix_node(const MixPass& pass, uint32_t ni) noexcept SONORA_RT;
    // A strip's post-fader output, to both taps.
    void feed_taps(TapSource kind, uint32_t index, const float* const* lr,
                   const MixPass& pass) noexcept SONORA_RT {
        monitor_tap_.feed(kind, index, lr, pass.n);
        balance_tap_.feed(kind, index, lr, pass.n, pass.stamp);
    }
    // --- the processing graph (graph_session.cpp, ADR-0063) ---
    // Constructor: the scheduler, its index list and the drop buffers.
    void start_graph();
    // At a plan's adoption: drop history and ramps belong to node indices,
    // and the plan's levels are checked before a worker relies on them.
    void adopt_graph_plan(const PlaybackPlan& plan) noexcept SONORA_RT;
    // pass_'s nodes, level by level: the parallel-safe ones through the
    // scheduler, the rest here in plan order.
    void mix_graph() noexcept SONORA_RT;
    bool graph_parallel_safe(const PlanNode& node) const noexcept SONORA_RT;
    // GraphNodeWork, on a worker or the audio thread.
    void graph_run(uint32_t ni) noexcept SONORA_RT;
    // GraphNodeWork, audio thread: the drop buffer gets the ramp to silence.
    void graph_drop(uint32_t ni) noexcept SONORA_RT;
    // The fence against late workers (graph_session.cpp's file comment).
    // Claims armed node `ni` and copies its pass; false: nothing to run.
    bool graph_claim(uint32_t ni, MixPass& pass) noexcept SONORA_RT;
    void graph_return(uint32_t ni) noexcept SONORA_RT;
    void graph_arm(uint32_t ni) noexcept SONORA_RT;
    // After run_level(): a dropped node its worker is still in joins the
    // in-flight list.
    void graph_settle(uint32_t ni) noexcept SONORA_RT;
    void refresh_graph_fences() noexcept SONORA_RT;
    // The engine track whose state node `ni` writes, or ~0u; an AuxFader's
    // bus as tracks().size() + bus.
    uint32_t graph_state_track(const PlaybackPlan& plan, uint32_t ni) const noexcept SONORA_RT;
    // An in-flight worker writes node `ni`'s scratch buffer or track state.
    bool graph_fenced_node(const PlaybackPlan& plan, uint32_t ni) const noexcept SONORA_RT;
    void set_graph_fence(uint32_t entry, uint8_t on) noexcept SONORA_RT;
    // mix_node(), or fence_drop() when graph_fenced_node().
    void mix_or_fence(uint32_t ni) noexcept SONORA_RT;
    void fence_drop(uint32_t ni) noexcept SONORA_RT;
    // What node `ni`'s readers read this mix: its scratch, or its drop
    // buffer when it was dropped (a late worker may still write the
    // scratch).
    const float* node_out(const MixPass& pass, uint32_t ni, uint32_t side) noexcept SONORA_RT {
        if (graph_dropped_ != nullptr && graph_dropped_[ni] == pass.stamp) {
            return graph_drop_buf_.get() + (static_cast<std::size_t>(ni) * 2 + side) * max_block_;
        }
        return scratch(pass.plan->nodes[ni].scratch_buffer, side);
    }
    void render_track(const PlaybackPlan& plan, uint32_t plan_track, uint64_t from,
                      uint32_t n, float* const out[2]) noexcept SONORA_RT;
    // render_track(), or under varispeed the source read at the ratio's
    // fractional positions: `n` output frames from timeline `from` plus the
    // phase carried since the last chunk.
    void render_playback(const PlaybackPlan& plan, uint32_t plan_track, uint64_t from,
                         uint32_t n, float* const out[2]) noexcept SONORA_RT;
    void render_segment(const PlaybackPlan& plan, const PlanSegment& seg, uint64_t from,
                        uint32_t n, float* const out[2]) noexcept SONORA_RT;
    // Steps 1-2 of the monitor-bus plan into `out`, then the strip filters
    // (ADR-0371, track_filter_hook.cpp); true when it is stereo.
    bool render_source(const PlaybackPlan& plan, const PlanNode& node,
                       const backend::AudioBlock& block, uint32_t offset, uint32_t n,
                       bool rolling, bool recording, uint64_t from,
                       float* const out[2]) noexcept SONORA_RT;
    // Steps 1-2 alone: the input or the playback, before the filters.
    bool render_source_raw(const PlaybackPlan& plan, const PlanNode& node,
                       const backend::AudioBlock& block, uint32_t offset, uint32_t n,
                       bool rolling, bool recording, uint64_t from,
                       float* const out[2]) noexcept SONORA_RT;
    // Engine track e's mix as this block hears it: the plan's, while the
    // track's atomics still hold the track order before the plan's
    // (ADR-0023 §4), and the atomics' otherwise.
    struct TrackMixView {
        float gain = 1.0f;
        float pan = 0.0f;
        bool mute = false;
        bool solo = false;
        bool solo_safe = false;
        bool armed = false;
        Track::Monitor monitor = Track::Monitor::Auto;
        uint32_t input = 0;
        uint32_t input_right = Track::kNoInput;
        uint16_t capture_width = 1;
        Track::Automation automation = Track::Automation::Read;
        uint8_t touched = 0;   // Track::touched()
        float vca = 1.0f;      // Track::vca_gain()
        uint64_t filters = 0;  // Track::filters() (ADR-0371)
        // The stored fader, from the same source as `gain` (ADR-0373): a
        // mix published between two reads must not pair one revision's
        // live fader with another's static.
        float static_gain = 1.0f;
    };
    TrackMixView mix_view(const PlaybackPlan& plan, std::size_t e) const noexcept SONORA_RT;
    // What a released parameter p with no lane returns to: the static pan
    // from the same source as mix_view(), the plan's or Track::static_pan(),
    // never the ride the atomic may still hold; for the volume no offset, 0.
    float static_param(const PlaybackPlan& plan, uint32_t e, uint32_t p) const noexcept SONORA_RT;
    // The stored fader in dB, from the same source: the base a volume lane's
    // offset plays on where a ride writes (ADR-0373).
    float fader_db(const PlaybackPlan& plan, uint32_t e) const noexcept SONORA_RT;
    // Engine track e's plan row, or null when the plan has none for it.
    const PlanTrack* plan_track_of(const PlaybackPlan& plan, uint32_t e) const noexcept SONORA_RT;
    // The volume lane's offset at t, or the return toward 0 a released ride
    // makes, or 0 where there is neither (ADR-0373).
    float lane_offset(const PlaybackPlan& plan, const PlanTrack* pt, uint32_t e,
                      int64_t t) const noexcept SONORA_RT;
    // A new plan: what the audio thread keeps per engine track for live
    // writes moves with the document track the plan's owners say it is
    // (ADR-0027 §8). A track the last plan did not play starts clear.
    // snap_row_ marks each engine track whose document track changed.
    void follow_track_owners(const PlaybackPlan& plan) noexcept SONORA_RT;
    // Zeroes what render_track() put in `out` at or past play_until_.
    void cut_at_roll_end(float* const out[2], uint32_t offset, uint32_t n) const noexcept SONORA_RT;
    // Step 3: the track's ramped gain and pan, from `in` into stereo `out`.
    void apply_fader(uint32_t engine_track, bool stereo, const float* const in[2],
                     float* const out[2], uint32_t n) noexcept SONORA_RT;
    // The fader of a track whose lanes play this callback (ADR-0027 §2):
    // each frame's coefficient from the lanes at its timeline frame, `from`
    // for the first, `lag` frames earlier for a fader behind an insert
    // chain. Falls to apply_fader() for a track that is not automated.
    void apply_track_fader(const PlaybackPlan& plan, const PlanTrack& pt, bool stereo,
                           const float* const in[2], float* const out[2], uint32_t n,
                           uint64_t from, uint32_t lag) noexcept SONORA_RT;
    // The lane frame the audio at timeline frame `from` was taken in at,
    // `lag` frames behind it: back across the loop's wrap only once the
    // playhead has wrapped, before the loop start on its first pass
    // (ADR-0027 §8). Stopped, the playhead's, lag frames back.
    int64_t lane_frame(uint64_t from, uint32_t lag) const noexcept SONORA_RT;
    // lane_frame()'s rule for lane frame t, given whether the roll has
    // wrapped: what a callback-rate lane (a mute, a pan, a send) reads at
    // the callback's start, `lag` frames behind it.
    int64_t lagged_frame(int64_t t, uint32_t lag, bool rolling,
                         bool wrapped) const noexcept SONORA_RT;
    // The coefficients of engine track e at timeline frame t, L and R,
    // before mute and solo.
    void auto_gains(const PlaybackPlan& plan, const PlanTrack& pt, uint32_t e, int64_t t,
                    float& l, float& r) noexcept SONORA_RT;
    // What auto_gains() and send_lane_gains() did before the lane grid was
    // shared: each lane searched and each powf taken per call. The test
    // reference (fresh_lanes_) the shared path must match bit for bit.
    void auto_gains_fresh(const PlaybackPlan& plan, const PlanTrack& pt, uint32_t e, int64_t t,
                          float& l, float& r) const noexcept SONORA_RT;
    void send_lane_gains_fresh(const PlaybackPlan& plan, const PlanTrack& pt, uint32_t k,
                               int64_t t, float& l, float& r) const noexcept SONORA_RT;
    // Track e's lanes at grid point t this mix call, the parts `want` names
    // (bits kAutoVolume, kAutoPan) evaluated on first use: a fader and its
    // sends at the same frames share one search and one powf (PR #271
    // audit, F1).
    struct LaneGrid;
    const LaneGrid& lane_grid(const PlaybackPlan& plan, const PlanTrack& pt, uint32_t e,
                              int64_t t, uint8_t want) noexcept SONORA_RT;
    // Each engine track's automated parameters this callback, and whether
    // its fader crossfades from what it last applied (ADR-0027 §4).
    // The strips' and the sends' lanes, and a track's mute lane
    // (automation_apply_strips.cpp, ADR-0027 §10). track_mute_lanes() runs
    // before automation_targets(), strip_targets() after it and before
    // send_targets().
    void track_mute_lanes(const PlaybackPlan& plan, bool rolling,
                          uint64_t playhead) noexcept SONORA_RT;
    // Each strip's insert chain lag this plan (strip_lag_), so its
    // callback-rate lanes are read where its faders' are. Runs first.
    void strip_lags(const PlaybackPlan& plan) noexcept SONORA_RT;
    // The callback-start lane frame of strip `strip` (a send's strip index:
    // engine track, or the track count plus the engine bus).
    int64_t strip_callback_frame(uint32_t strip) const noexcept SONORA_RT;
    void strip_targets(const PlaybackPlan& plan) noexcept SONORA_RT;
    void send_lane_values(const PlaybackPlan& plan, uint32_t k, uint32_t strip, bool follow,
                          float& level, float& pan) noexcept SONORA_RT;
    // An AuxFader's or the Master's volume under its lanes, from lane frame
    // `lag` frames behind `from`; false when the strip plays no lane.
    bool strip_fader(const PlaybackPlan& plan, uint32_t s, const float* in0, const float* in1,
                     float* out0, float* out1, uint32_t n, uint64_t from, uint32_t lag, float l0,
                     float r0, float& end_l, float& end_r) noexcept SONORA_RT;
    void automation_targets(const PlaybackPlan& plan, bool rolling,
                            uint64_t playhead) noexcept SONORA_RT;
    // Parameter p's lane on engine track e at frame t, in the lane's unit,
    // leaning toward the value a released Touch parameter left while it
    // returns (ADR-0027 §3).
    // The volume is the fader's dB plus the offset that plays: the lane's,
    // or a held ride's (ADR-0373).
    float lane_param(const PlaybackPlan& plan, const PlanTrack& pt, uint32_t e, uint32_t p,
                     int64_t t) const noexcept SONORA_RT;
    // p's lane alone, or the static it returns to where it has none.
    float lane_or_return(const PlaybackPlan& plan, const PlanTrack& pt, std::size_t k,
                         uint32_t p, int64_t t) const noexcept SONORA_RT;
    // Parameter p's live value on engine track e at t, in the lane's unit:
    // the volume's offset (in Trim the lane's plus the ride's), the pan.
    float live_param(const PlaybackPlan& plan, const PlanTrack* pt, uint32_t e, uint32_t p,
                     bool trim, int64_t t) const noexcept SONORA_RT;
    // Stamps the live value of each parameter in `bits` over the frames this
    // callback plays from `start`, one write per span between wraps; in a
    // Trim mode the volume's as the movement to add (kWriteVolumeAdd).
    void stamp_writes(const PlaybackPlan& plan, const PlanTrack* pt, uint32_t e, uint8_t bits,
                      uint64_t start, bool trim) noexcept SONORA_RT;
    void push_write(const AutomationWrite& w) noexcept SONORA_RT;
    // Whether every index the audio thread follows in `plan` is in bounds:
    // nodes, edges, tracks, segments, scratch buffers. Run once per plan,
    // when the audio thread adopts it.
    // And whether no engine track is the source of two nodes: a second one
    // would move the track's monitor position twice a frame (PR #81
    // audit, N5).
    bool plan_in_bounds(const PlaybackPlan& plan) noexcept SONORA_RT;
    // The balance law of a stereo strip, or the pan law of a mono one.
    bool pans_stereo(std::size_t e) const noexcept SONORA_RT {
        return tracks_[e]->channels() >= 2 || track_wide_[e] != 0;
    }
    void adopt_track_widths(const PlaybackPlan& plan) noexcept SONORA_RT;
    // The fixed trim of a widened mono track, and its pan gains with it.
    float wide_trim(std::size_t e, float exponent) const noexcept SONORA_RT;
    void track_pan_gains(std::size_t e, float pan, float exponent, float& l, float& r) const noexcept SONORA_RT;
    // The table slot of take `take`'s newest range, or punch_slots_.
    uint32_t newest_punch(uint32_t take) const noexcept SONORA_RT;
    // Adds `in` to `out`, `edge.delay_frames` late through its line.
    void sum_edge(const PlaybackPlan& plan, const PlanEdge& edge, const float* const in[2],
                  float* const out[2], uint32_t n) noexcept SONORA_RT;
    // A strip's output edge `ei`: sum_edge(), faded in at the line's input
    // while the strip is rerouted (ADR-0202).
    void sum_routed(const PlaybackPlan& plan, uint32_t ei, const float* const in[2],
                    float* const out[2], uint32_t n) noexcept SONORA_RT;
    // The rerouted strips' old edges into node `ni`, fading out.
    void sum_ghosts(const MixPass& pass, uint32_t ni, float* const out[2], uint32_t n) noexcept SONORA_RT;
    // `in` times strip s's fade (or one less it), through `edge`'s line.
    void sum_faded(const PlaybackPlan& plan, const PlanEdge& edge, uint32_t s, bool out_fade,
                   const float* const in[2], float* const out[2], uint32_t n) noexcept SONORA_RT;
    // A send edge: `in` scaled by the send's ramped coefficient, then
    // sum_edge(). `mono`: the source's side 0 feeds both sides. A send that
    // takes its track's lanes takes them per frame from `from`, `lag`
    // frames back, as the fader does (ADR-0027 §8).
    void sum_send(const PlaybackPlan& plan, const PlanEdge& edge, bool mono,
                  const float* const in[2], float* const out[2], uint32_t n, uint64_t from,
                  uint32_t lag) noexcept SONORA_RT;
    // Send k's coefficients at lane frame t, L and R, before its own level
    // and mute: the lanes its SendLane bits name, the static values else.
    // `sl`, `sr`: the pan law of the send's static pan, which a block
    // takes once.
    void send_lane_gains(const PlaybackPlan& plan, const PlanTrack& pt, uint32_t k, int64_t t,
                         float sl, float sr, float& l, float& r) noexcept SONORA_RT;
    // This block's send and return targets, from the mix state (ADR-0022
    // §6). A send or return the last callback did not play starts from
    // silence.
    void send_targets(const PlaybackPlan& plan) noexcept SONORA_RT;
    float* scratch(uint32_t buffer, uint32_t side) noexcept SONORA_RT {
        return scratch_.get() + (static_cast<std::size_t>(buffer) * 2 + side) * max_block_;
    }

    SessionConfig cfg_;
    std::shared_ptr<const std::string> folder_;
    std::string session_name_;
    std::string session_id_;
    std::unique_ptr<Transport> transport_;
    std::vector<std::unique_ptr<Track>> tracks_;
    std::unique_ptr<RingBuffer<CaptureBoundary>> boundaries_;
    std::unique_ptr<DiskThread> disk_;

    // Control thread only. A take's files arrive one by one as the disk
    // thread closes them; it is reported once all `expected` have.
    struct Closing {
        std::size_t expected = 0;
        ClosedTake take;
    };
    std::map<int, Closing> closing_;
    int recording_take_ = 0;
    bool loop_running_ = false;
    // The playback loop: set by set_loop(), and last sent to the audio
    // thread, which has taken it once it has applied loops_sent_ ranges.
    // loop_gen_ is the reader generation that holds loop_wanted_.
    LoopHold loop_wanted_;
    LoopHold loop_sent_;
    uint64_t loop_gen_ = 0;
    uint64_t loops_sent_ = 0;
    // The take take_failure() and stop() speak for: the last one started,
    // kept after a punch-out (PR #60, code review 3) and replaced by the
    // next, so take K's failure is never said as take K + 1's (review 4).
    int newest_take_ = 0;
    // Every file closed failed since the last stop(), in the order closed.
    struct FailedFile {
        int take = 0;
        std::string what;  // "path: why"
    };
    std::vector<FailedFile> failed_files_;

    // Declared before the reader, so the reader is gone before the plans it
    // serves are freed.
    std::unique_ptr<PlanExchange> plans_;
    std::unique_ptr<DiskReader> reader_;
    int64_t window_frames_ = 0;
    std::unique_ptr<RingBuffer<RtCommand>> commands_;
    std::unique_ptr<RingBuffer<RtCommand>> param_commands_;
    // This callback's parameter changes as drained, and the same sorted by
    // node: one counting pass by the store-to-node index the audio thread
    // builds when it adopts a plan (#68 RT audit N1), so the gather costs
    // O(ring + nodes) and keeps the posted order within each node. Both
    // the ring's capacity.
    std::unique_ptr<RtCommand[]> params_;
    std::unique_ptr<ChainParamEvent[]> node_params_;
    uint32_t params_count_ = 0;
    // At the front of params_: changes for a plan published but not yet
    // adopted, kept for the callback that adopts it.
    uint32_t params_held_ = 0;
    uint32_t max_param_stores_ = 0;
    std::unique_ptr<uint32_t[]> store_order_;   // max_param_stores_: chain ordinal or kNoNode
    std::unique_ptr<uint32_t[]> node_order_;    // scratch_buffers_: chain ordinal or kNoNode
    std::unique_ptr<uint32_t[]> order_store_;   // per ordinal: its store, to clear at adoption
    std::unique_ptr<uint32_t[]> order_first_;   // per ordinal: first event in node_params_
    std::unique_ptr<uint32_t[]> order_count_;   // per ordinal: events this callback
    std::unique_ptr<uint32_t[]> order_pos_;     // per ordinal: scatter cursor
    std::unique_ptr<uint32_t[]> order_node_;    // per ordinal: its node
    std::unique_ptr<uint32_t[]> order_lanes_;   // per ordinal: its node's plugin lanes
    uint32_t order_chains_ = 0;                 // ordinals in the adopted plan
    uint32_t max_order_ = 0;                    // the most a plan can have: tracks
    void adopt_param_order(const PlaybackPlan& plan) noexcept SONORA_RT;
    void gather_params() noexcept SONORA_RT;
    // Plugin parameter lanes (ADR-0027 §5), after gather_params() and once
    // the callback's first frame is known: each lane a runnable node plays
    // is evaluated there and appended to the node's changes when it moved,
    // so it lands after what the control thread posted. Per plan lane, the
    // value last handed over and whether there was one; cleared at
    // adoption, since a new plan can name a new host.
    void gather_lanes(const PlaybackPlan& plan, uint64_t frame) noexcept SONORA_RT;
    uint32_t max_plugin_lanes_ = 0;
    std::unique_ptr<float[]> lane_sent_;
    std::unique_ptr<uint8_t[]> lane_has_sent_;

    // Punch ranges, posted by begin_take() before the take is published;
    // drained by the audio thread at block start into punch_table_.
    std::unique_ptr<RingBuffer<PunchRecord>> punches_;
    // Punched takes the audio thread found no range for. Zero unless the
    // table's sizing is wrong.
    std::atomic<uint64_t> punches_lost_{0};

    // Audio-thread state, sized here and never resized.
    // Per track: the take its capture window is open for, or kNoWindow, and
    // the samples it has written to its capture ring, ever.
    static constexpr uint32_t kNoWindow = kNoWindowTake;
    std::unique_ptr<uint32_t[]> window_take_;
    // Per track: the Transport::Word::start of the take its window is for.
    std::unique_ptr<uint32_t[]> window_start_;
    // Per track: Track::take_width() as its window opened.
    std::unique_ptr<uint16_t[]> window_width_;
    std::unique_ptr<uint64_t[]> captured_;
    // The take take_origin_ was set for, or kNoWindow.
    uint32_t origin_take_ = kNoWindow;
    // Transport::Word::start of the take the callback last saw recording.
    uint32_t recording_start_ = 0;
    // The ranges drained so far, newest stored last (punch_stored_). One
    // more entry than the ring holds, and the running take's never
    // overwritten: a drain takes at most the ring's capacity, so every
    // record drained while the take the block plays is still the word's
    // has a slot of its own (PR #81 review, N1). A take numbered again
    // after its files were removed finds its newest record.
    std::unique_ptr<PunchRecord[]> punch_table_;
    std::unique_ptr<uint64_t[]> punch_stored_;
    uint32_t punch_slots_ = 0;
    uint32_t punch_next_ = 0;
    uint64_t punch_count_ = 0;
    // This block's: the running take's range, kWholeTake, or kNoCapture.
    const PunchRecord* punch_ = &kWholeTake;
    // The running take's L plus compensation, latched from
    // take_latency_total_ at its first block;
    // 0 for a loop take, whose wraps carry L instead. Its capture range on
    // the playhead: the timeline range plus that, saturating at kOpenEnd.
    uint64_t take_latency_ = 0;
    uint64_t capture_from_ = 0;
    uint64_t capture_to_ = PunchRange::kOpenEnd;
    // This block's loop, from punch_: [0, 0) when the playhead does not
    // wrap. The running loop take's wraps so far, and this block's: how
    // many, and the first one's offset in the block.
    uint64_t loop_from_ = 0;
    uint64_t loop_to_ = 0;
    uint32_t loop_wrap_count_ = 0;
    uint32_t block_wraps_ = 0;
    uint32_t block_wrap_offset_ = 0;
    // The playback loop as the last Loop command set it; [0, 0) for none.
    uint64_t play_loop_from_ = 0;
    uint64_t play_loop_to_ = 0;
    // Per engine track, where its monitor source stands, 0 playback and 1
    // input, and the callback that last moved it. A track not rendered in
    // the callback before starts where its source is, with no ramp: it has
    // no sound to ramp from.
    std::unique_ptr<float[]> monitor_pos_;
    std::unique_ptr<uint64_t[]> monitor_stamp_;
    // Per engine track, the plan_in_bounds() pass that last saw a source
    // node for it.
    std::unique_ptr<uint64_t[]> source_seen_;
    // The same per engine bus, for its AuxFader and its chain (ADR-0244).
    std::unique_ptr<uint64_t[]> aux_fader_seen_;
    std::unique_ptr<uint64_t[]> aux_chain_seen_;
    uint64_t bounds_pass_ = 0;
    uint32_t max_block_ = 0;
    uint32_t scratch_buffers_ = 0;           // the most nodes a plan has
    std::unique_ptr<float[]> scratch_;       // scratch_buffers x 2 x max_block
    std::unique_ptr<float[]> track_buf_;     // 2 x max_block
    // Reroutes at a swap crossfade (ADR-0202); fade_buf_, 2 x max_block, is
    // where a faded edge's input is scaled before its line.
    EdgeRamps edge_ramps_;
    std::unique_ptr<float[]> fade_buf_;
    // The delay-line pool: channel state outside the plan, so a swap keeps
    // it. Each line remembers the edge it serves and how many frames of it
    // it holds, so a line handed to another edge restarts from silence
    // without being cleared on the audio thread.
    uint32_t delay_lines_ = 0;
    uint32_t delay_len_ = 0;
    std::unique_ptr<float[]> delay_;         // lines x 2 x (max_delay + 1)
    std::unique_ptr<uint32_t[]> delay_pos_;
    std::unique_ptr<uint64_t[]> line_owner_; // edge_pair(); 0 is none
    std::unique_ptr<uint32_t[]> line_filled_;
    // The callback that last wrote each line. A line skipped for even one
    // callback (its edge undelayed or gone) holds a past with a hole in
    // it, and is restarted from silence when its edge comes back.
    std::unique_ptr<uint64_t[]> line_stamp_;
    uint64_t callbacks_ = 0;
    // The last period's start and size, to carry an unstamped period's.
    uint64_t last_callback_ns_ = 0;
    uint32_t last_nframes_ = 0;
    std::atomic<ChainRunner*> chains_{nullptr};
    std::atomic<MasterTap*> master_tap_{nullptr};
    std::atomic<LoopPreviewVoice*> loop_preview_{nullptr};
    std::atomic<TrackTap*> track_tap_{nullptr};
    // This callback's runner, when its chains run: loaded once per callback.
    ChainRunner* runner_ = nullptr;
    // The runner loaded this callback whether or not it runs the chains:
    // its skip() fades a node not run.
    ChainRunner* skip_runner_ = nullptr;
    bool plan_valid_ = true;
    std::unique_ptr<uint32_t[]> cursor_;     // per plan track
    // The frame each plan track's cursor is good for: the end of what it
    // last rendered. A track that sent its input, or nothing, has not
    // followed a locate, so it seeks again rather than trust its cursor.
    std::unique_ptr<uint64_t[]> cursor_frame_;
    std::unique_ptr<float[]> track_gain_;    // per engine track, L and R, end of last block
    std::unique_ptr<float[]> track_target_;  // this block's targets
    // Per engine track this block: 0 when muted or solo-muted, else 1; the
    // fader's linear gain; the pan. What its sends' coefficients read.
    std::unique_ptr<float[]> track_open_;
    // The VCAs' factor on the fader this block (ADR-0048), and open * vca
    // last callback: a change of either crossfades an automated fader.
    std::unique_ptr<float[]> track_vca_;
    std::unique_ptr<float[]> track_level_;
    std::unique_ptr<float[]> track_pan_;
    // Automation (ADR-0027 §2), per engine track. Bit kAutoVolume and bit
    // kAutoPan: the parameter plays its lane this callback, and last
    // callback; 1 when the fader crossfades this callback; the open state
    // last callback; the static gain and pan an unautomated parameter keeps,
    // which until automation_targets() rewrites them are last callback's.
    std::unique_ptr<uint8_t[]> track_auto_;
    std::unique_ptr<uint8_t[]> track_auto_last_;
    std::unique_ptr<uint8_t[]> track_ramp_;
    std::unique_ptr<float[]> track_open_last_;
    std::unique_ptr<float[]> auto_level_;
    std::unique_ptr<float[]> auto_pan_;
    // The volume (ADR-0373), per engine track: what its offset plays
    // (kVolNone, kVolLane: the lane or its return, kVolHeld: a held ride's
    // offset, kVolTrim: the lane plus the ride) this callback and last; the
    // fader in dB it plays on; the ride's movement in dB, this callback
    // before automation_targets() compares it and as it plays; the offset a
    // held ride started from, and room for it while its tracks move.
    static constexpr uint8_t kVolNone = 0;
    static constexpr uint8_t kVolLane = 1;
    static constexpr uint8_t kVolHeld = 2;
    static constexpr uint8_t kVolTrim = 3;
    std::unique_ptr<uint8_t[]> auto_vol_;
    std::unique_ptr<uint8_t[]> auto_vol_last_;
    std::unique_ptr<float[]> auto_base_db_;
    // Each track's stored fader in dB, taken with track_level_ from one
    // mix_view() per callback: fader_db() reads it.
    std::unique_ptr<float[]> track_static_db_;
    std::unique_ptr<float[]> live_delta_;
    std::unique_ptr<float[]> auto_delta_db_;
    std::unique_ptr<float[]> held_from_;
    std::unique_ptr<float[]> held_moved_;
    // Where the next callback starts if it continues this one, looped, or
    // the playhead, stopped; this callback's start; whether it rolls.
    uint64_t auto_next_ = 0;
    uint64_t auto_start_ = 0;
    bool auto_rolling_ = false;
    // automation_targets()'s: a new plan or a playhead off where the last
    // callback left it, which the strips' lanes crossfade on as well.
    bool auto_jumped_ = false;
    // Whether any solo holds this callback, for a mute lane's reopening.
    bool mix_any_solo_ = false;
    std::unique_ptr<StripAutomation> strips_;
    bool auto_new_plan_ = true;
    // The roll has wrapped from B to A since it last started or jumped, in
    // the loop it wrapped in: only then did the frames a lagged lane reads
    // just after A come from the loop's end.
    bool auto_wrapped_ = false;
    uint64_t auto_loop_from_ = 0;
    uint64_t auto_loop_to_ = 0;
    // Live writes (ADR-0027 §3), per engine track, a bit per parameter:
    // what plays its live value instead of its lane this callback and last;
    // what a Latch touch has held since the roll began. Per track and
    // parameter, where a released Touch parameter's return began (kNoReturn:
    // none) and the value, in the lane's unit, it returns from.
    std::unique_ptr<uint8_t[]> auto_live_;
    std::unique_ptr<uint8_t[]> auto_live_last_;
    std::unique_ptr<uint8_t[]> auto_latched_;
    // The document track the last plan played on each engine track (0:
    // none), and room for auto_latched_ and auto_live_ while they move.
    std::unique_ptr<uint64_t[]> auto_owner_;
    std::unique_ptr<uint8_t[]> auto_moved_;
    static constexpr int64_t kNoReturn = INT64_MIN;
    std::unique_ptr<int64_t[]> return_at_;
    std::unique_ptr<float[]> return_from_;
    // Per track and parameter, in the lane's unit: the live value the last
    // live callback played, which a release returns from (the control
    // thread may already have put the static back in the atomic); and the
    // static a parameter with no lane returns to, read each callback.
    // live_moved_ is room for live_value_ while its tracks move;
    // return_at_moved_ and return_moved_ (from and to, interleaved) for a
    // return under way.
    std::unique_ptr<float[]> live_value_;
    std::unique_ptr<float[]> live_moved_;
    std::unique_ptr<float[]> return_to_;
    std::unique_ptr<int64_t[]> return_at_moved_;
    std::unique_ptr<float[]> return_moved_;
    uint32_t touch_return_frames_ = 0;
    std::unique_ptr<RingBuffer<AutomationWrite>> auto_writes_;
    std::atomic<uint64_t> auto_write_overruns_{0};
    std::atomic<uint64_t> auto_passes_ended_{0};
    std::atomic<uint64_t> auto_pass_now_{0};
    std::atomic<uint32_t> auto_unlatch_{0};
    uint32_t auto_unlatch_seen_ = 0;
    // forget_latches()'s last published epoch, and whether releases start no
    // return until a plan newer than it has played a callback (#302 B1): a
    // fader held through a Load is released by the Load, possibly only on
    // its plan's first callback when the previous plan's pending mix still
    // held it.
    std::atomic<uint64_t> auto_unlatch_epoch_{0};
    uint64_t unlatch_floor_ = 0;
    bool unlatch_quiet_ = false;
    uint64_t auto_pass_ = 0;
    uint64_t auto_pass_epoch_ = 0;   // AutomationWrite::epoch
    bool pass_rolling_ = false;

    // Sends and aux returns (ADR-0022). The atomics are the control
    // thread's to write; the rest the audio thread's.
    struct SendState {
        std::atomic<float> level{0.0f};
        std::atomic<float> pan{0.0f};
        std::atomic<bool> follow_pan{true};
        std::atomic<bool> mute{false};
        std::atomic<bool> pre{false};
    };
    struct AuxState {
        std::atomic<float> gain{1.0f};
        std::atomic<float> pan{0.0f};
        std::atomic<bool> mute{false};
        std::atomic<bool> solo{false};
    };
    // Which nodes and engine tracks feed a soloed aux this callback
    // (ADR-0024 §4), sized when the session is created.
    // solo_routes.cpp. Every route open, as with no aux soloed; then the
    // soloed returns' sources, and which of their outputs lead there.
    void open_solo_routes() noexcept SONORA_RT;
    void feeds_solo(const PlaybackPlan& plan) noexcept SONORA_RT;
    void keep_solo_routes(const PlaybackPlan& plan) noexcept SONORA_RT;
    // A send of a strip that only feeds the solo, going somewhere else.
    bool send_solo_cut(const PlaybackPlan& plan, const PlanEdge& edge,
                       uint32_t strip) const noexcept SONORA_RT;
    // What scales an automated fader besides its lanes.
    float fader_open(std::size_t e) const noexcept SONORA_RT {
        return track_open_[e] * track_vca_[e] * strip_dry_[e];
    }
    std::unique_ptr<uint8_t[]> keeps_node_;    // per node: carries a strip soloed for itself
    std::unique_ptr<uint8_t[]> feeds_only_;    // per strip, tracks then buses
    std::unique_ptr<float[]> strip_dry_;       // per strip: 0 while its output is cut
    // session_monitor.cpp: low latency monitoring's part of the callback.
    void begin_direct(const PlaybackPlan& plan) noexcept SONORA_RT;
    // Side 0 or 1 of the monitor pair from frame `offset`, or null.
    static float* monitor_output(const PlaybackPlan& plan, const backend::AudioBlock& block,
                                 uint32_t side, uint32_t offset) noexcept SONORA_RT;
    DirectMonitor direct_;
    std::unique_ptr<float[]> direct_bus_;      // per bus: its fader's gain this callback
    MonitorSection monitor_section_;
    std::unique_ptr<uint8_t[]> feeds_node_;    // per node
    std::unique_ptr<uint8_t[]> feeds_track_;   // per engine track
    std::unique_ptr<uint8_t[]> aux_solo_;      // per bus: the callback's one load
    uint32_t max_buses_ = 0;
    uint32_t send_states_ = 0;               // (tracks + max_buses) x kStripSendSlots
    std::unique_ptr<SendState[]> sends_;
    std::unique_ptr<AuxState[]> aux_;
    std::unique_ptr<float[]> send_gain_;     // per send, L and R, end of last block
    std::unique_ptr<float[]> send_target_;
    std::unique_ptr<uint64_t[]> send_stamp_; // the callback that last played it
    // The AuxSum's stable id it last fed: Assign Send keeps the slot and
    // changes the bus, and the new bus must hear it ramp in from silence.
    std::unique_ptr<uint32_t[]> send_dest_;
    // A track's send under its lanes (ADR-0027 §8), per send, this block:
    // bit kAutoVolume, a post-fader send under a volume lane; bit kAutoPan,
    // a follow-pan send under a pan lane. Its level, mute and open folded
    // in `g`; the fader and pan a bit leaves static (0 where a bit is set);
    // 1 when it crossfades from send_gain_ instead of playing the lanes.
    struct SendLane {
        float g = 0.0f;
        float fader = 0.0f;
        float pan = 0.0f;
        uint8_t bits = 0;
        uint8_t ramp = 0;
    };
    std::unique_ptr<SendLane[]> send_lane_;
    // lane_grid()'s memo, lane_grid_slots_ per engine track, direct-mapped
    // by grid index: a mix call's contiguous run of grid points never
    // evicts itself. An entry holds only within the mix call that wrote it
    // (`stamp`), since the lanes, a Touch return and the plan change
    // between calls.
    struct LaneGrid {
        uint64_t stamp = 0;
        int64_t t = 0;
        uint32_t row = 0;
        uint8_t have = 0;
        float gain = 0.0f;
        float pan_l = 0.0f;
        float pan_r = 0.0f;
    };
    std::unique_ptr<LaneGrid[]> lane_grid_;
    uint32_t lane_grid_slots_ = 1;
    uint64_t mix_stamp_ = 0;
    // Lane searches lane_param() ran, for a test to count.
    mutable uint64_t lane_evals_ = 0;
    // Set only by a test, before any callback: the per-call reference path.
    bool fresh_lanes_ = false;
    std::unique_ptr<float[]> aux_gain_;     // per bus, L and R, end of last block
    std::unique_ptr<float[]> aux_target_;
    std::unique_ptr<uint64_t[]> aux_stamp_;
    std::unique_ptr<float[]> aux_open_;      // per bus this block, as track_open_
    // Per strip (tracks, then buses), its chain's lag in this plan.
    std::unique_ptr<uint32_t[]> strip_lag_;
    std::unique_ptr<float[]> aux_level_;
    std::unique_ptr<float[]> aux_pan_;
    float bus_applied_ = 1.0f;
    float bus_target_ = 1.0f;
    uint64_t seen_epoch_ = 0;
    // A plan that moved tracks between engine tracks has just been adopted:
    // this block's faders start at their targets instead of ramping from
    // what another track left on the engine track (ADR-0023 §4). Per
    // engine track, only where the track changed, or where a plan carrying
    // a mix names none: a track left on its row ramps (#267 review L2).
    bool snap_mix_ = false;
    std::unique_ptr<uint8_t[]> snap_row_;
    // Per engine track, from the playing plan: a mono track whose chain an
    // insert widened (ADR-0367), panned as a stereo one (pans_stereo()).
    std::unique_ptr<uint8_t[]> track_wide_;
    // The strip filters (ADR-0371): one bank per engine track, sized and
    // set to the rate here, and the document track each last filtered: a
    // row that now plays another track starts from that track's settings
    // with clear state, never with the last one's ring.
    std::unique_ptr<dsp::TrackFilterBank[]> track_filters_;
    // The input trim and phase before them (ADR-0387), same rows and owners.
    std::unique_ptr<dsp::TrackInputStage[]> track_inputs_;
    static constexpr uint64_t kNoFilterOwner = ~uint64_t{0};
    std::unique_ptr<uint64_t[]> filter_owner_;
    std::unique_ptr<uint8_t[]> filter_channels_;
    void filter_source(const PlaybackPlan& plan, uint32_t e, bool stereo, float* const out[2],
                       uint32_t n) noexcept SONORA_RT;
    uint64_t expected_playhead_ = 0;
    bool reseek_ = true;
    uint32_t block_frames_ = 0;              // the whole block, for ramps
    uint32_t block_done_ = 0;                // frames of it already mixed
    // Frames of this block a roll plays before its roll end; the whole
    // block when it has none in it.
    uint32_t play_until_ = 0;
    std::atomic<float> varispeed_{1.0f};
    std::unique_ptr<float[]> vs_buf_;        // 2 x max_block: the source span
    bool vs_on_ = false;                     // this block plays off-speed
    double vs_ratio_ = 1.0;
    double vs_phase_ = 0.0;                  // fraction of a frame past the playhead

    std::atomic<float> bus_gain_{1.0f};
    std::unique_ptr<dsp::TrackMeter[]> track_meters_;   // one per engine track
    std::unique_ptr<dsp::TrackMeter[]> aux_meters_;     // one per engine bus
    dsp::TrackMeter master_meter_;
    MonitorTap monitor_tap_;
    BalanceTap balance_tap_;
    std::atomic<uint32_t> meter_reset_gen_{0};
    uint32_t meter_reset_seen_ = 0;     // audio thread only
    std::size_t meter_reset_next_ = ~std::size_t{0};  // audio thread; past the last meter: idle
    void step_meter_reset() noexcept SONORA_RT;
    std::atomic<uint64_t> misses_{0};
    // misses_ at the block's start, or at its last dropout mark (ADR-0306).
    uint64_t block_misses_ = 0;
    std::atomic<uint64_t> locates_dropped_{0};
    std::atomic<uint64_t> chain_bypassed_{0};
    std::atomic<uint64_t> invalid_plan_blocks_{0};
    std::atomic<uint64_t> boundary_overruns_{0};
    std::atomic<uint64_t> params_dropped_{0};
    std::atomic<uint64_t> unrun_chain_blocks_{0};
    std::atomic<uint64_t> silent_chain_blocks_{0};
    // Reset by start_recording() before it publishes the take; set by the
    // audio thread in the take's first block.
    std::atomic<uint64_t> take_origin_{kNoOrigin};
    // The running loop take's wraps, for ClosedTake::loop_wraps. Reset by
    // begin_take() before it publishes the take; written by the audio
    // thread alone.
    std::atomic<uint32_t> loop_wraps_{0};
    // The punched take whose capture_to the audio thread has passed, or 0.
    // Its only writer is the audio thread; begin_take() clears it before
    // the take it starts can be seen.
    std::atomic<uint32_t> punch_passed_{0};
    std::atomic<bool> input_only_{false};
    std::atomic<uint32_t> live_tracks_{0};
    // Whether the take the audio thread is in is a punch take: TrackPunch
    // applies to it. Set with the block's punch record, audio thread alone.
    bool take_punched_ = false;
    // set_roll_end(). The audio thread clears it with a compare-exchange
    // once it has stopped the roll, so an end the control thread sets for
    // the next roll meanwhile is kept.
    std::atomic<uint64_t> roll_end_{kNoRollEnd};
    // set_input_latency(). Stored only while no take runs, so the store is
    // ordered before the next take's publication, which the take's first
    // block reads it after.
    std::atomic<uint32_t> input_latency_{0};
    // The running take's L plus the plan's compensation, as begin_take()
    // latched them; a loop take's is its LoopRange::latency. Stored before
    // the take's publication, read by its first block.
    std::atomic<uint32_t> take_latency_total_{0};
    std::unique_ptr<LatencyProbe> probe_;
    std::unique_ptr<DevicePad> device_pad_;
    std::unique_ptr<Click> click_;
    // Odd while process() runs; each callback adds one on entry and one on
    // exit. stop() waits, after storing Stopped, for the callback in flight
    // to return, so none that read the take before the store is still
    // writing it when the files are closed. A count, not a flag: any change
    // proves that callback returned, so stop() never has to land in the gap
    // between two callbacks, which near full DSP load is far shorter than
    // its poll (PR #60, RT audit 1).
    std::atomic<uint64_t> callback_seq_{0};
    // process() bumps it on every callback; a lock-based fallback would put
    // a lock on the audio thread.
    static_assert(std::atomic<uint64_t>::is_always_lock_free,
                  "callback_seq_ must be lock-free");

    // --- the processing graph (ADR-0063), graph_session.cpp ---
    GraphScheduler* graph_sched_ = nullptr;   // graph_'s, or the injected one
    GraphWorkerPool* graph_pool_ = nullptr;   // graph_sched_ when it has workers
    GraphNodeWork* graph_work_ = nullptr;
    // A scheduler that may drop: anything but the built-in serial one.
    bool graph_parallel_ = false;
    // The adopted plan's levels hold (adopt_graph_plan()); else it is walked
    // serially.
    bool graph_levels_ok_ = false;
    std::unique_ptr<uint32_t[]> graph_list_;    // a level's parallel-safe nodes
    std::unique_ptr<uint64_t[]> graph_dropped_;  // per node: mix_stamp_ of its drop
    std::unique_ptr<float[]> graph_drop_buf_;    // per node x 2 x max_block
    std::unique_ptr<float[]> graph_last_;        // per node, L and R: last frame it played
    // True while mix_graph() runs levels: a worker that finds it false holds
    // a claim older than the plan it could read, and runs nothing.
    std::atomic<bool> graph_open_{false};
    // Per node index: 0, or armed for a claim, or claimed (graph_session.cpp).
    std::unique_ptr<std::atomic<uint32_t>[]> graph_arm_;
    std::unique_ptr<MixPass[]> graph_pass_;     // per node: the pass it was armed with
    // per node: the block graph_pass_ points at. A late worker outlives
    // process(), whose own AudioBlock is a stack local.
    std::unique_ptr<backend::AudioBlock[]> graph_block_;
    // Nodes a worker abandoned at a deadline is still in, and what it
    // writes. A worker holds one node at a time, so `nodes` entries is ample.
    struct GraphFlight {
        uint32_t node;
        uint32_t buffer;
        uint32_t track;  // engine track, or ~0u
    };
    std::unique_ptr<GraphFlight[]> graph_flight_;
    uint32_t graph_flights_ = 0;
    // What the in-flight list covers; audio thread only.
    std::unique_ptr<uint8_t[]> graph_fence_node_;
    std::unique_ptr<uint8_t[]> graph_fence_buf_;
    std::unique_ptr<uint8_t[]> graph_fence_track_;
    std::atomic<uint64_t> graph_fenced_{0};
    struct GraphParts;
    static void destroy_graph_parts(GraphParts* parts) noexcept;
    // Last, so destroyed first: the pool joins its workers before anything
    // they read is freed.
    std::unique_ptr<GraphParts, void (*)(GraphParts*)> graph_{nullptr, &destroy_graph_parts};
};

}  // namespace sonora
