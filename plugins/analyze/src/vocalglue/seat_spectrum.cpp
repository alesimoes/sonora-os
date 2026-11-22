// SPDX-License-Identifier: GPL-3.0-or-later
#include "seat_spectrum.h"

#include <algorithm>
#include <cmath>

namespace sonora::analyze::vocalglue {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kErbLoHz = 1000.0;
constexpr double kErbHiHz = 5000.0;

double erb_number(double hz) { return 21.366 * std::log10(4.368 * hz / 1000.0 + 1.0); }
double erb_hz(double e) { return (std::pow(10.0, e / 21.366) - 1.0) / 4.368 * 1000.0; }

}  // namespace

double BandAnalyzer::third_centre_hz(int band) { return 1000.0 * std::pow(2.0, (band - 10) / 3.0); }

bool BandAnalyzer::prepare(double rate) {
    if (!(rate >= 8000.0) || !fft_.prepare(kSeatFrame)) return false;
    rate_ = rate;
    window_.resize(kSeatFrame);
    for (std::uint32_t i = 0; i < kSeatFrame; ++i) window_[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / kSeatFrame);
    time_.assign(kSeatFrame, 0.0);
    spec_.assign(kSeatFrame / 2 + 1, {});
    const double bin = rate / kSeatFrame;
    const std::uint32_t nyq = kSeatFrame / 2;
    auto edge = [&](double hz) {
        return static_cast<std::uint32_t>(std::min<double>(nyq, std::max(1.0, std::round(hz / bin))));
    };
    third_lo_.clear();
    third_hi_.clear();
    for (int b = 0; b < kThirdBands; ++b) {
        const double c = third_centre_hz(b);
        third_lo_.push_back(edge(c / std::pow(2.0, 1.0 / 6.0)));
        third_hi_.push_back(std::max(third_lo_.back() + 1, edge(c * std::pow(2.0, 1.0 / 6.0))));
    }
    erb_lo_.clear();
    erb_hi_.clear();
    const double e0 = erb_number(kErbLoHz), e1 = erb_number(kErbHiHz);
    const int n = std::max(1, static_cast<int>(std::lround(e1 - e0)));
    for (int b = 0; b < n; ++b) {
        erb_lo_.push_back(edge(erb_hz(e0 + (e1 - e0) * b / n)));
        erb_hi_.push_back(std::max(erb_lo_.back() + 1, edge(erb_hz(e0 + (e1 - e0) * (b + 1) / n))));
    }
    hf_lo_ = edge(5000.0);
    hf_hi_ = std::max(hf_lo_ + 1, edge(std::min(10000.0, 0.49 * rate)));
    return true;
}

void BandAnalyzer::analyze(const std::vector<float>& x, BandFrames& out) {
    const std::size_t nf = frames_of(x.size());
    out.frames = nf;
    out.erb_count = erb_count();
    out.third.assign(nf * kThirdBands, 0.0f);
    out.erb.assign(nf * std::size_t(out.erb_count), 0.0f);
    out.hf.assign(nf, 0.0f);
    out.total.assign(nf, 0.0f);
    // Power normalised by the window's energy, so a bin's power is comparable between signals and frames.
    double wsq = 0.0;
    for (double w : window_) wsq += w * w;
    const double scale = 1.0 / (wsq * wsq);
    for (std::size_t f = 0; f < nf; ++f) {
        const float* src = x.data() + f * kSeatHop;
        for (std::uint32_t i = 0; i < kSeatFrame; ++i) time_[i] = double(src[i]) * window_[i];
        fft_.forward(time_.data(), spec_.data());
        auto sum = [&](std::uint32_t lo, std::uint32_t hi) {
            double s = 0.0;
            for (std::uint32_t k = lo; k < hi; ++k) s += std::norm(spec_[k]);
            return static_cast<float>(s * scale);
        };
        for (int b = 0; b < kThirdBands; ++b) out.third[f * kThirdBands + std::size_t(b)] = sum(third_lo_[std::size_t(b)], third_hi_[std::size_t(b)]);
        for (int b = 0; b < out.erb_count; ++b)
            out.erb[f * std::size_t(out.erb_count) + std::size_t(b)] = sum(erb_lo_[std::size_t(b)], erb_hi_[std::size_t(b)]);
        out.hf[f] = sum(hf_lo_, hf_hi_);
        out.total[f] = sum(1, kSeatFrame / 2);
    }
}

}  // namespace sonora::analyze::vocalglue
