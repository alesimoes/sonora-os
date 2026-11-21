// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match Drum contract (ADR-0325): the state round-trips with its
// Timbre and (reserved) Voice references and refuses hostile or
// out-of-range input; latency is 0 unless Aligned; the stage report keeps
// Voice inactive while it is reserved; the Voice asset parses strictly and
// its paths are content addresses; the card block propagates NC from any
// separator and refuses a blend without a voice.
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/json/json.h"
#include "sonora/tonematch_drum/card_drum.h"
#include "sonora/tonematch_drum/fakes.h"
#include "sonora/tonematch_drum/plugin_state.h"
#include "sonora/tonematch_drum/voice_asset.h"

namespace {

using namespace sonora::tonematch_drum;
namespace tm = sonora::tonematch;

int failures = 0;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, \
                         #cond);                                          \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

bool mentions(const std::vector<std::string>& r, const std::string& what) {
    for (const std::string& s : r)
        if (s.find(what) != std::string::npos) return true;
    return false;
}

std::size_t idx(Param p) { return static_cast<std::size_t>(p); }

void test_params() {
    const auto& specs = param_specs();
    for (std::size_t i = 0; i < kParamCount; ++i) {
        CHECK(specs[i].min < specs[i].max);
        CHECK(specs[i].def >= specs[i].min && specs[i].def <= specs[i].max);
        for (std::size_t j = 0; j < i; ++j) CHECK(std::string(specs[i].id) != specs[j].id);
    }
    const PluginState d = default_state();
    // Defaults: Voice silent, no look-ahead, full wet.
    CHECK(d.at(Param::VoiceBlend) == 0.0f && d.at(Param::Aligned) == 0.0f && d.at(Param::Mix) == 1.0f);
    CHECK(std::string(spec(Param::Mix).id) == "mix" && std::string(spec(Param::InputDb).id) == "input_db");
}

void test_state_round_trip() {
    for (DrumClass c : {DrumClass::Kick, DrumClass::Snare}) {
        PluginState s = fakes::fake_state(c);
        s.has_voice = true;
        s.voice = fakes::fake_voice_asset();
        s.params[idx(Param::VoiceBlend)] = 0.35f;
        PluginState back;
        CHECK(parse_state(format_state(s), back).empty());
        CHECK(back == s);
        CHECK(back.cls == c);
    }
    PluginState fresh;
    CHECK(parse_state(R"({"version":1,"class":"snare"})", fresh).empty());
    CHECK(fresh == default_state(DrumClass::Snare) && !fresh.has_timbre && !fresh.has_voice);
}

void test_state_refusals() {
    PluginState s;
    CHECK(mentions(parse_state(R"({"version":2,"class":"kick"})", s), "unsupported version"));
    CHECK(mentions(parse_state(R"({"version":1,"class":"tom"})", s), "kick or snare"));
    CHECK(mentions(parse_state(R"({"version":1,"class":"kick","params":{"mix":1.5}})", s), "out of range"));
    CHECK(mentions(parse_state(R"({"version":1,"class":"kick","params":{"aligned":0.5}})", s), "not an integer"));
    CHECK(mentions(parse_state(R"({"version":1,"class":"kick","params":{"bogus":1}})", s), "unknown"));
    CHECK(mentions(parse_state(R"({"version":1,"class":"kick","extra":1})", s), "unknown key"));
    CHECK(mentions(parse_state(R"({"version":1,"class":"kick","params":{"voice_blend":0.5}})", s), "without a voice"));
    // A path that is not the content address could reach outside the asset dir.
    const std::string sha(64, 'd'), wsha(64, 'e');
    const std::string hostile = R"({"version":1,"class":"kick","voice":{"sha256":")" + sha +
                                R"(","path":"../../etc/passwd","wav_sha256":")" + wsha +
                                R"(","wav_path":"assets/tonematch/)" + wsha + R"(.wav"}})";
    CHECK(mentions(parse_state(hostile, s), "content address"));
    CHECK(s == default_state());  // a refused state leaves the default
}

void test_latency_and_stages() {
    PluginState s = fakes::fake_state();
    CHECK(latency_samples(s, 48000.0) == 0);
    s.params[idx(Param::Aligned)] = 1.0f;
    CHECK(latency_samples(s, 48000.0) == 72);
    CHECK(latency_samples(s, 44100.0) == 66);  // 66.15 rounds to 66
    CHECK(latency_samples(s, 96000.0) == 144);

    s.has_voice = true;
    s.voice = fakes::fake_voice_asset();
    s.params[idx(Param::VoiceBlend)] = 0.5f;
    std::vector<StageStatus> r = stage_report(s);
    CHECK(r.size() == 3 && r[0].stage == Stage::Shape && r[1].stage == Stage::Timbre && r[2].stage == Stage::Voice);
    CHECK(r[0].active && r[1].active);
    CHECK(!kVoiceAvailable && !r[2].active && r[2].reason.find("owner decision") != std::string::npos);
    r = stage_report(s, true);  // the D4 build
    CHECK(r[2].active && r[2].reason.empty());
    s.params[idx(Param::VoiceBlend)] = 0.0f;
    s.params[idx(Param::ShapeAmount)] = 0.0f;
    s.params[idx(Param::TimbreVariant)] = 0.0f;
    r = stage_report(s, true);
    CHECK(!r[0].active && !r[1].active && !r[2].active);
    CHECK(!stage_report(default_state())[1].active);
}

void test_voice() {
    for (DrumClass c : {DrumClass::Kick, DrumClass::Snare}) {
        const VoiceParams v = fakes::fake_voice(c);
        CHECK(validate_voice(v).empty());
        VoiceParams back;
        CHECK(parse_voice(format_voice(v), back).empty());
        CHECK(back == v);
    }
    VoiceParams bad = fakes::fake_voice();
    bad.length_s = 1.5f;  // > 1 s would not be a one-shot
    CHECK(mentions(validate_voice(bad), "length_s"));
    bad = fakes::fake_voice();
    bad.modes.clear();
    CHECK(mentions(validate_voice(bad), "modes"));
    bad = fakes::fake_voice();
    bad.sample_rate = 44100;
    CHECK(mentions(validate_voice(bad), "48000"));
    bad = fakes::fake_voice();
    bad.modes[0].freq_hz = 30000.0f;
    CHECK(mentions(validate_voice(bad), "freq_hz"));
    VoiceParams out;
    CHECK(mentions(parse_voice(R"({"schema":2})", out), "schema"));
    std::string extra = format_voice(fakes::fake_voice());
    extra.insert(1, R"("audio":[0.1],)");  // no reference audio may ride along
    CHECK(mentions(parse_voice(extra, out), "unknown key audio"));

    const VoiceAsset a = fakes::fake_voice_asset();
    CHECK(validate_voice_asset(a).empty());
    CHECK(a.relative_path == "assets/tonematch/" + a.sha256 + ".voice.json");
    CHECK(a.wav_relative_path == "assets/tonematch/" + a.wav_sha256 + ".wav");
    CHECK(voice_json_relative_path("nothex").empty());
    VoiceAsset same = a;
    same.wav_sha256 = a.sha256;
    same.wav_relative_path = voice_wav_relative_path(a.sha256);
    CHECK(mentions(validate_voice_asset(same), "share a hash"));
}

void test_card_block() {
    for (tm::Mode m : {tm::Mode::Capture, tm::Mode::Isolated, tm::Mode::Mix}) {
        const DrumBlock d = fakes::fake_drum_block(m);
        tm::TonematchBlock t = tm::fakes::fake_block(m);
        CHECK(validate_drum_block(d, t).empty());
        DrumBlock back;
        CHECK(read_drum_block(drum_block_value(d), back).empty());
        CHECK(back == d);
    }
    tm::TonematchBlock t = tm::fakes::fake_block(tm::Mode::Mix);
    DrumBlock d = fakes::fake_drum_block(tm::Mode::Mix);
    d.separators.push_back({"piece-separator", "CC-BY-NC-4.0"});
    CHECK(mentions(validate_drum_block(d, t), "personal_non_commercial"));
    t.licence_label = tm::LicenceLabel::PersonalNonCommercial;
    CHECK(validate_drum_block(d, t).empty());
    d.separators.clear();
    CHECK(mentions(validate_drum_block(d, t), "needs at least one separator"));

    d = fakes::fake_drum_block();
    const tm::TonematchBlock iso = tm::fakes::fake_block();
    d.blend = 0.4f;
    CHECK(mentions(validate_drum_block(d, iso), "without a voice"));
    d.voice_sha256 = std::string(64, 'd');
    CHECK(validate_drum_block(d, iso).empty());
    d.hits_used = 3;
    CHECK(mentions(validate_drum_block(d, iso), "fewer than 4"));
    d = fakes::fake_drum_block();
    d.separators = {{"hpss", "own"}};
    CHECK(mentions(validate_drum_block(d, tm::fakes::fake_block(tm::Mode::Capture)), "capture"));

    sonora::json::Value v = drum_block_value(fakes::fake_drum_block());
    v.set("reference_name", sonora::json::Value::string("x"));  // never a name
    DrumBlock out;
    CHECK(mentions(read_drum_block(v, out), "unknown key"));
}

}  // namespace

int main() {
    test_params();
    test_state_round_trip();
    test_state_refusals();
    test_latency_and_stages();
    test_voice();
    test_card_block();
    if (failures != 0) {
        std::fprintf(stderr, "native_tonematch_drum_contract: %d failure(s)\n", failures);
        return 1;
    }
    std::puts("native_tonematch_drum_contract: ok");
    return 0;
}
