// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Classic engine must never move (plan finisher.role_rack, section 00:
// the owner's mix runs AS Track Finisher, and a later Modern engine sits
// beside it). Every shipped profile of both variants, at the defaults, is
// rendered on noise, a sine sweep and a transient train, stereo and mono;
// per channel the RMS and 32 samples spread over the second half are
// compared with the fixture written by the build before the freeze, within
// 1e-6 absolute.
//
//   test_native_finisher_classic_golden            compare with the fixture
//   test_native_finisher_classic_golden --write F  write a new fixture to F
//
// A new fixture is written only from a build whose Classic sound is the
// reference (the commit that added this test); never to make it pass.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "classic_render.h"
#include "sonora/native/finisher.h"

using namespace classic_test;
namespace fin = sonora::finisher;
namespace params = sonora::native::finisher_params;

namespace {

constexpr double kSeconds = 2.0;
constexpr std::size_t kProbes = 32;
constexpr double kTol = 1e-6;

using Row = std::vector<double>;  // rms, then the probes

Row summarize(const std::vector<float>& ch) {
    Row r;
    double sum = 0.0;
    for (float v : ch) sum += static_cast<double>(v) * v;
    r.push_back(std::sqrt(sum / static_cast<double>(ch.size())));
    const std::size_t half = ch.size() / 2;
    for (std::size_t k = 0; k < kProbes; ++k) r.push_back(ch[half + k * (half / kProbes)]);
    return r;
}

// key -> row, every render of the current build.
std::map<std::string, Row> render_all() {
    std::map<std::string, Row> out;
    const auto n = static_cast<std::size_t>(kSeconds * kRate);
    for (fin::Variant v : {fin::Variant::Track, fin::Variant::Master}) {
        std::uint32_t count = 0;
        const char* const* ids = fin::profile_choice_ids(v, count);
        for (std::uint32_t i = 0; i < count; ++i) {
            for (Signal s : {Signal::Noise, Signal::Sweep, Signal::Transients}) {
                for (std::uint32_t channels : {2u, 1u}) {
                    auto p = fin::make_processor(v);
                    p->set_param(params::kProfile, static_cast<float>(i));
                    const Planar y = render(*p, make_signal(s, channels, n));
                    for (std::uint32_t c = 0; c < y.size(); ++c) {
                        std::ostringstream key;
                        key << (v == fin::Variant::Track ? "track" : "master") << '/' << ids[i] << '/'
                            << signal_name(s) << '/' << channels << "ch/" << c;
                        out[key.str()] = summarize(y[c]);
                    }
                }
            }
        }
    }
    return out;
}

int write_fixture(const char* path, const std::map<std::string, Row>& rows) {
    std::FILE* f = std::fopen(path, "w");
    if (f == nullptr) return 1;
    for (const auto& [key, row] : rows) {
        std::fprintf(f, "%s", key.c_str());
        for (double v : row) std::fprintf(f, " %.9g", v);
        std::fprintf(f, "\n");
    }
    std::fclose(f);
    std::printf("wrote %zu rows to %s\n", rows.size(), path);
    return 0;
}

int compare(const std::map<std::string, Row>& got) {
    std::ifstream f(FINISHER_CLASSIC_GOLDEN);
    if (!f) {
        std::fprintf(stderr, "FAIL cannot read %s\n", FINISHER_CLASSIC_GOLDEN);
        return 1;
    }
    int failures = 0;
    std::size_t rows = 0;
    double worst = 0.0;
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream in(line);
        std::string key;
        in >> key;
        if (key.empty()) continue;
        ++rows;
        Row want;
        for (double v; in >> v;) want.push_back(v);
        const auto it = got.find(key);
        if (it == got.end() || it->second.size() != want.size()) {
            std::fprintf(stderr, "FAIL %s: missing or wrong shape\n", key.c_str());
            ++failures;
            continue;
        }
        for (std::size_t k = 0; k < want.size(); ++k) {
            const double d = std::fabs(it->second[k] - want[k]);
            worst = std::max(worst, d);
            if (!(d <= kTol)) {
                std::fprintf(stderr, "FAIL %s [%zu]: %.9g, golden %.9g\n", key.c_str(), k, it->second[k], want[k]);
                ++failures;
                break;
            }
        }
    }
    if (rows != got.size()) {
        std::fprintf(stderr, "FAIL golden has %zu rows, the build renders %zu\n", rows, got.size());
        ++failures;
    }
    std::printf("classic golden: %zu rows, worst |difference| %.3g (bar %.0e)\n", rows, worst, kTol);
    return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    const auto rows = render_all();
    if (argc == 3 && std::strcmp(argv[1], "--write") == 0) return write_fixture(argv[2], rows);
    const int r = compare(rows);
    if (r == 0) std::printf("test_native_finisher_classic_golden: pass\n");
    return r;
}
