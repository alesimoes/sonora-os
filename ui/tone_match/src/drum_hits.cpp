// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_tone_match/drum_hits.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <vector>

#include "sonora/wav_reader.h"

namespace sonora::ui_tone_match {

namespace {

constexpr double kAnalysisRate = 48000.0;

// Linear resampling to the analysis rate: the extractor measures onsets and
// windows, which a linear interpolation does not move.
std::vector<float> to_analysis_rate(const std::vector<float>& in, double rate) {
    if (std::fabs(rate - kAnalysisRate) < 0.5 || in.empty()) return in;
    const double step = rate / kAnalysisRate;
    const auto n = static_cast<std::size_t>(double(in.size()) / step);
    std::vector<float> out(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double at = double(i) * step;
        const auto k = static_cast<std::size_t>(at);
        const double f = at - double(k);
        const float a = in[k], b = k + 1 < in.size() ? in[k + 1] : in[k];
        out[i] = static_cast<float>(a + (b - a) * f);
    }
    return out;
}

}  // namespace

HitFinder make_hit_finder(std::shared_ptr<analyze::HitExtractor> extractor) {
    return [extractor](const std::string& path, double start_s, double end_s, analyze::InstrumentClass cls,
                       analyze::HitMap& out, std::string& error) {
        if (!extractor) {
            error = "hits: no hit extractor is installed";
            return false;
        }
        WavReader wav;
        if (!wav.open(path, error)) return false;
        const double rate = double(wav.sample_rate());
        const int ch = wav.channels();
        const auto first = static_cast<int64_t>(start_s * rate);
        const auto count = std::min<int64_t>(static_cast<int64_t>((end_s - start_s) * rate), wav.frames() - first);
        if (ch == 0 || count <= 0) {
            error = "hits: the region is outside the file";
            return false;
        }
        std::vector<float> inter(static_cast<std::size_t>(count) * ch);
        const int64_t got = wav.read(first, count, inter.data());
        if (got <= 0) {
            error = "hits: the region could not be read";
            return false;
        }
        std::vector<float> mono(static_cast<std::size_t>(got));
        for (std::size_t f = 0; f < mono.size(); ++f) {
            float sum = 0.0f;
            for (int c = 0; c < ch; ++c) sum += inter[f * ch + c];
            mono[f] = sum / float(ch);
        }
        const std::vector<float> at48 = to_analysis_rate(mono, rate);
        return extractor->extract(at48.data(), at48.size(), start_s, cls, out, error);
    };
}

bool write_hits_file(const analyze::HitMap& map, const std::string& path, std::string& error) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) {
        error = "could not write the hit set: " + path;
        return false;
    }
    f << analyze::format_hit_map(map);
    f.flush();
    if (!f) {
        error = "could not write the hit set: " + path;
        return false;
    }
    return true;
}

}  // namespace sonora::ui_tone_match
