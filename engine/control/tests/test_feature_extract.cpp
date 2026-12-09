// SPDX-License-Identifier: GPL-3.0-or-later
//
// The session as the Mix Assistant's FeatureBundle JSON (ADR-0307 §4): the
// keys are the assistant codec's, pinned by reading its golden file; the
// values come from the snapshot and the analysis; no media path and no
// plug-in parameter leaves; an unmeasured strip says measured=false at -200.
#include <cstddef>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "sonora/feature_extract.h"
#include "sonora/json/json.h"

using namespace sonora;

namespace {

// The engine's default capacity (--max-tracks); the golden session is far below it.
constexpr std::size_t kCapacity = 256;

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

std::string read_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

json::Value parse(const std::string& text) {
    json::Value v;
    json::Error e;
    if (!json::parse(text, v, e)) std::fprintf(stderr, "  parse: %s\n", e.message.c_str());
    return v;
}

// Same keys in the same order, same types, all the way down; an array of
// objects is compared by its first element, band_db by its length.
bool same_shape(const json::Value& a, const json::Value& b, const std::string& path) {
    if (a.type() != b.type()) {
        std::fprintf(stderr, "  %s: types differ\n", path.c_str());
        return false;
    }
    if (a.is_object()) {
        if (a.members().size() != b.members().size()) {
            std::fprintf(stderr, "  %s: key counts differ\n", path.c_str());
            return false;
        }
        for (std::size_t i = 0; i < a.members().size(); ++i) {
            const auto& [ka, va] = a.members()[i];
            const auto& [kb, vb] = b.members()[i];
            if (ka != kb) {
                std::fprintf(stderr, "  %s: key %s against %s\n", path.c_str(), ka.c_str(),
                             kb.c_str());
                return false;
            }
            if (!same_shape(va, vb, path + "." + ka)) return false;
        }
        return true;
    }
    if (a.is_array()) {
        if (path.size() >= 7 && path.compare(path.size() - 7, 7, "band_db") == 0) {
            return a.items().size() == b.items().size();
        }
        if (a.items().empty() || b.items().empty()) return true;
        return same_shape(a.items()[0], b.items()[0], path + "[0]");
    }
    return true;
}

const json::Value* at(const json::Value& v, const char* key) {
    const json::Value* f = v.find(key);
    if (f == nullptr) std::fprintf(stderr, "  missing %s\n", key);
    return f;
}

double number(const json::Value& v, const char* key) {
    double d = 0.0;
    const json::Value* f = at(v, key);
    if (f != nullptr) f->to_double(d);
    return d;
}

model::Insert insert(model::Id id, std::uint8_t slot, const char* name) {
    model::Insert i;
    i.id = id;
    i.slot = slot;
    i.plugin.id = "urn:sonora:native:secret-uri";
    i.plugin.name = name;
    return i;
}

// The golden file's session: Vox (12) with two inserts and a send (30) to
// Verb (20), Gtr L/R (13) muted, panned, unmeasured. Plus what must not
// show: a MIDI track, an implicit hardware-path bus, a media path and an
// insert's parameter values.
model::Snapshot golden_session() {
    model::Snapshot s = model::new_session(model::SessionSettings{});
    s.revision = 41;
    auto edit = std::make_shared<model::EditState>(*s.edit);
    auto vox = std::make_shared<model::TrackEdit>();
    vox->id = 12;
    vox->name = "Vox";
    vox->channels = 1;
    vox->inserts = {insert(40, 0, "Channel EQ"), insert(41, 1, "Compressor")};
    vox->sends.push_back(model::Send{30, 0, 20});
    auto gtr = std::make_shared<model::TrackEdit>();
    gtr->id = 13;
    gtr->name = "Gtr L/R";
    gtr->channels = 2;
    auto midi = std::make_shared<model::TrackEdit>();
    midi->id = 14;
    midi->name = "Piano MIDI";
    midi->channels = 0;
    midi->kind = model::TrackKind::Midi;
    edit->tracks = {vox, gtr, midi};
    model::Bus verb;
    verb.id = 20;
    verb.name = "Verb";
    verb.inserts = {insert(42, 0, "Plate")};
    model::Bus path;
    path.id = 21;
    path.name = "Out 3-4";
    path.implicit = true;
    edit->buses = {verb, path};
    s.edit = edit;
    auto pool = std::make_shared<model::SourcePool>();
    model::Source src;
    src.id = 50;
    src.path = "Audio Files/Vox_01.wav";
    pool->sources.push_back(src);
    s.sources = pool;

    model::TrackMix vm;
    vm.track = 12;
    vm.gain_db = -3.0f;
    model::TrackMix gm;
    gm.track = 13;
    gm.pan = -0.5f;
    gm.mute = true;
    s.mix.tracks = {vm, gm};
    model::SendMix sm;
    sm.send = 30;
    sm.level_db = -12.0f;
    s.mix.sends = {sm};
    model::BusMix bm;
    bm.bus = 20;
    bm.gain_db = -6.0f;
    s.mix.buses = {bm};
    model::InsertMix im;
    im.insert = 41;
    im.params.push_back(model::ParamValue{"threshold_secret", -17.25f});
    s.mix.inserts = {im};
    return s;
}

MixAnalysis vox_measured() {
    MixAnalysis a;
    TrackAnalysis vox;
    vox.track = 12;
    vox.frames = 48000;
    vox.lufs = -18.5;
    vox.true_peak_dbtp = -3.5;
    vox.peak_dbfs = -4.0;
    vox.rms_dbfs = -18.25;   // crest 14.25 dB
    TrackAnalysis gtr;       // the pass could not read it
    gtr.track = 13;
    gtr.problem = "Audio Files/Gtr.wav: cannot open";
    a.tracks = {vox, gtr};
    return a;
}

void keys_match_the_assistant_golden() {
    const model::Snapshot s = golden_session();
    const MixAnalysis a = vox_measured();
    std::string text, error;
    CHECK(extract_features_json(s, &a, kCapacity, text, error));
    const json::Value ours = parse(text);
    const json::Value golden = parse(read_file(BUNDLE_GOLDEN));
    CHECK(golden.is_object());
    CHECK(same_shape(ours, golden, "bundle"));
}

void values_come_from_the_snapshot_and_analysis() {
    const model::Snapshot s = golden_session();
    const MixAnalysis a = vox_measured();
    std::string text, error;
    CHECK(extract_features_json(s, &a, kCapacity, text, error));
    const json::Value v = parse(text);
    CHECK(number(v, "base_revision") == 41.0);
    CHECK(number(v, "sample_rate") == 48000.0);
    const json::Value* tracks = at(v, "tracks");
    CHECK(tracks != nullptr && tracks->items().size() == 2);   // the MIDI track left out
    if (tracks == nullptr || tracks->items().size() != 2) return;
    const json::Value& vox = tracks->items()[0];
    CHECK(at(vox, "name")->text() == "Vox");
    CHECK(number(vox, "gain_db") == -3.0);
    CHECK(at(vox, "inserts")->items().size() == 2);
    CHECK(at(vox, "inserts")->items()[1].text() == "Compressor");
    const json::Value& send = at(vox, "sends")->items().at(0);
    CHECK(number(send, "id") == 30.0 && number(send, "bus") == 20.0);
    CHECK(number(send, "level_db") == -12.0);
    CHECK(!at(send, "pre_fader")->as_bool());
    const json::Value& vm = *at(vox, "measurements");
    CHECK(at(vm, "measured")->as_bool());
    CHECK(number(vm, "integrated_lufs") == -18.5);
    CHECK(number(vm, "true_peak_dbtp") == -3.5);
    CHECK(number(vm, "crest_db") == 14.25);
    const json::Value& gtr = tracks->items()[1];
    CHECK(number(gtr, "channels") == 2.0 && number(gtr, "pan") == -0.5);
    CHECK(at(gtr, "muted")->as_bool());
    const json::Value& gm = *at(gtr, "measurements");
    CHECK(!at(gm, "measured")->as_bool());
    CHECK(number(gm, "integrated_lufs") == -200.0);
    CHECK(number(gm, "true_peak_dbtp") == -200.0);
    const json::Value* buses = at(v, "buses");
    CHECK(buses != nullptr && buses->items().size() == 1);   // the implicit path left out
    if (buses != nullptr && buses->items().size() == 1) {
        CHECK(number(buses->items()[0], "gain_db") == -6.0);
        CHECK(at(buses->items()[0], "inserts")->items()[0].text() == "Plate");
    }
    // The engine does not measure the mix itself.
    CHECK(!at(*at(v, "mix"), "measured")->as_bool());
}

void no_path_no_parameter_no_uri() {
    const model::Snapshot s = golden_session();
    const MixAnalysis a = vox_measured();
    std::string text, error;
    CHECK(extract_features_json(s, &a, kCapacity, text, error));
    CHECK(text.find("Audio Files") == std::string::npos);
    CHECK(text.find(".wav") == std::string::npos);
    CHECK(text.find("threshold_secret") == std::string::npos);
    CHECK(text.find("-17.25") == std::string::npos);
    CHECK(text.find("secret-uri") == std::string::npos);
    CHECK(text.find("Out 3-4") == std::string::npos);
}

void nothing_measured_without_analysis() {
    const model::Snapshot s = golden_session();
    std::string text, error;
    CHECK(extract_features_json(s, nullptr, kCapacity, text, error));
    const json::Value v = parse(text);
    for (const json::Value& t : at(v, "tracks")->items()) {
        const json::Value& m = *at(t, "measurements");
        CHECK(!at(m, "measured")->as_bool());
        CHECK(number(m, "integrated_lufs") == -200.0);
        CHECK(at(m, "band_db")->items().size() == 10);
    }
}

// ADR-0359: the limit is the engine's capacity, not a constant of its own;
// MIDI tracks count, since each sits on the engine track at its position.
void more_tracks_than_the_engine_refused_naming_it() {
    const model::Snapshot s = golden_session();
    const std::size_t n = s.edit->tracks.size();
    std::string text, error;
    CHECK(extract_features_json(s, nullptr, n, text, error));
    CHECK(!extract_features_json(s, nullptr, n - 1, text, error));
    CHECK(error.find("more than the engine's " + std::to_string(n - 1)) != std::string::npos);
    CHECK(error.find("--max-tracks") != std::string::npos);
}

// A track whose audio is digital silence has frames but no level: it must
// not reach Claude as "measured", or a gain step for it looks justified.
void silent_track_is_not_measured() {
    const model::Snapshot s = golden_session();
    MixAnalysis a = vox_measured();
    a.tracks[0].frames = 48000;
    a.tracks[0].peak_dbfs = -200.0;
    a.tracks[0].lufs = -200.0;
    std::string text, error;
    CHECK(extract_features_json(s, &a, kCapacity, text, error));
    const json::Value v = parse(text);
    const json::Value& vm = *at(at(v, "tracks")->items()[0], "measurements");
    CHECK(!at(vm, "measured")->as_bool());
    CHECK(number(vm, "integrated_lufs") == -200.0);
}

}  // namespace

int main() {
    keys_match_the_assistant_golden();
    values_come_from_the_snapshot_and_analysis();
    no_path_no_parameter_no_uri();
    nothing_measured_without_analysis();
    silent_track_is_not_measured();
    more_tracks_than_the_engine_refused_naming_it();
    if (failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("feature_extract: ok");
    return 0;
}
