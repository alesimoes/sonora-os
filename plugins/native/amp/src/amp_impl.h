// SPDX-License-Identifier: GPL-3.0-or-later
//
// The amp's one class, split by thread: amp.cpp is the audio thread
// (render, reset, the hand-over), loader.cpp the control threads (loads,
// prepare, the file slot, the class-E timing).
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "cab_cuts.h"
#include "cab_stage.h"
#include "chain.h"
#include "head_switch.h"
#include "heads/head_engine.h"
#include "sonora/ampcab/nam_file.h"
#include "sonora/cabinets/rig.h"
#include "sonora/native/amp.h"
#include "sonora/native/cab.h"
#include "sonora/native/files.h"
#include "sonora/native/response.h"
#include "voice_engine.h"

namespace sonora::native::amp {

// rig_response.cpp: the panel's curve of a head's cabinet, and its declaration.
const ResponseModel* rig_response() noexcept;
const UiHints* rig_ui_hints() noexcept;

// One of the two hand-over slots. A null chain is "no capture".
struct Slot {
    std::unique_ptr<ModelChain> chain;
    float trim = 1.0f;  // the normalisation gain, applied when "normalise" is on
};

class AmpImpl final : public Amp, public FileSlots {
public:
    // `builtin`: play the compiled-in capture while no other is held (amp.h).
    explicit AmpImpl(bool builtin);

    // Control threads (loader.cpp).
    LoadResult load_capture(CaptureSource source, std::string& message) override;
    LoadResult load_nam(const ampcab::NamModel& model, std::string& message) override;
    LoadResult clear_capture() override;
    std::string notice() const override;
    Status status() const override;
    void set_budget(Budget budget) override { budget_ = budget; }
    void set_timing_clock(std::shared_ptr<TimingClock> clock) override { clock_ = std::move(clock); }
    // cabinet.cpp.
    LoadResult load_ir(const float* ir, std::size_t frames, double ir_rate) override;
    void set_ir_reader(IrReader reader) override { ir_reader_ = reader; }

    FileSlots* files() noexcept override { return this; }
    const FileSlots* files() const noexcept override { return this; }
    // "model", and "ir" once a reader is set.
    std::uint32_t slot_count() const noexcept override { return has_voices_ && ir_reader_ != nullptr ? 2 : 1; }
    const FileSlotInfo& slot(std::uint32_t index) const noexcept override;
    bool load(std::uint32_t index, const std::string& path, std::string& error) override;
    std::string path(std::uint32_t index) const override;

    // Only the plugin's amp has heads, so only it has a cabinet to draw.
    const UiHints* ui_hints() const noexcept override { return has_voices_ ? rig_ui_hints() : nullptr; }
    const ResponseModel* response() const noexcept override { return has_voices_ ? rig_response() : nullptr; }

protected:
    bool on_prepare() override;
    void on_reset() noexcept override;
    void on_param(std::uint32_t index, bool jump) noexcept override;  // head_off.cpp
    void render(const float* const* in, float* const* out, const float* const* sidechain,
                std::uint32_t sidechain_channels, std::uint32_t frames) noexcept override;

private:
    enum class Phase { Steady, Out, Hold, In };

    // loader.cpp; load_mutex_ held.
    bool build_slot(const CaptureSource& src, double session_rate, std::uint32_t max_frames, Slot& slot,
                    Status& status, std::string& message);
    std::uint32_t default_latency() const;
    void size_buffers(std::uint32_t latency);
    // prepare()'s start: `src` built into the first slot and described by
    // status_. False with `message` set when it is refused.
    bool start_with(const CaptureSource& src, std::uint32_t& latency, std::string& message);
    CaptureSource builtin_source() const;

    // voice_render.cpp: prepare()'s other start (load_mutex_ held), and the
    // audio thread while a voice plays.
    bool start_voice(std::uint32_t& latency);
    VoiceKnobs knobs_after(std::uint32_t frames) noexcept;
    // Null when the head and its cabinet are ready, else the reason.
    const char* start_head(std::uint32_t voice);
    HeadKnobs head_knobs_after(std::uint32_t frames) noexcept;
    void render_voice(const float* const* in, float* const* out, std::uint32_t frames) noexcept;

    // head_off.cpp: prepare()'s last step, after the voice or the capture; and
    // the audio thread while the head is not all that is heard. `wet` is the
    // amplifier's and becomes the wet path; `bare`, the input as late as it,
    // is used up.
    void prepare_head_off(std::uint32_t latency);
    void mix_head_off(float* const* wet, float* const* bare, std::uint32_t frames) noexcept;

    // amp.cpp; audio thread.
    std::uint32_t phase_len() const noexcept { return phase_ == Phase::Hold ? hold_len_ : fade_len_; }
    double phase_gain(std::uint32_t i) const noexcept;
    void advance_phase(std::uint32_t frames) noexcept;

    // cabinet.cpp: the one cabinet, for a head and for "head_on" off. Ready
    // (cab_active_) or the reason; prepare()'s, load_mutex_ held.
    const char* start_cabinet(const cabinets::Rig& r);
    // Audio thread.
    void play_cabinet(float* const* io, std::uint32_t frames) noexcept SONORA_RT;
    void reset_cabinet() noexcept SONORA_RT;
    void move_cut(std::uint32_t index, bool jump) noexcept SONORA_RT;
    // A cabinet that only the bare input plays rests while the amplifier is
    // alone: it is left empty, so nothing old is heard when it plays again.
    void rest_cabinet() noexcept SONORA_RT;
    // Each block the cabinet is not played.
    void idle_cabinet() noexcept SONORA_RT;
    bool load_ir_file(const std::string& path, std::string& error);  // file_mutex_ held
    LoadResult clear_ir();

    Budget budget_;
    std::shared_ptr<TimingClock> clock_ = system_timing_clock();

    mutable std::mutex file_mutex_;  // control threads; held across a whole file load
    std::string path_;

    // The compiled-in capture, parsed once when the amp is made; null for
    // make_amp() and when the bytes do not parse (notice_ then says why).
    std::shared_ptr<const ampcab::NamModel> builtin_;

    mutable std::mutex load_mutex_;  // control threads only; never taken by render()
    bool prepared_ = false;
    bool has_source_ = false;
    CaptureSource source_;  // the capture prepare() rebuilds
    Status status_;
    std::string notice_;
    bool notice_is_builtin_ = false;  // notice_ is the built-in capture's refusal at prepare()

    Slot slots_[2];
    std::atomic<Slot*> pending_{nullptr};  // loader -> audio
    std::atomic<Slot*> idle_{nullptr};     // audio -> loader
    Slot* cur_ = nullptr;                  // audio thread only
    Slot* incoming_ = nullptr;

    // The dry path, delayed by the latency so the mix lines up with the wet.
    std::vector<float> dry_;  // [channel][dry_len_]
    std::uint32_t dry_len_ = 1, dry_pos_ = 0;
    std::vector<float> mono_, wet_;  // [max_frames]
    // The capture's block per channel, [max_frames] each: the dry path, that
    // under the input gain, and what the head's switch makes of the two.
    static constexpr std::uint32_t kMaxChannels = VoiceEngine::kMaxChannels;
    std::vector<float> late_[kMaxChannels], bare_[kMaxChannels], mixed_[kMaxChannels];

    // Set by prepare(), read by the audio thread: a voice, not the capture.
    bool has_voices_ = false;   // the plugin's parameter table (amp.h)
    bool voice_active_ = false;
    VoiceEngine engine_;
    bool head_active_ = false;  // with voice_active_: head_ plays, not engine_
    HeadEngine head_;
    // cab_ is ready: behind head_, and for every voice when the head is off.
    bool cab_active_ = false;
    cab::CabStage cab_;
    cab::CabCuts cuts_;  // behind cab_; box_ has its own
    // With "cab_box" off the shape, AS Cab itself plays in cab_'s place, so
    // the two agree to the sample. Made by prepare(), else null.
    std::unique_ptr<Cab> box_;
    bool low_moved_ = false, high_moved_ = false;  // to send box_; audio thread
    std::vector<float> ir_;                        // the own response; load_mutex_
    double ir_rate_ = 0.0;
    IrReader ir_reader_ = nullptr;
    std::string ir_path_;  // file_mutex_
    HeadSwitch switch_;  // all on, always, for make_amp()
    std::string voice_notice_;  // the notice_ start_voice() wrote; load_mutex_

    Phase phase_ = Phase::Steady;
    std::uint32_t fpos_ = 0, fade_len_ = 16, hold_len_ = 16;
    std::vector<double> fade_;  // raised cosine, 1 -> 0
};

}  // namespace sonora::native::amp
