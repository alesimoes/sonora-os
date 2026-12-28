// SPDX-License-Identifier: GPL-3.0-or-later
#include "safe_imager.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/crossover.h"
#include "sonora/native/imager.h"
#include "sonora/native/processor_base.h"
#include "withhold.h"

namespace sonora::native::mastering2 {

namespace {

using namespace imager;

constexpr std::uint32_t kBands = 3;
constexpr std::uint32_t kControl = 64;
constexpr double kAverageSeconds = 0.3;
constexpr double kFirstSeconds = 0.05;  // less than this heard says nothing of the image
constexpr double kSilence = 1e-10;      // -100 dBFS
constexpr double kMaxSideOverMid = (1.0 - kFloorCorrelation) / (1.0 + kFloorCorrelation);

const Descriptor& imager_descriptor() {
    static const std::unique_ptr<Processor> p = [] {
        auto made = make_imager();
        withhold(made.get());
        return made;
    }();
    return p->descriptor();
}

class SafeImager final : public ProcessorBase {
public:
    SafeImager() : ProcessorBase(imager_descriptor()), imager_(make_imager()) { withhold(imager_.get()); }

protected:
    bool on_prepare() override {
        if (!imager_->prepare(sample_rate(), max_frames(), channels())) return false;
        double hz[kBands - 1];
        crossovers(hz);
        bank_.prepare(sample_rate(), kBands, hz);
        first_ = static_cast<std::uint32_t>(kFirstSeconds * sample_rate() / kControl);
        keep_ = std::exp(-static_cast<double>(kControl) / (kAverageSeconds * sample_rate()));
        for (std::uint32_t b = 0; b < kBands; ++b) {
            sent_[b] = allowed(b);
            imager_->set_param(kWidthLow + b, sent_[b]);
        }
        set_latency(imager_->latency());
        return true;
    }

    void on_reset() noexcept override {
        bank_.reset();
        clock_ = 0;
        heard_ = 0;
        for (std::uint32_t b = 0; b < kBands; ++b) {
            mid_[b] = side_[b] = sum_mid_[b] = sum_side_[b] = 0.0;
            // A width held back by what was heard before the reset goes too.
            sent_[b] = allowed(b);
            imager_->set_param(kWidthLow + b, sent_[b]);
        }
        imager_->reset();
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (index != kLowXover && index != kHighXover) {
            // The next control step sends a width; a restored state wants it now.
            if (jump && index >= kWidthLow && index <= kWidthHigh) {
                sent_[index - kWidthLow] = allowed(index - kWidthLow);
                imager_->set_param(index, sent_[index - kWidthLow]);
            }
            return;
        }
        if (jump) imager_->set_param(index, value(index));
        else moved_[index - kLowXover] = true;
        double hz[kBands - 1];
        crossovers(hz);
        bank_.retune(sample_rate() > 0.0 ? sample_rate() : 48000.0, hz);
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        std::uint32_t done = 0;
        while (done < frames) {
            const std::uint32_t n = std::min(frames - done, kControl - clock_);
            ParamEvent ev[kBands + 2];
            const std::uint32_t events = clock_ == 0 ? changes(ev) : 0;
            // Before the imager: `out` may be `in`.
            listen(in, done, n);
            const float* i[2] = {in[0] + done, channels() > 1 ? in[1] + done : nullptr};
            float* o[2] = {out[0] + done, channels() > 1 ? out[1] + done : nullptr};
            imager_->process({i, o, nullptr, channels(), 0, n}, ev, events, transport());
            clock_ = (clock_ + n) % kControl;
            if (clock_ == 0) average();
            done += n;
        }
        bank_.flush();
    }

private:
    void crossovers(double* hz) const noexcept SONORA_RT {
        hz[0] = value(kLowXover);
        hz[1] = value(kHighXover);
        dsp::order_crossovers(hz, kBands - 1, sample_rate() > 0.0 ? sample_rate() : 48000.0);
    }

    // The width band b may have now, percent.
    float allowed(std::uint32_t b) const noexcept SONORA_RT {
        const float wanted = value(kWidthLow + b);
        if (wanted <= 100.0f) return wanted;
        if (b == 0) return 100.0f;
        // Nothing heard yet, or no side to widen: no reason to hold it.
        const double top = heard_ >= first_ && side_[b] > 1e-14 ? 100.0 * std::sqrt(kMaxSideOverMid * mid_[b] / side_[b]) : 200.0;
        return static_cast<float>(std::clamp(static_cast<double>(wanted), 100.0, std::max(100.0, top)));
    }

    std::uint32_t changes(ParamEvent* ev) noexcept SONORA_RT {
        std::uint32_t n = 0;
        for (std::uint32_t k = 0; k < 2; ++k) {
            if (!moved_[k]) continue;
            moved_[k] = false;
            ev[n++] = {0, kLowXover + k, value(kLowXover + k)};
        }
        for (std::uint32_t b = 0; b < kBands; ++b) {
            const float w = allowed(b);
            // Half a percent of width is not heard, and an event restarts the
            // imager's 20 ms ramp. The operator's own value is sent exactly.
            if (w == sent_[b] || (w != value(kWidthLow + b) && std::fabs(w - sent_[b]) < 0.5f)) continue;
            sent_[b] = w;
            ev[n++] = {0, kWidthLow + b, w};
        }
        return n;
    }

    void listen(const float* const* in, std::uint32_t from, std::uint32_t n) noexcept SONORA_RT {
        if (channels() < 2) return;
        for (std::uint32_t i = from; i < from + n; ++i) {
            double l[kBands], r[kBands];
            bank_.process(0, in[0][i], l);
            bank_.process(1, in[1][i], r);
            for (std::uint32_t b = 0; b < kBands; ++b) {
                const double m = 0.5 * (l[b] + r[b]), s = 0.5 * (l[b] - r[b]);
                sum_mid_[b] += m * m;
                sum_side_[b] += s * s;
            }
        }
    }

    void average() noexcept SONORA_RT {
        double sum = 0.0;
        for (std::uint32_t b = 0; b < kBands; ++b) sum += sum_mid_[b] + sum_side_[b];
        // Counted from the first signal, as hit_weight.cpp does: a host that had
        // run the stage in silence judged the image on its first milliseconds.
        if (heard_ < first_ && (heard_ > 0 || sum > kSilence * kControl)) ++heard_;
        for (std::uint32_t b = 0; b < kBands; ++b) {
            // Both carry the same start-up weight, so their ratio has none.
            mid_[b] = keep_ * mid_[b] + (1.0 - keep_) * sum_mid_[b] / kControl;
            side_[b] = keep_ * side_[b] + (1.0 - keep_) * sum_side_[b] / kControl;
            sum_mid_[b] = sum_side_[b] = 0.0;
        }
    }

    std::unique_ptr<Processor> imager_;
    dsp::LrBank bank_;
    double keep_ = 0.0;
    double mid_[kBands] = {}, side_[kBands] = {}, sum_mid_[kBands] = {}, sum_side_[kBands] = {};
    float sent_[kBands] = {100.0f, 100.0f, 100.0f};
    bool moved_[2] = {};
    std::uint32_t clock_ = 0;
    std::uint32_t first_ = 0, heard_ = 0;  // control steps, from the first signal
};

}  // namespace

std::unique_ptr<Processor> make_safe_imager() { return std::make_unique<SafeImager>(); }

}  // namespace sonora::native::mastering2
