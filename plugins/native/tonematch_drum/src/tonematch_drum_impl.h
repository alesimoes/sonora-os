// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum's one class, split by thread: tonematch_drum.cpp is the
// audio thread (render, reset), loader.cpp the control threads (loads with
// the eco fallback, prepare, the file slot, status), state.cpp the saved
// state and the stage strip.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "sonora/ampcab/nam_file.h"
#include "sonora/native/amp.h"
#include "sonora/native/files.h"
#include "sonora/native/tonematch_drum.h"
#include "shape.h"
#include "trim_eq.h"

namespace sonora::native::tonematch_drum {

namespace tmd = ::sonora::tonematch_drum;

class TonematchDrumImpl final : public TonematchDrum, public FileSlots {
public:
    TonematchDrumImpl();

    // Control threads (loader.cpp, state.cpp).
    LoadResult load_models(const ampcab::NamModel& feather, const ampcab::NamModel* eco,
                           std::string& message) override;
    LoadResult load_timbre(const tmd::PluginState& state, const std::string& session_dir,
                           std::string& message) override;
    LoadResult clear_model() override;
    LoadResult apply_state(const tmd::PluginState& state, const std::string& session_dir,
                           std::string& message) override;
    tmd::PluginState capture_state() const override;
    std::vector<tmd::StageStatus> stages() const override;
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
    void render(const float* const* in, float* const* out, const float* const* sidechain,
                std::uint32_t sidechain_channels, std::uint32_t frames) noexcept override;

private:
    // loader.cpp; load_mutex_ held. The variants "timbre_variant" allows,
    // in order; the amp's hand-over publishes the first that fits class E.
    LoadResult try_variants(std::string& message);
    // loader.cpp; load_mutex_ held. Records the models and selects.
    LoadResult install(std::shared_ptr<const ampcab::NamModel> feather, std::shared_ptr<const ampcab::NamModel> eco,
                       std::string& message);
    // tonematch_drum.cpp: the controls' targets, as plain values.
    ShapeControls shape_controls() const noexcept SONORA_RT;
    void jump_stages() noexcept SONORA_RT;
    // state.cpp: the class and the parameters, no assets, no lock.
    tmd::PluginState params_state() const;

    std::unique_ptr<Amp> amp_;  // the Timbre network and its hand-over, at unity

    mutable std::mutex file_mutex_;  // control threads; held across a whole file load
    std::string path_;

    mutable std::mutex load_mutex_;  // control threads only; never taken by render()
    std::shared_ptr<const ampcab::NamModel> feather_, eco_;
    Variant playing_ = Variant::None;
    std::string notice_;
    Budget budget_;
    // The saved state's class and assets (capture_state() returns them).
    tmd::DrumClass cls_ = tmd::DrumClass::Kick;
    bool has_timbre_ = false;
    ::sonora::tonematch::ToneModelAsset timbre_;
    bool has_voice_ = false;
    tmd::VoiceAsset voice_;

    // Audio thread.
    ShapeStage shape_;
    TrimEq eq_;
    std::vector<float> mono_;       // [max_frames]
    std::vector<float> ahead_;      // [ahead_len_], the Aligned look-ahead line (mono)
    std::uint32_t ahead_len_ = 1, ahead_pos_ = 0;
    std::vector<float> dry_;        // [channel][dry_len_], the input delayed by the latency
    std::uint32_t dry_len_ = 1, dry_pos_ = 0;
};

}  // namespace sonora::native::tonematch_drum
