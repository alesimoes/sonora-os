// SPDX-License-Identifier: GPL-3.0-or-later
//
// Profiles are data (data/profiles_master.json, data/profiles_track.json):
//   1. the compiled-in copies are the files on disk and parse;
//   2. the `profile` choice of each processor is the file's order (a saved
//      session stores the index);
//   3. every profile is inside the plugin's ceilings, has both names, and
//      carries no number a host could not have sent;
//   4. a broken file is refused with a reason and changes nothing;
//   5. the curve interpolation is what the header says;
//   6. suggest_profile names the instrument a measured shape belongs to.
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "check.h"
#include "sonora/finisher/processor.h"
#include "sonora/finisher/profile.h"
#include "sonora/tonaltrim/bands.h"

using namespace sonora::finisher;

namespace {

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

int test_embedded(Variant scope, const char* file) {
    const std::string disk = slurp(std::string(FINISHER_DATA_DIR) + "/classic/" + file);
    CHECK(!disk.empty());
    CHECK(disk == std::string(embedded_profiles_json(scope)));
    const auto& set = factory_profiles(scope);
    std::uint32_t count = 0;
    const char* const* ids = profile_choice_ids(scope, count);
    CHECK(set.size() == count);
    CHECK(set.size() <= kMaxProfiles);
    for (std::uint32_t i = 0; i < count; ++i) {
        const Profile& p = set[i];
        CHECK(p.id == ids[i]);
        CHECK(p.scope == scope);
        CHECK(!p.name_en.empty() && !p.name_pt.empty());
        CHECK(p.rt.low_hz >= 20.0 && p.rt.high_hz <= 20000.0 && p.rt.low_hz < p.rt.high_hz);
        CHECK(p.rt.air_max_db >= 0.0 && p.rt.air_max_db <= kMaxAirDb);
        CHECK(p.rt.dynamics.max_gr_db >= 0.0 && p.rt.dynamics.max_gr_db <= kMaxGainReductionDb);
        CHECK(p.rt.dynamics.ratio >= 1.0 && p.rt.dynamics.ratio <= 10.0);
        // The file's values are already inside the clamps: sanitize is a no-op.
        Params probe;
        probe.profile = p.rt;
        const ProfileRt s = sanitize(probe).profile;
        CHECK(s.target_db == p.rt.target_db && s.side_db == p.rt.side_db);
        for (double v : p.rt.target_db) CHECK(std::isfinite(v) && std::fabs(v) <= 48.0);
        CHECK(!p.source.empty());
        for (double v : p.rt.side_db) CHECK(std::isfinite(v) && v <= 0.0);
    }
    std::printf("%s: %u profiles, in the choice's order\n", file, count);
    return 0;
}

const char* kGood = R"({"schema": 1, "scope": "track", "profiles": [{
  "id": "x", "name": {"en": "X", "pt": "X"}, "source": "test",
  "spectrum": {"hz": [100, 1000], "db": [0, -6]},
  "side": {"hz": [100, 1000], "db": [-20, -10]},
  "band_hz": [50, 8000], "tonal": 0.8, "air_max_db": 2,
  "dynamics": {"threshold_db": 4, "ratio": 2, "attack_ms": 20, "release_ms": 200, "max_gr_db": 4}}]})";

std::string replaced(std::string s, const std::string& from, const std::string& to) {
    const auto at = s.find(from);
    if (at != std::string::npos) s.replace(at, from.size(), to);
    return s;
}

int test_refusals() {
    std::vector<Profile> set;
    std::string error;
    CHECK(parse_profiles(kGood, set, error));
    CHECK(set.size() == 1 && set[0].id == "x" && set[0].scope == Variant::Track);
    const std::vector<Profile> kept = set;
    const std::pair<const char*, const char*> bad[] = {
        {"\"schema\": 1", "\"schema\": 2"},
        {"\"scope\": \"track\"", "\"scope\": \"bus\""},
        {"\"tonal\": 0.8,", ""},
        {"\"tonal\": 0.8", "\"tonal\": \"high\""},
        {"\"hz\": [100, 1000], \"db\": [0, -6]", "\"hz\": [1000, 100], \"db\": [0, -6]"},
        {"\"hz\": [100, 1000], \"db\": [0, -6]", "\"hz\": [100], \"db\": [0]"},
        {"\"band_hz\": [50, 8000]", "\"band_hz\": [8000, 50]"},
        {"\"ratio\": 2,", ""},
        {"\"id\": \"x\",", "\"id\": \"x\", \"gain_db\": 30,"},
        {"\"id\": \"x\"", "\"id\": \"\""},
    };
    for (const auto& b : bad) {
        const std::string text = replaced(kGood, b.first, b.second);
        CHECK(text != kGood);
        error.clear();
        CHECK(!parse_profiles(text, set, error));
        CHECK(!error.empty());
        CHECK(set.size() == kept.size() && set[0].id == kept[0].id);  // nothing changed
    }
    CHECK(!parse_profiles("not json", set, error));
    CHECK(!parse_profiles("[]", set, error));
    // Out-of-range numbers are clamped to the plugin's ceilings, not obeyed.
    CHECK(parse_profiles(replaced(replaced(kGood, "\"air_max_db\": 2", "\"air_max_db\": 40"), "\"max_gr_db\": 4",
                                  "\"max_gr_db\": 40"),
                         set, error));
    CHECK(set[0].rt.air_max_db == kMaxAirDb && set[0].rt.dynamics.max_gr_db == kMaxGainReductionDb);
    return 0;
}

int test_curve() {
    BandArray c{};
    std::string error;
    CHECK(curve_from_points({100.0, 1000.0, 10000.0}, {0.0, -6.0, -6.0}, c, error));
    const BandArray hz = sonora::tonaltrim::band_centres();
    for (std::uint32_t b = 0; b < kBands; ++b) {
        double want = -6.0;
        if (hz[b] <= 100.0) want = 0.0;
        else if (hz[b] < 1000.0) want = -6.0 * std::log10(hz[b] / 100.0);
        CHECK(std::fabs(c[b] - want) < 1e-9);
    }
    CHECK(!curve_from_points({100.0}, {0.0}, c, error));
    CHECK(!curve_from_points({100.0, 100.0}, {0.0, 1.0}, c, error));
    CHECK(!curve_from_points({-1.0, 100.0}, {0.0, 1.0}, c, error));
    return 0;
}

// Each profile's own target, offset and roughened, is recognised as itself.
int test_suggest() {
    const auto& set = factory_profiles(Variant::Track);
    const BandArray hz = sonora::tonaltrim::band_centres();
    for (const Profile& p : set) {
        BandArray measured{};
        for (std::uint32_t b = 0; b < kBands; ++b) {
            const bool in = hz[b] >= p.rt.low_hz && hz[b] <= p.rt.high_hz;
            // Inside the limits: the target, 7 dB up, +/-1 dB of roughness.
            // Outside: an instrument has little there.
            measured[b] = in ? p.rt.target_db[b] + 7.0 + ((b % 2) ? 1.0 : -1.0) : -40.0;
        }
        const Profile* got = suggest_profile(set, measured);
        CHECK(got != nullptr);
        std::printf("a %s-shaped source is suggested \"%s\"\n", p.id.c_str(), got->id.c_str());
        CHECK(got->id == p.id);
    }
    CHECK(suggest_profile({}, BandArray{}) == nullptr);
    CHECK(find_profile(set, "bass") != nullptr && find_profile(set, "theremin") == nullptr);
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    r = r != 0 ? r : test_embedded(Variant::Master, "profiles_master.json");
    r = r != 0 ? r : test_embedded(Variant::Track, "profiles_track.json");
    r = r != 0 ? r : test_refusals();
    r = r != 0 ? r : test_curve();
    r = r != 0 ? r : test_suggest();
    if (r == 0) std::printf("test_native_finisher_profiles: pass\n");
    return r;
}
