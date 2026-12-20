// SPDX-License-Identifier: GPL-3.0-or-later
//
// States saved by the build before the Classic freeze (plan
// finisher.role_rack, section 00) keep loading as they did: the fixtures
// tests/golden/classic_state_{track,master}.json were written by that build
// with the values below. For each variant:
//   1. the state loads, and every parameter holds the value it was saved with;
//   2. saving it again gives the same bytes;
//   3. the restored instance renders bit-identical to one set by hand.
//
//   test_native_finisher_classic_state --write DIR   write the fixtures to DIR
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "classic_render.h"
#include "sonora/native/finisher.h"
#include "sonora/native/state.h"

using namespace classic_test;
using namespace sonora::native::finisher_params;
namespace fin = sonora::finisher;
using sonora::native::Processor;

namespace {

using Values = std::vector<std::pair<std::uint32_t, float>>;

// Away from the defaults, so a value that fell back to its default shows.
const Values kTrackValues = {{kDepth, 75.0f},          {kRange, 3.0f},         {kSpeed, 2.0f},
                             {kOpen, 40.0f},           {kDynamics, 70.0f},    {kProfile, 2.0f},
                             {kTrackLevelMatch, 0.0f}, {kTrackLowCutHz, 45.0f}};
const Values kMasterValues = {{kDepth, 80.0f},      {kRange, 5.0f},      {kProfile, 1.0f},
                              {kWidth, 60.0f},      {kBalance, 30.0f},   {kCeiling, -1.0f},
                              {kCeilingDbtp, -1.5f}, {kLowCut, 0.0f}};

std::unique_ptr<Processor> make_set(fin::Variant v, const Values& values) {
    auto p = fin::make_processor(v);
    for (const auto& [i, x] : values) p->set_param(i, x);
    return p;
}

std::string fixture_path(const std::string& dir, fin::Variant v) {
    return dir + (v == fin::Variant::Track ? "/classic_state_track.json" : "/classic_state_master.json");
}

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

int check_variant(fin::Variant v, const Values& values) {
    const std::string saved = read_file(fixture_path(FINISHER_GOLDEN_DIR, v));
    CHECK(!saved.empty());
    auto loaded = fin::make_processor(v);
    std::string err;
    CHECK(sonora::native::load_state(*loaded, saved, err));
    for (const auto& [i, x] : values) CHECK(loaded->param(i) == x);
    CHECK(sonora::native::save_state(*loaded) == saved);

    auto by_hand = make_set(v, values);
    const auto n = static_cast<std::size_t>(1.0 * kRate);
    for (std::uint32_t channels : {2u, 1u}) {
        const Planar x = make_signal(Signal::Transients, channels, n);
        const Planar a = render(*loaded, x), b = render(*by_hand, x);
        CHECK(!a.empty() && a == b);
    }
    return 0;
}

int write_fixtures(const std::string& dir) {
    for (fin::Variant v : {fin::Variant::Track, fin::Variant::Master}) {
        const auto p = make_set(v, v == fin::Variant::Track ? kTrackValues : kMasterValues);
        std::ofstream f(fixture_path(dir, v), std::ios::binary);
        f << sonora::native::save_state(*p);
        if (!f) return 1;
    }
    std::printf("wrote the state fixtures to %s\n", dir.c_str());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 3 && std::strcmp(argv[1], "--write") == 0) return write_fixtures(argv[2]);
    int r = check_variant(fin::Variant::Track, kTrackValues);
    r = r != 0 ? r : check_variant(fin::Variant::Master, kMasterValues);
    if (r == 0) std::printf("test_native_finisher_classic_state: pass\n");
    return r;
}
