// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match's one class, split by thread: tonematch.cpp is the audio
// thread (render, reset), loader.cpp the control threads (loads with the
// eco fallback, prepare, the file slots, status).
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "sonora/ampcab/nam_file.h"
#include "sonora/native/amp.h"
#include "sonora/native/cab.h"
#include "sonora/native/files.h"
#include "sonora/native/tonematch.h"
#include "sonora/tonematch/asset_store.h"
#include "stages.h"

namespace sonora::native::tonematch {

class TonematchImpl final : public Tonematch, public FileSlots {
public:
    TonematchImpl();

    // Control threads (loader.cpp).
    LoadResult load_models(const ampcab::NamModel& model, const ampcab::NamModel* eco,
                           std::string& message) override;
    LoadResult load_asset_file(const std::string& nam_path, std::string& message) override;
    LoadResult clear_model() override;
    bool load_cab_ir(const float* ir, std::size_t frames, double rate) override;
    std::string notice() const override;
    Status status() const override;
    void set_budget(Budget budget) override;

    const UiHints* ui_hints() const noexcept override;
    FileSlots* files() noexcept override { return this; }
    const FileSlots* files() const noexcept override { return this; }
    std::uint32_t slot_count() const noexcept override { return kSlotCount; }
    const FileSlotInfo& slot(std::uint32_t index) const noexcept override;
    bool load(std::uint32_t index, const std::string& path, std::string& error) override;
    std::string path(std::uint32_t) const override;

protected:
    bool on_prepare() override;
    void on_reset() noexcept override;
    void on_publish(Telemetry& telemetry) noexcept override;
    void on_param(std::uint32_t index, bool jump) noexcept override;
    void render(const float* const* in, float* const* out, const float* const* sidechain,
                std::uint32_t sidechain_channels, std::uint32_t frames) noexcept override;

private:
    // loader.cpp; load_mutex_ held. Tries the variants the control allows,
    // in order; the amp's hand-over publishes the first that fits class E.
    LoadResult try_variants(std::string& message);
    // loader.cpp; file_mutex_ held.
    LoadResult load_asset_with(const std::string& nam_path, const ::sonora::tonematch::AssetFiles& files,
                               std::string& message);
    LoadResult attach_eco(const ::sonora::tonematch::AssetFiles& files);
    bool load_model_slot(const std::string& path, std::string& error);
    bool load_companion_slot(std::uint32_t index, const std::string& path, std::string& error);
    void size_buffers(std::uint32_t latency);
    // tonematch.cpp: the EQs at their controls' targets, no ramp.
    void jump_eq() noexcept SONORA_RT;
    // loader.cpp; load_mutex_ held. Which network is heard, and whether any
    // is, for the audio thread (heard_).
    void set_playing(Variant v);

    // The network and its hand-over, and the cabinet: owned, prepared mono,
    // driven with their own controls at unity (tonematch.h).
    std::unique_ptr<Amp> amp_;
    std::unique_ptr<Cab> cab_;

    mutable std::mutex file_mutex_;  // control threads; held across a whole file load
    std::string path_;
    std::string eco_slot_, card_slot_;         // what the two companion slots were given
    ::sonora::tonematch::AssetFiles used_;    // the companions found for path_

    mutable std::mutex load_mutex_;  // control threads only; never taken by render()
    std::shared_ptr<const ampcab::NamModel> model_, eco_;
    Variant playing_ = Variant::None;
    std::string notice_;
    Budget budget_;

    std::atomic<bool> has_ir_{false};  // loader -> audio
    std::atomic<bool> heard_{false};   // loader -> audio: a network is (about to be) heard

    // Audio thread.
    GateStage gate_;
    TrimEq eq_;
    std::vector<float> mono_, cabbed_;  // [max_frames]
    std::vector<float> dry_;            // [channel][dry_len_], the input delayed by the latency
    std::uint32_t dry_len_ = 1, dry_pos_ = 0;

    // With no model there is no amplifier to sum the input into, so each
    // channel keeps its own signal: its own gate, the input gain, the
    // latency a model would cost, its own trim EQ (tonematch.h). `pass_` is
    // how much of that path is heard, 1 with no model and 0 with one, moved
    // over kFadeMs when a model arrives or leaves.
    static constexpr std::uint32_t kMaxChannels = 2;
    GateStage pass_gate_[kMaxChannels];
    TrimEq pass_eq_[kMaxChannels];
    std::vector<float> pass_in_;    // [channel][max_frames], gated and gained
    std::vector<float> pass_line_;  // [channel][dry_len_], that, delayed by the latency
    double pass_ = 1.0, pass_step_ = 1.0;
};

}  // namespace sonora::native::tonematch
