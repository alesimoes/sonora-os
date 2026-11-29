// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match's one class, split by thread: tonematch.cpp is the audio
// thread (render, reset), loader.cpp the control threads (loads with the
// eco fallback, prepare, the file slot, status).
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

    FileSlots* files() noexcept override { return this; }
    const FileSlots* files() const noexcept override { return this; }
    std::uint32_t slot_count() const noexcept override { return 1; }
    const FileSlotInfo& slot(std::uint32_t) const noexcept override;
    bool load(std::uint32_t index, const std::string& path, std::string& error) override;
    std::string path(std::uint32_t) const override;

protected:
    bool on_prepare() override;
    void on_reset() noexcept override;
    void on_param(std::uint32_t index, bool jump) noexcept override;
    void render(const float* const* in, float* const* out, const float* const* sidechain,
                std::uint32_t sidechain_channels, std::uint32_t frames) noexcept override;

private:
    // loader.cpp; load_mutex_ held. Tries the variants the control allows,
    // in order; the amp's hand-over publishes the first that fits class E.
    LoadResult try_variants(std::string& message);
    void size_buffers(std::uint32_t latency);
    // tonematch.cpp: the EQ at its controls' targets, no ramp.
    void jump_eq() noexcept SONORA_RT;

    // The network and its hand-over, and the cabinet: owned, prepared mono,
    // driven with their own controls at unity (tonematch.h).
    std::unique_ptr<Amp> amp_;
    std::unique_ptr<Cab> cab_;

    mutable std::mutex file_mutex_;  // control threads; held across a whole file load
    std::string path_;

    mutable std::mutex load_mutex_;  // control threads only; never taken by render()
    std::shared_ptr<const ampcab::NamModel> model_, eco_;
    Variant playing_ = Variant::None;
    std::string notice_;
    Budget budget_;

    std::atomic<bool> has_ir_{false};  // loader -> audio

    // Audio thread.
    GateStage gate_;
    TrimEq eq_;
    std::vector<float> mono_, cabbed_;  // [max_frames]
    std::vector<float> dry_;            // [channel][dry_len_], the input delayed by the latency
    std::uint32_t dry_len_ = 1, dry_pos_ = 0;
};

}  // namespace sonora::native::tonematch
