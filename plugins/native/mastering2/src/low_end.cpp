// SPDX-License-Identifier: GPL-3.0-or-later
#include "low_end.h"

#include <cmath>
#include <vector>

#include "hit_weight.h"
#include "leveller.h"
#include "low_harmonics.h"
#include "sonora/native/bass_mono.h"
#include "sonora/native/processor_base.h"
#include "withhold.h"

namespace sonora::native::mastering2 {

namespace {

using namespace low_end;

// The last three rows are AS Bass Mono's table, so the two cannot disagree.
struct Table {
    ParamInfo params[kParamCount];
    Descriptor desc;
    Table() {
        const auto mono = make_bass_mono();
        withhold(mono.get());
        const ParamInfo* m = mono->descriptor().params;
        params[kBypass] = kBypassParam;
        params[kLevel] = {"level", "Even out", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 60.0f, 20.0f, true,
                          false,   false,      "%.0f %%",     nullptr,       0};
        params[kHit] = {"hit", "Kick and tom weight", Unit::Decibel, Taper::Linear, -4.0f, 4.0f, 0.0f, 20.0f, true,
                        false, false,                 "%+.1f dB",    nullptr,       0};
        params[kHarmonics] = {"harmonics", "Low harmonics", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 0.0f, 20.0f,
                              true,        false,           false,         "%.0f %%",     nullptr, 0};
        params[kMonoFreq] = m[bass_mono::kFreq];
        params[kMonoSlope] = m[bass_mono::kSlope];
        params[kMonoWidth] = m[bass_mono::kWidthLow];
        desc = {"org.sonora.mastering2.low_end", "Low end", "Dynamics", 1, params, kParamCount, 1, 2, false};
    }
};
const Table& table() {
    static const Table t;
    return t;
}

class LowEnd final : public ProcessorBase, public LowEndSide {
public:
    LowEnd() : ProcessorBase(table().desc), mono_(make_bass_mono()) { withhold(mono_.get()); }

    void set_corridor(const float* db) noexcept override { leveller_.set_corridor(db); }
    void level_gains(float* db) const noexcept override {
        for (std::uint32_t b = 0; b < kBands; ++b) db[b] = static_cast<float>(leveller_.gain_db(b));
    }

protected:
    bool on_prepare() override {
        const auto look = static_cast<std::uint32_t>(std::lround(kLookaheadSeconds * sample_rate()));
        for (std::uint32_t c = 0; c < channels(); ++c) {
            line_[c].assign(look + 1, 0.0f);
            work_[c].assign(max_frames(), 0.0f);
        }
        leveller_.prepare(sample_rate());
        hits_.prepare(sample_rate());
        harmonics_.prepare(sample_rate());
        if (!mono_->prepare(sample_rate(), max_frames(), channels())) return false;
        set_latency(look + mono_->latency());
        return true;
    }

    void on_reset() noexcept override {
        for (auto& l : line_) {
            for (float& v : l) v = 0.0f;
        }
        pos_ = 0;
        clock_ = 0;
        leveller_.reset();
        hits_.reset();
        harmonics_.reset();
        mono_->reset();
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        std::uint32_t sub = 0;
        if (index == kMonoFreq) sub = bass_mono::kFreq;
        else if (index == kMonoSlope) sub = bass_mono::kSlope;
        else if (index == kMonoWidth) sub = bass_mono::kWidthLow;
        else return;
        if (jump) {
            mono_->set_param(sub, value(index));
            mono_moved_[index - kMonoFreq] = false;
        } else {
            mono_moved_[index - kMonoFreq] = true;
        }
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        const auto len = static_cast<std::uint32_t>(line_[0].size());
        for (std::uint32_t i = 0; i < frames; ++i) {
            const double amount = smoother(kLevel).next() * 0.01;
            const double hit_db = smoother(kHit).next();
            const double harmonics = smoother(kHarmonics).next() * 0.01;
            if (clock_ % HitWeight::kControl == 0) hits_.update(hit_db);
            if (clock_ % Leveller::kUpdate == 0) leveller_.update(amount);
            clock_ = (clock_ + 1) % Leveller::kUpdate;  // a multiple of kControl

            const std::uint32_t read = pos_ + 1 == len ? 0 : pos_ + 1;
            double now = 0.0, late = 0.0;
            for (std::uint32_t c = 0; c < chs; ++c) {
                line_[c][pos_] = in[c][i];
                now += in[c][i];
                late += line_[c][read];
            }
            hits_.listen(now / chs);
            leveller_.listen(now / chs, hits_.hit());
            const double added = harmonics_.process(late / chs) * harmonics;
            leveller_.advance();
            hits_.advance();
            for (std::uint32_t c = 0; c < chs; ++c) {
                const double y = hits_.apply(c, leveller_.apply(c, line_[c][read]));
                work_[c][i] = static_cast<float>(y + added);
            }
            pos_ = read;
        }
        make_mono(out, frames);
    }

private:
    void make_mono(float* const* out, std::uint32_t frames) noexcept SONORA_RT {
        static constexpr std::uint32_t kSubs[3] = {bass_mono::kFreq, bass_mono::kSlope, bass_mono::kWidthLow};
        ParamEvent ev[3];
        std::uint32_t n = 0;
        for (std::uint32_t k = 0; k < 3; ++k) {
            if (!mono_moved_[k]) continue;
            mono_moved_[k] = false;
            ev[n++] = ParamEvent{0, kSubs[k], value(kMonoFreq + k)};
        }
        const float* in[2] = {work_[0].data(), channels() > 1 ? work_[1].data() : nullptr};
        const AudioBuffers b{in, out, nullptr, channels(), 0, frames};
        mono_->process(b, ev, n, transport());
    }

    std::unique_ptr<Processor> mono_;
    bool mono_moved_[3] = {};
    Leveller leveller_;
    HitWeight hits_;
    LowHarmonics harmonics_;
    std::vector<float> line_[2], work_[2];
    std::uint32_t pos_ = 0;
    std::uint32_t clock_ = 0;
};

}  // namespace

std::unique_ptr<Processor> make_low_end() { return std::make_unique<LowEnd>(); }

}  // namespace sonora::native::mastering2
