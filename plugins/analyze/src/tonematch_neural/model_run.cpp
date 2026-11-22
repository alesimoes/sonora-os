// SPDX-License-Identifier: GPL-3.0-or-later
#include "model_run.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/neural/lstm.h"
#include "sonora/dsp/neural/wavenet.h"
#include "tone_audio.h"

namespace sonora::analyze::neural {
namespace {

constexpr int kBlock = 1024;

template <class Kernel>
void run_blocks(Kernel& k, const std::vector<float>& in, std::vector<float>& out) {
    out.assign(in.size(), 0.0f);
    k.reset();
    for (std::size_t i = 0; i < in.size(); i += kBlock) {
        const int n = static_cast<int>(std::min<std::size_t>(kBlock, in.size() - i));
        k.process(in.data() + i, out.data() + i, n);
    }
}

bool run_kernel(const sonora::ampcab::NamModel& m, const std::vector<float>& in, std::vector<float>& out,
                std::string& error) {
    if (m.architecture == "LSTM") {
        sonora::dsp::neural::Lstm k;
        if (!k.load(m.lstm, m.weights, &error)) return false;
        k.prepare(kBlock, m.sample_rate);
        run_blocks(k, in, out);
        return true;
    }
    sonora::dsp::neural::WaveNet k;
    if (!k.load(m.wavenet, m.weights, &error)) return false;
    k.prepare(kBlock);
    run_blocks(k, in, out);
    return true;
}

}  // namespace

bool run_nam(const sonora::ampcab::NamModel& model, const MonoBuffer& in, MonoBuffer& out, std::string& error) {
    for (float v : in.samples)
        if (!std::isfinite(v)) {
            error = "tonematch-neural: the audio holds a non-finite sample";
            return false;
        }
    MonoBuffer at_model;
    if (!tonematch::resample_mono(in, model.sample_rate, at_model, error)) return false;
    MonoBuffer y;
    y.sample_rate = model.sample_rate;
    if (!run_kernel(model, at_model.samples, y.samples, error)) {
        error = "tonematch-neural: the model is refused by the kernel: " + error;
        return false;
    }
    if (!tonematch::resample_mono(y, in.sample_rate, out, error)) return false;
    // Resampling both ways keeps the length to within a sample; the caller
    // compares sample by sample.
    out.samples.resize(in.samples.size(), 0.0f);
    return true;
}

double gain_matched_esr(const std::vector<float>& x, const std::vector<float>& y) {
    const std::size_t n = std::min(x.size(), y.size());
    double xx = 0.0, yy = 0.0, xy = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        xx += double(x[i]) * double(x[i]);
        yy += double(y[i]) * double(y[i]);
        xy += double(x[i]) * double(y[i]);
    }
    if (!(xx > 1e-20) || !(yy > 1e-20)) return 1.0;
    return std::clamp(1.0 - (xy * xy) / (xx * yy), 0.0, 1.0);
}

}  // namespace sonora::analyze::neural
