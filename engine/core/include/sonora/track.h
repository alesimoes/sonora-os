// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include "sonora/ringbuffer.h"
#include "sonora/rt.h"
#include "sonora/wav_writer.h"
#include "sonora/wrap_sidecar.h"

namespace sonora {

// One recordable track. The audio callback touches only the atomics and the
// ring buffer; everything that can block lives on the disk thread.
class Track {
public:
    // The most channels one track records: a stereo pair (ADR-0391).
    static constexpr uint16_t kMaxCaptureWidth = 2;
    // An input that is there on no backend: it is heard and recorded as
    // silence.
    static constexpr uint32_t kNoInput = UINT32_MAX;

    Track(int id, std::string name, uint16_t channels, std::size_t ring_frames);

    int id() const { return id_; }
    const std::string& name() const { return name_; }
    uint16_t channels() const { return channels_; }

    // --- state the UI and the callback share ---
    bool rec_armed() const { return rec_armed_.load(std::memory_order_relaxed); }
    void set_rec_armed(bool v) { rec_armed_.store(v, std::memory_order_relaxed); }

    bool muted() const { return muted_.load(std::memory_order_relaxed); }
    void set_muted(bool v) { muted_.store(v, std::memory_order_relaxed); }

    float gain() const { return gain_.load(std::memory_order_relaxed); }
    void set_gain(float g) { gain_.store(g, std::memory_order_relaxed); }

    // -1 is hard left, +1 hard right. Mix state, read once per block and
    // ramped like gain (ADR-0009 §4.5).
    float pan() const { return pan_.load(std::memory_order_relaxed); }
    void set_pan(float p) { pan_.store(p, std::memory_order_relaxed); }

    // The document's gain and pan, which gain() and pan() hold too except
    // during a ride: what a Touch release returns to with no lane (ADR-0027
    // §8). Stored before the release clears touched(), so the audio thread
    // that sees the release sees the static it returns to, whichever order
    // the ride's value and the static reach gain() and pan().
    float static_gain() const { return static_gain_.load(std::memory_order_relaxed); }
    float static_pan() const { return static_pan_.load(std::memory_order_relaxed); }
    void set_static_gain(float g) { static_gain_.store(g, std::memory_order_relaxed); }
    void set_static_pan(float p) { static_pan_.store(p, std::memory_order_relaxed); }
    // The static and the value played, as a mix applied outside a ride does.
    void set_mix_gain(float g) {
        set_static_gain(g);
        set_gain(g);
    }
    void set_mix_pan(float p) {
        set_static_pan(p);
        set_pan(p);
    }

    bool soloed() const { return soloed_.load(std::memory_order_relaxed); }
    void set_soloed(bool v) { soloed_.store(v, std::memory_order_relaxed); }

    // What the VCAs this track is on do to it, linear (ADR-0048): the sum of
    // their gains in dB, and 0 while any of them is muted. Not the fader, so
    // the fader and its automation play as written; the audio thread
    // multiplies the two. 1 when no VCA holds the track.
    float vca_gain() const { return vca_gain_.load(std::memory_order_relaxed); }
    void set_vca_gain(float g) { vca_gain_.store(g, std::memory_order_relaxed); }

    // Another track's solo does not mute this one; its own mute still does.
    bool solo_safe() const { return solo_safe_.load(std::memory_order_relaxed); }
    void set_solo_safe(bool v) { solo_safe_.store(v, std::memory_order_relaxed); }

    // TrackPunch (ADR-0043): off, an armed track sits a punch take out -- no
    // file, playback heard -- and records in plain takes as usual. Read by
    // begin_take() and, per block, by the audio thread.
    bool punch_enabled() const { return punch_enabled_.load(std::memory_order_relaxed); }
    void set_punch_enabled(bool v) { punch_enabled_.store(v, std::memory_order_relaxed); }
    // The strip's high-pass and low-pass (ADR-0371), as
    // dsp::pack_track_filters() packs them: one word, so the audio thread
    // never reads a frequency without its switch. 0: both out. Its top bits
    // are the input trim and phase (dsp::pack_track_input(), ADR-0387).
    uint64_t filters() const { return filters_.load(std::memory_order_relaxed); }
    void set_filters(uint64_t word) { filters_.store(word, std::memory_order_relaxed); }
    // Whether this track records in the running punch take: fixed by
    // begin_take() when it decides which tracks get a file, so a TrackPunch
    // flipped part way neither stops a file nor opens a window without one.
    bool in_punch_take() const { return in_punch_take_.load(std::memory_order_relaxed); }
    void set_in_punch_take(bool v) { in_punch_take_.store(v, std::memory_order_relaxed); }

    // What the track sends to the monitor bus. Auto: the input while armed
    // and stopped or recording, playback otherwise (session-format.md).
    enum class Monitor : uint8_t { Auto = 0, Input = 1, Off = 2 };
    Monitor monitor() const { return monitor_.load(std::memory_order_relaxed); }
    void set_monitor(Monitor m) { monitor_.store(m, std::memory_order_relaxed); }

    // model::AutomationMode, in its order (ADR-0027 §1). Off plays the
    // static gain and pan; Read, Touch and Latch play the plan's lanes.
    // Trim and WriteTrim add the fader's movement to the volume lane's
    // offsets (ADR-0373).
    enum class Automation : uint8_t {
        Off = 0, Read = 1, Touch = 2, Latch = 3, Write = 4, Trim = 5, WriteTrim = 6
    };
    Automation automation() const { return automation_.load(std::memory_order_relaxed); }
    void set_automation(Automation a) { automation_.store(a, std::memory_order_relaxed); }

    // The parameters the operator holds, a bit per PlanAutoParam (ADR-0027
    // §3): in Touch, Latch and Write each plays gain() or pan() instead of
    // its lane while held, and is written while the transport rolls.
    // Control thread writes; the callback reads once per block. A release
    // is ordered after the static_gain() and static_pan() stored before it.
    uint8_t touched() const { return touched_.load(std::memory_order_acquire); }
    void set_touched(uint8_t param, bool held) {
        const auto bit = static_cast<uint8_t>(1u << param);
        if (held) {
            touched_.fetch_or(bit, std::memory_order_relaxed);
        } else {
            touched_.fetch_and(static_cast<uint8_t>(~bit), std::memory_order_release);
        }
    }
    void set_touched_bits(uint8_t bits) { touched_.store(bits, std::memory_order_relaxed); }

    // The backend input this track meters, captures and monitors: its
    // document track's, so a track moved to another engine track keeps its
    // input (ADR-0023 §4). Its own index until the control thread sets it.
    // Read once per block; never changed for an armed track during a take.
    uint32_t input() const { return input_.load(std::memory_order_relaxed); }
    void set_input(uint32_t channel) { input_.store(channel, std::memory_order_relaxed); }

    // A stereo track's second input, and how many of the two it captures and
    // monitors, 1 or 2 (ADR-0391). Set, read and left alone during a take as
    // input() is.
    uint32_t input_right() const { return input_right_.load(std::memory_order_relaxed); }
    uint16_t capture_width() const { return capture_width_.load(std::memory_order_relaxed); }
    void set_inputs(uint32_t left, uint32_t right, uint16_t width) {
        input_right_.store(right, std::memory_order_relaxed);
        capture_width_.store(width >= kMaxCaptureWidth ? kMaxCaptureWidth : uint16_t{1},
                             std::memory_order_relaxed);
        set_input(left);
    }

    // The channels of the file begin_take() opened for the newest take,
    // stored before the transport's Recording store releases it. The audio
    // thread takes it when a window opens and keeps it until the window
    // closes, so what it writes always has the file's own channels.
    uint16_t take_width() const { return take_width_.load(std::memory_order_relaxed); }
    void set_take_width(uint16_t width) { take_width_.store(width, std::memory_order_relaxed); }

    // The PlaybackPlan::mix_serial whose mix the atomics above hold
    // (ADR-0023 §4). Stored with release after them, so an audio thread that
    // reads it with acquire and finds its plan's serial reads that mix.
    uint32_t mix_serial() const { return mix_serial_.load(std::memory_order_acquire); }
    void set_mix_serial(uint32_t serial) { mix_serial_.store(serial, std::memory_order_release); }

    // Peak since the last read, for the meters. Reading clears it.
    float take_peak() { return peak_.exchange(0.0f, std::memory_order_relaxed); }
    void report_peak(float p) noexcept SONORA_RT;

    // Incremented by the callback when the ring buffer had no room, which
    // means the disk thread fell behind and samples were lost.
    uint32_t overruns() const { return overruns_.load(std::memory_order_relaxed); }
    void note_overrun() { overruns_.fetch_add(1, std::memory_order_relaxed); }

    // Two files per track, so the next take's is open before the running
    // one closes (timeline-model.md, "Closing a take while rolling").
    //
    // A slot's take number is how its writer changes hands. 0: free, the
    // control thread's to open. Non-zero: the control thread has opened the
    // file for that take and published it with a release store; from then
    // the disk thread alone writes and closes it, starting at the take's
    // open boundary record, and stores 0 with release once the file is
    // closed. The control thread touches a slot's writer again only after
    // seeing 0 with acquire, or once the disk thread has been joined. The
    // audio thread never reads either.
    static constexpr int kWriterSlots = 2;
    int slot_take(int slot) const { return slot_take_[slot].load(std::memory_order_acquire); }
    // With the take, its Transport::Word::start: a take in another session
    // folder can have the number of one whose late records are still
    // coming (ADR-0018 §1), and only the start tells them apart. Stored
    // before the take, so a reader that saw the take with acquire sees it.
    void set_slot_take(int slot, int take, uint32_t start = 0) {
        slot_start_[slot].store(start, std::memory_order_relaxed);
        slot_take_[slot].store(take, std::memory_order_release);
    }
    uint32_t slot_start(int slot) const { return slot_start_[slot].load(std::memory_order_relaxed); }
    WavWriter& writer(int slot) { return writers_[slot]; }
    // A loop take's wrap list, beside its writer and handed over with it
    // (ADR-0016 §2). Not open for any other take.
    WrapSidecar& sidecar(int slot) { return sidecars_[slot]; }
    // The control thread's: the slot of the take it opened last, which
    // start_recording() reuses when it is free, so a limit set on writer()
    // between takes applies to the next one.
    WavWriter& writer() { return writers_[current_slot_]; }
    int current_slot() const { return current_slot_; }
    void set_current_slot(int slot) { current_slot_ = slot; }

    // The control thread's: the document track this engine track records
    // for, 0 if none is known. A take's file names it in its Description,
    // so recovery finds the track after a reorder, which the position alone
    // would not survive.
    uint64_t document_id() const { return document_id_; }
    void set_document_id(uint64_t id) { document_id_ = id; }

    // Written by the audio thread, inside a take's capture window only;
    // read by the disk thread; never reset (Session::process()). Interleaved
    // at the window's width, whole frames only.
    RingBuffer<float>& capture_ring() { return *capture_ring_; }

private:
    const int id_;
    const std::string name_;
    const uint16_t channels_;

    std::unique_ptr<RingBuffer<float>> capture_ring_;
    WavWriter writers_[kWriterSlots];
    WrapSidecar sidecars_[kWriterSlots];
    std::atomic<int> slot_take_[kWriterSlots] = {{0}, {0}};
    std::atomic<uint32_t> slot_start_[kWriterSlots] = {{0}, {0}};
    int current_slot_ = 0;
    uint64_t document_id_ = 0;

    std::atomic<bool> rec_armed_{false};
    std::atomic<bool> muted_{false};
    std::atomic<float> gain_{1.0f};
    std::atomic<float> pan_{0.0f};
    std::atomic<float> static_gain_{1.0f};
    std::atomic<float> static_pan_{0.0f};
    std::atomic<bool> soloed_{false};
    std::atomic<bool> solo_safe_{false};
    std::atomic<float> vca_gain_{1.0f};
    std::atomic<bool> punch_enabled_{true};
    std::atomic<bool> in_punch_take_{true};
    std::atomic<uint64_t> filters_{0};
    std::atomic<Monitor> monitor_{Monitor::Auto};
    std::atomic<Automation> automation_{Automation::Read};
    std::atomic<uint8_t> touched_{0};
    std::atomic<uint32_t> input_;
    std::atomic<uint32_t> input_right_{kNoInput};
    std::atomic<uint16_t> capture_width_{1};
    std::atomic<uint16_t> take_width_{1};
    std::atomic<uint32_t> mix_serial_{0};
    std::atomic<float> peak_{0.0f};
    std::atomic<uint32_t> overruns_{0};
};

static_assert(std::atomic<Track::Monitor>::is_always_lock_free, "monitor_");
static_assert(std::atomic<Track::Automation>::is_always_lock_free, "automation_");
static_assert(std::atomic<uint8_t>::is_always_lock_free, "touched_");

// The callback touches each of these every period; a lock behind any of
// them would be a lock on the audio thread.
static_assert(std::atomic<float>::is_always_lock_free, "peak_, gain_");
static_assert(std::atomic<bool>::is_always_lock_free, "rec_armed_");
static_assert(std::atomic<uint32_t>::is_always_lock_free, "overruns_");
static_assert(std::atomic<uint16_t>::is_always_lock_free, "capture_width_, take_width_");
static_assert(std::atomic<uint64_t>::is_always_lock_free, "filters_");

}  // namespace sonora
