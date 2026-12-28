// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Drum Trigger (ADR-0400): the processor around the trigger (trigger.h).
// The kit is read and made ready on a control thread and handed to the audio
// thread by pointer (kit_slot.h). With no kit, or none for the chosen drum,
// the track passes untouched, delayed by latency() and nothing else.
#include "sonora/native/drumtrigger.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "descriptor.h"
#include "kit_slot.h"
#include "sonora/drumkit/kit_file.h"
#include "sonora/dsp/math.h"
#include "trigger.h"

namespace sonora::native {

namespace {

using namespace drumtrigger;

const FileSlotInfo kKitSlot = {"kit", "Drum kit", drumkit::kKitExtension};
constexpr std::uint32_t kMaxCh = 2;

// The smoothed parameters the trigger reads.
constexpr std::uint32_t kTriggerParams[] = {kThreshold, kReject, kRetrigger, kDynamics, kRefLevel, kOffset, kLength};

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
        if (prepared_) slot_.publish(dt::make_play_kit(kit_, sample_rate(), tune_));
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
        trigger_.prepare(sample_rate(), delay_);
        {
            std::lock_guard<std::mutex> lock(kit_mutex_);
            tune_ = value(kTune);
            slot_.install(dt::make_play_kit(kit_, sample_rate(), tune_));
            prepared_ = true;
        }
        set_latency(delay_);
        return true;
    }

    void on_reset() noexcept override {
        for (auto& line : lines_) std::fill(line.begin(), line.end(), 0.0f);
        at_ = 0;
        frame_ = 0;
        key_peak_ = 0.0f;
        trigger_.reset();
    }

    void render(const float* const* in, float* const* out, const float* const* sc, std::uint32_t,
                std::uint32_t frames) noexcept override {
        slot_.update(trigger_.uses(slot_.draining()));
        const dt::PlayKit* kit = slot_.current();
        const std::uint32_t chs = channels();
        const auto listen = transport().offline ? Listen::Off : static_cast<Listen>(static_cast<std::uint8_t>(value(kListen)));

        dt::Controls c;
        c.drum = static_cast<drumkit::Drum>(static_cast<std::uint8_t>(value(kDrum) + 0.5f));
        c.key_mode = static_cast<KeyMode>(static_cast<std::uint8_t>(value(kKeyMode)));
        c.polarity = value(kPolarity) >= 0.5f ? -1.0f : 1.0f;
        const bool playable = kit != nullptr && !kit->drum[drumkit::drum_index(c.drum)].empty();
        bool moving = false;
        for (std::uint32_t p : kTriggerParams) moving = moving || smoother(p).moving();
        if (!moving) controls(c);

        for (std::uint32_t i = 0; i < frames; ++i) {
            if (moving) {
                for (std::uint32_t p : kTriggerParams) smoother(p).next();
                controls(c);
            }
            const double mix = smoother(kMix).next() * 0.01;
            const float level = static_cast<float>(dsp::db_to_gain(smoother(kLevel).next()));
            const float x = chs > 1 ? 0.5f * (in[0][i] + in[1][i]) : in[0][i];
            const float key = chs > 1 ? 0.5f * (sc[0][i] + sc[1][i]) : sc[0][i];
            key_peak_ = std::max(key_peak_, std::fabs(key));

            float wet[2] = {0.0f, 0.0f};
            trigger_.tick(x, key, c, kit, wet);
            if (chs == 1) wet[0] = 0.5f * (wet[0] + wet[1]);

            const dt::HitReport& r = trigger_.report();
            const bool refused = frame_ >= r.refused_from && frame_ < r.refused_to;
            for (std::uint32_t ch = 0; ch < chs; ++ch) {
                float dry = in[ch][i];
                if (delay_ > 0) {
                    dry = lines_[ch][at_];
                    lines_[ch][at_] = in[ch][i];
                }
                float y = dry;
                switch (listen) {
                    case Listen::Key: y = key; break;
                    case Listen::Sample: y = playable ? level * wet[ch] : dry; break;
                    case Listen::Rejected: y = !playable || refused ? dry : 0.0f; break;
                    case Listen::Off:
                        if (playable) {
                            y = static_cast<float>((1.0 - mix) * dry + mix * level * wet[ch]);
                        }
                        break;
                }
                out[ch][i] = y;
            }
            if (delay_ > 0 && ++at_ == delay_) at_ = 0;
            ++frame_;
        }
    }

    void on_publish(Telemetry& t) noexcept override {
        const dt::HitReport& r = trigger_.report();
        t.meter(kMeterKey, static_cast<float>(dsp::gain_to_db(key_peak_, -120.0)));
        t.meter(kMeterHitLevel, r.level_db);
        t.meter(kMeterHitKind, static_cast<float>(r.kind));
        t.meter(kMeterHitCount, static_cast<float>(r.count));
        t.meter(kMeterSuggestOffset, r.suggest_ms);
        t.meter(kMeterSuggestPolarity, r.suggest_polarity);
        key_peak_ = 0.0f;
    }

private:
    // The trigger's controls from the smoothers' present values.
    void controls(dt::Controls& c) noexcept SONORA_RT {
        const double per_ms = 1e-3 * sample_rate();
        c.threshold = static_cast<float>(dsp::db_to_gain(smoother(kThreshold).current()));
        c.reject = static_cast<float>(smoother(kReject).current());
        c.retrigger = static_cast<std::int64_t>(std::llround(smoother(kRetrigger).current() * per_ms));
        c.dynamics = static_cast<float>(smoother(kDynamics).current() * 0.01);
        c.ref_db = static_cast<float>(smoother(kRefLevel).current());
        c.offset = smoother(kOffset).current() * per_ms;
        c.length = static_cast<std::int64_t>(std::llround(smoother(kLength).current() * per_ms));
    }

    // Control threads only; render() sees slot_'s pointers.
    mutable std::mutex kit_mutex_;
    drumkit::DrumKit kit_;
    std::string path_;
    double tune_ = 0.0;
    bool prepared_ = false;

    dt::KitSlot slot_;
    dt::Trigger trigger_;
    std::vector<std::vector<float>> lines_;
    std::uint32_t delay_ = 0;
    std::uint32_t at_ = 0;
    std::int64_t frame_ = 0;
    float key_peak_ = 0.0f;
};

}  // namespace

std::unique_ptr<ProcessorBase> make_drumtrigger() { return std::make_unique<DrumTrigger>(); }

}  // namespace sonora::native
