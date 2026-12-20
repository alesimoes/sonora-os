// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Classic engine reads only its own copy of the profile data (plan
// finisher.role_rack, section 00): a later engine's files (data/*.json, the
// Modern seed) may change without moving a Classic mix.
//   1. the profiles compiled into the plug-in are, byte for byte,
//      data/classic/profiles_{track,master}.json;
//   2. the profiles the processor runs are those files parsed, so nothing
//      else (data/*.json, a Modern table) reaches a Classic render.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "sonora/finisher/profile.h"

namespace fin = sonora::finisher;

namespace {

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

const char* file_of(fin::Variant v) {
    return v == fin::Variant::Track ? "profiles_track.json" : "profiles_master.json";
}

int test_embedded_is_the_classic_copy(fin::Variant v) {
    const std::string classic = read_file(std::string(FINISHER_DATA_DIR) + "/classic/" + file_of(v));
    CHECK(!classic.empty());
    CHECK(std::string(fin::embedded_profiles_json(v)) == classic);
    return 0;
}

// What the plug-in runs is what the Classic files say, and nothing else.
int test_profiles_come_from_the_classic_copy(fin::Variant v) {
    std::vector<fin::Profile> parsed;
    std::string error;
    CHECK(fin::parse_profiles(read_file(std::string(FINISHER_DATA_DIR) + "/classic/" + file_of(v)), parsed, error));
    const auto& shipped = fin::factory_profiles(v);
    CHECK(!shipped.empty() && shipped.size() == parsed.size());
    for (std::size_t i = 0; i < parsed.size(); ++i) {
        CHECK(shipped[i].id == parsed[i].id);
        CHECK(shipped[i].rt.target_db == parsed[i].rt.target_db && shipped[i].rt.side_db == parsed[i].rt.side_db);
        CHECK(shipped[i].rt.low_hz == parsed[i].rt.low_hz && shipped[i].rt.high_hz == parsed[i].rt.high_hz);
        CHECK(shipped[i].rt.tonal_weight == parsed[i].rt.tonal_weight);
        CHECK(shipped[i].rt.air_max_db == parsed[i].rt.air_max_db);
    }
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    for (fin::Variant v : {fin::Variant::Track, fin::Variant::Master}) {
        r = r != 0 ? r : test_embedded_is_the_classic_copy(v);
        r = r != 0 ? r : test_profiles_come_from_the_classic_copy(v);
    }
    if (r == 0) std::printf("test_native_finisher_classic_isolation: pass\n");
    return r;
}
