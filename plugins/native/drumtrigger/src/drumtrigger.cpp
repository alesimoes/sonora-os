// SPDX-License-Identifier: GPL-3.0-or-later
//
// The contract's processor (ADR-0400, slice S0): it loads and checks a kit,
// reports the latency it will have, and passes the track dry by exactly that
// much. That is also what the finished plugin does with no kit. S2 puts the
// detector and the player in render().
#include "sonora/native/drumtrigger.h"

#include <algorithm>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "descriptor.h"
#include "sonora/drumkit/kit_file.h"

namespace sonora::native {

namespace {

using namespace drumtrigger;

const FileSlotInfo kKitSlot = {"kit", "Drum kit", drumkit::kKitExtension};

class DrumTrigger final : public ProcessorBase, public FileSlots {
public:
    DrumTrigger() : ProcessorBase(drumtrigger::descriptor()) { publish_levels(kMeterIn, kMeterOut); }

    const UiHints* ui_hints() const noexcept override { return &drumtrigger::ui(); }
    FileSlots* files() noexcept override { return this; }
    const FileSlots* files() const noexcept override { return this; }

    std::uint32_t slot_count() const noexcept override { return 1; }
    const FileSlotInfo& slot(std::uint32_t) const noexcept override { return kKitSlot; }

    bool load(std::uint32_t index, const std::string& path, std::string& error) override {
        if (index != 0) {
            error = "no such file slot";
            return false;
        }
        drumkit::DrumKit kit;
        if (!path.empty() && !drumkit::read_kit(path, kit, error)) return false;
        std::lock_guard<std::mutex> lock(kit_mutex_);
        kit_ = std::move(kit);
        path_ = path;
        return true;
    }

    std::string path(std::uint32_t) const override {
        std::lock_guard<std::mutex> lock(kit_mutex_);
        return path_;
    }

protected:
    bool on_prepare() override {
        const bool aligned = value(kTiming) >= 0.5f;
        delay_ = aligned ? aligned_latency(sample_rate()) : 0;
        lines_.assign(channels(), std::vector<float>(delay_, 0.0f));
        at_ = 0;
        set_latency(delay_);
        return true;
    }

    void on_reset() noexcept override {
        for (auto& line : lines_) std::fill(line.begin(), line.end(), 0.0f);
        at_ = 0;
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        if (delay_ == 0) {
            for (std::uint32_t c = 0; c < channels(); ++c) std::copy_n(in[c], frames, out[c]);
            return;
        }
        for (std::uint32_t c = 0; c < channels(); ++c) {
            float* line = lines_[c].data();
            std::uint32_t at = at_;
            for (std::uint32_t i = 0; i < frames; ++i) {
                out[c][i] = line[at];
                line[at] = in[c][i];
                if (++at == delay_) at = 0;
            }
        }
        at_ = (at_ + frames) % delay_;
    }

    void on_publish(Telemetry& t) noexcept override {
        t.meter(kMeterKey, -120.0f);
        t.meter(kMeterHitLevel, -120.0f);
        t.meter(kMeterHitKind, static_cast<float>(HitKind::None));
        t.meter(kMeterHitCount, 0.0f);
        t.meter(kMeterSuggestOffset, 0.0f);
        t.meter(kMeterSuggestPolarity, 0.0f);
    }

private:
    // Control threads only; render() does not look at the kit yet.
    mutable std::mutex kit_mutex_;
    drumkit::DrumKit kit_;
    std::string path_;

    std::vector<std::vector<float>> lines_;
    std::uint32_t delay_ = 0;
    std::uint32_t at_ = 0;
};

}  // namespace

std::unique_ptr<ProcessorBase> make_drumtrigger() { return std::make_unique<DrumTrigger>(); }

}  // namespace sonora::native
