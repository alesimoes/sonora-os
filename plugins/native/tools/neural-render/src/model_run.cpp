// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>

#include "sonora/ampcab/nam_file.h"
#include "sonora/neural_render/render.h"

namespace sonora::neural_render {

namespace {

constexpr int kMaxBlock = 1024;  // the kernels' own cap

template <typename Net>
void run_blocks(Net& net, const std::vector<float>& in, std::uint32_t block, std::vector<float>* out) {
    out->assign(in.size(), 0.0f);
    const std::size_t step = std::min<std::size_t>(std::max<std::uint32_t>(block, 1u), kMaxBlock);
    for (std::size_t at = 0; at < in.size(); at += step) {
        const auto n = static_cast<int>(std::min(step, in.size() - at));
        net.process(in.data() + at, out->data() + at, n);
    }
}

}  // namespace

bool run_nam(const std::string& path, const std::vector<float>& in, std::uint32_t block, bool generic,
             std::vector<float>* out, double* rate, std::string* error) {
    ampcab::NamModel m;
    if (!ampcab::read_nam_file(path, &m, error)) return false;
    *rate = m.sample_rate;
    if (m.architecture == "LSTM") {
        dsp::neural::Lstm net;
        net.allow_simd(!generic);
        if (!net.load(m.lstm, m.weights, error)) return false;
        net.prepare(kMaxBlock, m.sample_rate);
        run_blocks(net, in, block, out);
        return true;
    }
    dsp::neural::WaveNet net;
    net.allow_simd(!generic);
    if (!net.load(m.wavenet, m.weights, error)) return false;
    net.prepare(kMaxBlock);
    run_blocks(net, in, block, out);
    return true;
}

}  // namespace sonora::neural_render
