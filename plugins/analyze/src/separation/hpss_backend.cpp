// SPDX-License-Identifier: GPL-3.0-or-later
#include "hpss_backend.h"

#include <cstddef>

#include "sonora/stems/separators.h"

namespace sonora::analyze {
namespace {

// common/stems wants planar input and reports progress through a sink; the
// cancel flag and the progress callback of RunOptions map onto it.
class RunSink final : public stems::ProgressSink {
public:
    explicit RunSink(const RunOptions& run) : run_(run) {}
    bool report(double fraction) override {
        if (run_.progress) run_.progress(fraction);
        return !(run_.cancel && run_.cancel->load());
    }

private:
    const RunOptions& run_;
};

class HpssBackend final : public SeparationBackend {
public:
    std::string path_id() const override { return "hpss"; }
    std::string model_name() const override { return {}; }
    bool non_commercial() const override { return false; }
    std::vector<std::string> stem_names() const override { return {"harmonic", "percussive"}; }

    bool separate(const SeparationInput& in, const RunOptions& run, SeparationOutput& out,
                  std::string& error) override {
        if (in.channels < 1 || in.channels > 2 || in.frames <= 0 || in.sample_rate <= 0.0 || !in.interleaved) {
            error = "hpss: needs a mono or stereo file with at least one frame";
            return false;
        }
        const std::size_t frames = static_cast<std::size_t>(in.frames);
        const std::size_t ch = static_cast<std::size_t>(in.channels);
        std::vector<std::vector<float>> planar(ch, std::vector<float>(frames));
        for (std::size_t c = 0; c < ch; ++c)
            for (std::size_t i = 0; i < frames; ++i) planar[c][i] = in.interleaved[i * ch + c];
        const float* ptrs[2] = {planar[0].data(), planar[ch - 1].data()};
        stems::StemRequest req;
        req.in = ptrs;
        req.channels = in.channels;
        req.frames = in.frames;
        req.sample_rate = static_cast<int>(in.sample_rate);
        stems::StemResult res;
        RunSink sink(run);
        std::string why;
        if (!sep_.separate(req, res, &sink, &why)) {
            error = why.empty() ? "hpss failed" : why;
            return false;
        }
        out = SeparationOutput{};
        out.channels = in.channels;
        out.frames = in.frames;
        out.sample_rate = in.sample_rate;
        const stems::StemKind kinds[2] = {stems::StemKind::Harmonic, stems::StemKind::Percussive};
        const char* names[2] = {"harmonic", "percussive"};
        for (int k = 0; k < 2; ++k) {
            const std::vector<float>& cm = res.stems[static_cast<std::size_t>(kinds[k])];  // channel-major
            if (cm.size() != frames * ch) {
                error = "hpss: unexpected result size";
                return false;
            }
            SeparatedStem s;
            s.name = names[k];
            s.samples.resize(frames * ch);
            for (std::size_t c = 0; c < ch; ++c)
                for (std::size_t i = 0; i < frames; ++i) s.samples[i * ch + c] = cm[c * frames + i];
            out.stems.push_back(std::move(s));
        }
        return true;
    }

private:
    stems::HpssSeparator sep_;
};

}  // namespace

std::unique_ptr<SeparationBackend> make_hpss_backend() { return std::make_unique<HpssBackend>(); }

}  // namespace sonora::analyze
