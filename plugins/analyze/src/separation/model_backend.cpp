// SPDX-License-Identifier: GPL-3.0-or-later
#include "model_backend.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "rate_convert.h"

namespace sonora::analyze {
namespace {

using Planes = std::vector<std::vector<float>>;  // [channel][sample]

constexpr double kDefaultSegmentSeconds = 10.0;
constexpr double kOverlapFraction = 0.1;  // of a chunk, cross-faded

class ModelBackend final : public SeparationBackend {
public:
    ModelBackend(std::unique_ptr<ModelRunner> runner, ManifestEntry entry)
        : runner_(std::move(runner)), entry_(std::move(entry)) {}

    std::string path_id() const override { return "model"; }
    std::string model_name() const override { return entry_.name; }
    bool non_commercial() const override { return entry_.weights_status == WeightsStatus::non_commercial; }
    std::vector<std::string> stem_names() const override { return entry_.stems; }

    bool separate(const SeparationInput& in, const RunOptions& run, SeparationOutput& out,
                  std::string& error) override {
        if (!in.interleaved || in.frames <= 0 || in.channels < 1 || in.channels > 2 || in.sample_rate <= 0.0) {
            error = entry_.name + ": needs a mono or stereo file with at least one frame";
            return false;
        }
        RateConverter rate;
        if (!rate.prepare(in.sample_rate, entry_.input.sample_rate, error)) return false;
        const std::size_t frames = static_cast<std::size_t>(in.frames);

        Planes x = to_stereo_planes(in, rate.tail_pad());
        if (rate.needed())
            for (auto& ch : x) ch = rate.to_model(ch);

        std::vector<Planes> y;  // [stem][channel][sample] at the model rate
        if (!run_chunks(x, run, y, error)) return false;

        out = SeparationOutput{};
        out.channels = in.channels;
        out.frames = in.frames;
        out.sample_rate = in.sample_rate;
        for (std::size_t s = 0; s < y.size(); ++s) {
            if (rate.needed())
                for (auto& ch : y[s]) ch = rate.to_file(ch, frames);
            out.stems.push_back(interleave(entry_.stems[s], y[s], in.channels, frames));
        }
        return true;
    }

private:
    // Mono is duplicated, so the model always sees what it was trained on.
    static Planes to_stereo_planes(const SeparationInput& in, std::size_t pad) {
        const std::size_t frames = static_cast<std::size_t>(in.frames);
        const std::size_t ch = static_cast<std::size_t>(in.channels);
        Planes x(2, std::vector<float>(frames + pad, 0.0f));
        for (std::size_t i = 0; i < frames; ++i) {
            x[0][i] = in.interleaved[i * ch];
            x[1][i] = in.interleaved[i * ch + (ch - 1)];
        }
        return x;
    }

    static SeparatedStem interleave(const std::string& name, const Planes& p, int channels, std::size_t frames) {
        SeparatedStem st;
        st.name = name;
        const std::size_t ch = static_cast<std::size_t>(channels);
        st.samples.resize(frames * ch);
        for (std::size_t i = 0; i < frames; ++i) {
            if (ch == 1) {
                st.samples[i] = 0.5f * (p[0][i] + p[1][i]);
            } else {
                st.samples[i * 2] = p[0][i];
                st.samples[i * 2 + 1] = p[1][i];
            }
        }
        return st;
    }

    // Linear complementary ramps: the out-ramp of chunk k and the in-ramp of
    // chunk k+1 cover the same samples and sum to 1.
    static float weight(std::size_t i, std::size_t len, std::size_t overlap, bool first, bool last) {
        float w = 1.0f;
        if (!first && i < overlap) w *= (static_cast<float>(i) + 0.5f) / static_cast<float>(overlap);
        if (!last && i >= len - overlap)
            w *= 1.0f - (static_cast<float>(i - (len - overlap)) + 0.5f) / static_cast<float>(overlap);
        return w;
    }

    bool run_chunks(const Planes& x, const RunOptions& run, std::vector<Planes>& y, std::string& error) {
        const std::size_t total = x[0].size();
        const std::size_t seg = entry_.segment_samples > 0
                                    ? static_cast<std::size_t>(entry_.segment_samples)
                                    : static_cast<std::size_t>(kDefaultSegmentSeconds * entry_.input.sample_rate);
        const std::size_t overlap = total > seg ? static_cast<std::size_t>(static_cast<double>(seg) * kOverlapFraction) : 0;
        const std::size_t hop = seg - overlap;
        const std::size_t stems = entry_.stems.size();
        y.assign(stems, Planes(2, std::vector<float>(total, 0.0f)));

        for (std::size_t start = 0;; start += hop) {
            if (run.cancel && run.cancel->load()) {
                error = "cancelled";
                return false;
            }
            const bool first = start == 0;
            const bool last = start + seg >= total;
            const std::size_t len = std::min(seg, total - start);
            if (!run_chunk(x, start, len, seg, first, last, overlap, y, error)) return false;
            if (run.progress) run.progress(std::min(1.0, static_cast<double>(start + len) / static_cast<double>(total)));
            if (last) break;
        }
        return true;
    }

    bool run_chunk(const Planes& x, std::size_t start, std::size_t len, std::size_t seg, bool first, bool last,
                   std::size_t overlap, std::vector<Planes>& y, std::string& error) {
        Tensor in;
        in.name = "mix";
        in.shape = {1, 2, static_cast<std::int64_t>(seg)};
        in.data.assign(2 * seg, 0.0f);  // a short last chunk is zero-padded
        for (std::size_t c = 0; c < 2; ++c) std::copy(x[c].begin() + start, x[c].begin() + start + len, in.data.begin() + c * seg);
        std::vector<Tensor> outs;
        if (!runner_->run({in}, outs, error)) return false;
        const std::size_t stems = entry_.stems.size();
        if (outs.empty() || !tensor_consistent(outs[0]) || outs[0].data.size() != stems * 2 * seg) {
            error = entry_.name + ": output is not [" + std::to_string(stems) + ", 2, " + std::to_string(seg) + "]";
            return false;
        }
        const std::vector<float>& d = outs[0].data;
        for (std::size_t s = 0; s < stems; ++s)
            for (std::size_t c = 0; c < 2; ++c) {
                const float* src = d.data() + (s * 2 + c) * seg;
                float* dst = y[s][c].data() + start;
                for (std::size_t i = 0; i < len; ++i) {
                    if (!std::isfinite(src[i])) {
                        error = entry_.name + ": the model produced a non-finite sample";
                        return false;
                    }
                    dst[i] += src[i] * weight(i, len, overlap, first, last);
                }
            }
        return true;
    }

    std::unique_ptr<ModelRunner> runner_;
    ManifestEntry entry_;
};

}  // namespace

std::unique_ptr<SeparationBackend> make_model_backend(std::unique_ptr<ModelRunner> runner,
                                                      const ManifestEntry& entry, std::string& error) {
    if (!runner) {
        error = entry.name + ": no runner";
        return nullptr;
    }
    if (entry.stems.empty()) {
        error = entry.name + ": not a separation model (the manifest entry has no `stems`)";
        return nullptr;
    }
    if (entry.input.layout != kLayoutWaveformStems) {
        error = entry.name + ": layout '" + entry.input.layout + "' is not supported (need " + kLayoutWaveformStems + ")";
        return nullptr;
    }
    if (entry.input.channels != 2) {
        error = entry.name + ": the separation adapter needs a stereo model";
        return nullptr;
    }
    return std::make_unique<ModelBackend>(std::move(runner), entry);
}

}  // namespace sonora::analyze
