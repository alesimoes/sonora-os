// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the two native_as2a_* executables share: a failure counter and the
// handful of renders they compare. Header-only so each test file stays one
// behaviour area.
#pragma once

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "sonora/measure/measure.h"
#include "sonora/native/as2a.h"
#include "sonora/native/processor_base.h"

namespace as2a_test {

using sonora::measure::Chans;
using Params = std::vector<std::pair<const char*, float>>;

inline int& failures() {
    static int n = 0;
    return n;
}

inline void expect(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL %s\n", what.c_str());
        ++failures();
    }
}

inline std::string num(double v) {
    char b[64];
    std::snprintf(b, sizeof b, "%.4f", v);
    return b;
}

constexpr double kFs = 48000.0;

// A prepared AS-2A with `p` applied before prepare(), so smoothers start on them.
inline std::unique_ptr<sonora::native::Processor> make(const Params& p, std::uint32_t channels,
                                                        double fs = kFs, std::uint32_t max_frames = 1024) {
    auto proc = sonora::native::make_as2a();
    sonora::measure::apply(*proc, p);
    proc->prepare(fs, max_frames, channels);
    return proc;
}

inline Chans run(sonora::native::Processor& p, const Chans& x, std::uint32_t block = 128,
                 const Chans* key = nullptr) {
    sonora::measure::RenderOptions opt;
    opt.block = block;
    opt.sidechain = key;
    return sonora::measure::render(p, x, {}, opt);
}

inline double tail_rms_db(const std::vector<float>& v) {
    return sonora::measure::to_db(sonora::measure::rms(v, v.size() / 2));
}

// Reduction of the second half against the same tone at minimum reduction
// and the same everything else, dB, positive. `x` is the input; channel c.
inline double reduction_db(const Params& p, const Chans& x, std::uint32_t c = 0, const Chans* key = nullptr) {
    Params dark = p;
    dark.push_back({"peak_reduction", 0.0f});  // the later entry wins in apply()
    auto a = make(dark, static_cast<std::uint32_t>(x.size()));
    auto b = make(p, static_cast<std::uint32_t>(x.size()));
    const Chans ya = run(*a, x, 128, key), yb = run(*b, x, 128, key);
    return tail_rms_db(ya[c]) - tail_rms_db(yb[c]);
}

inline double max_abs_diff(const std::vector<float>& a, const std::vector<float>& b, std::size_t from = 0) {
    double d = 0.0;
    for (std::size_t i = from; i < a.size() && i < b.size(); ++i)
        d = std::fmax(d, std::fabs(static_cast<double>(a[i]) - b[i]));
    return d;
}

}  // namespace as2a_test
