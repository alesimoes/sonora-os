// SPDX-License-Identifier: GPL-3.0-or-later
//
// The FeatureBundle JSON codec (ADR-0307 §2): the golden file is what the
// codec writes, byte for byte, and decodes to the bundle it was written
// from; engine/control's emitter is pinned to the same file. Unknown,
// missing and mistyped keys are refused with the key's path, so neither side
// can drift silently, and a refused bundle never reaches a request.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "sonora/assistant/feature_bundle_json.h"

using namespace sonora::assistant;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

bool mentions(const std::string& text, const char* what) {
    if (text.find(what) != std::string::npos) return true;
    std::fprintf(stderr, "  expected \"%s\" in: %s\n", what, text.c_str());
    return false;
}

std::string golden() {
    std::ifstream in(BUNDLE_GOLDEN, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

// The bundle the golden file holds, with values a float carries exactly.
FeatureBundle sample() {
    FeatureBundle b;
    b.base_revision = 41;
    b.sample_rate = 48000.0;
    b.intent = "vocal upfront";
    b.mix = {-14.5, -1.25, 6.5, 12.0, 0.75,
             {-30, -24, -20, -18, -19, -21, -24, -28, -33, -40}, true};
    TrackFeatures vox;
    vox.track_id = 12;
    vox.name = "Vox";
    vox.channels = 1;
    vox.gain_db = -3.0;
    vox.inserts = {"Channel EQ", "Compressor"};
    vox.sends.push_back({30, 20, -12.0, false});
    vox.measured = {-18.5, -3.5, 4.0, 14.25, 1.0,
                    {-40, -32, -26, -22, -20, -21, -23, -27, -31, -38}, true};
    TrackFeatures gtr;
    gtr.track_id = 13;
    gtr.name = "Gtr L/R";
    gtr.channels = 2;
    gtr.pan = -0.5;
    gtr.muted = true;
    b.tracks = {vox, gtr};
    BusFeatures verb;
    verb.bus_id = 20;
    verb.name = "Verb";
    verb.gain_db = -6.0;
    verb.inserts = {"Plate"};
    b.buses = {verb};
    return b;
}

bool same(const Measurements& a, const Measurements& b) {
    return a.integrated_lufs == b.integrated_lufs && a.true_peak_dbtp == b.true_peak_dbtp &&
           a.loudness_range_lu == b.loudness_range_lu && a.crest_db == b.crest_db &&
           a.correlation == b.correlation && a.band_db == b.band_db && a.measured == b.measured;
}

bool same(const FeatureBundle& a, const FeatureBundle& b) {
    if (a.base_revision != b.base_revision || a.sample_rate != b.sample_rate ||
        a.intent != b.intent || !same(a.mix, b.mix) || a.tracks.size() != b.tracks.size() ||
        a.buses.size() != b.buses.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.tracks.size(); ++i) {
        const TrackFeatures& x = a.tracks[i];
        const TrackFeatures& y = b.tracks[i];
        if (x.track_id != y.track_id || x.name != y.name || x.channels != y.channels ||
            x.gain_db != y.gain_db || x.pan != y.pan || x.muted != y.muted ||
            x.inserts != y.inserts || x.sends.size() != y.sends.size() ||
            !same(x.measured, y.measured)) {
            return false;
        }
        for (std::size_t k = 0; k < x.sends.size(); ++k) {
            if (x.sends[k].send_id != y.sends[k].send_id || x.sends[k].bus_id != y.sends[k].bus_id ||
                x.sends[k].level_db != y.sends[k].level_db ||
                x.sends[k].pre_fader != y.sends[k].pre_fader) {
                return false;
            }
        }
    }
    for (std::size_t i = 0; i < a.buses.size(); ++i) {
        if (a.buses[i].bus_id != b.buses[i].bus_id || a.buses[i].name != b.buses[i].name ||
            a.buses[i].gain_db != b.buses[i].gain_db || a.buses[i].inserts != b.buses[i].inserts) {
            return false;
        }
    }
    return true;
}

void golden_is_what_the_codec_writes() {
    const std::string file = golden();
    CHECK(!file.empty());
    std::string text, error;
    CHECK(encode_bundle_json(sample(), text, error));
    if (text != file) {
        std::fprintf(stderr, "FAIL the codec no longer writes %s; it writes:\n%s", BUNDLE_GOLDEN,
                     text.c_str());
        ++failures;
    }
    FeatureBundle back;
    CHECK(decode_bundle_json(file, back, error) && same(back, sample()));
    // Unmeasured is -200 with measured=false, as sonora-analyze says it.
    CHECK(!back.tracks[1].measured.measured && back.tracks[1].measured.integrated_lufs == -200.0);
}

std::string replaced(std::string text, const std::string& from, const std::string& to) {
    const std::size_t at = text.find(from);
    if (at == std::string::npos) {
        std::fprintf(stderr, "  golden has no \"%s\"\n", from.c_str());
        ++failures;
        return text;
    }
    return text.replace(at, from.size(), to);
}

void refusals_name_the_key() {
    const std::string file = golden();
    FeatureBundle out;
    const auto refused = [&](const std::string& text, const char* what) {
        std::string error;
        return !decode_bundle_json(text, out, error) && mentions(error, what);
    };
    CHECK(refused("", "not JSON"));
    CHECK(refused("[]", "bundle is not an object"));
    CHECK(refused(replaced(file, "\"intent\": \"vocal upfront\",\n", ""), "bundle.intent is missing"));
    CHECK(refused(replaced(file, "\"intent\": \"vocal upfront\"", "\"intent\": 3"),
                  "bundle.intent has the wrong type"));
    // A field nobody agreed to send is refused, not carried along.
    CHECK(refused(replaced(file, "\"name\": \"Vox\",", "\"name\": \"Vox\", \"path\": \"/a.wav\","),
                  "tracks[0].path is not a bundle key"));
    CHECK(refused(replaced(file, "\"id\": 12", "\"id\": 0"), "tracks[0].id"));
    CHECK(refused(replaced(file, "\"id\": 12", "\"id\": 1.5"), "tracks[0].id"));
    CHECK(refused(replaced(file, "\"channels\": 1", "\"channels\": 0"), "tracks[0].channels"));
    CHECK(refused(replaced(file, "\"bus\": 20", "\"bus\": -1"), "tracks[0].sends[0].bus"));
    CHECK(refused(replaced(file, "[-30.0, -24.0, ", "[-24.0, "), "mix.band_db is not 10 bands"));
    CHECK(refused(replaced(file, "\"inserts\": [\"Plate\"]", "\"inserts\": [1]"),
                  "buses[0].inserts holds"));
    std::string text, error;
    FeatureBundle bad = sample();
    bad.tracks[0].name = std::string("\xff", 1);
    CHECK(!encode_bundle_json(bad, text, error) && mentions(error, "UTF-8"));
}

void round_trip_of_an_empty_session() {
    FeatureBundle empty;
    std::string text, error;
    CHECK(encode_bundle_json(empty, text, error));
    FeatureBundle back;
    back.intent = "stale";
    CHECK(decode_bundle_json(text, back, error) && same(back, empty));
}

}  // namespace

int main() {
    golden_is_what_the_codec_writes();
    refusals_name_the_key();
    round_trip_of_an_empty_session();
    if (failures == 0) std::printf("assistant_bundle_json: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
