// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora-analyze separate` and `models --licences` end to end (ADR-0328):
// exit codes, the stem files, the report's path/label/fallback fields, and
// "an existing file is never overwritten". The commands are compiled into
// this test so no subprocess is needed. No model file is needed: the model
// path itself is tested on a fake runner (test_separation) and on a real tiny
// ONNX graph (test_separate_ort, when ONNX Runtime is built).
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "commands.h"
#include "sonora/json/json.h"
#include "sonora/wav_writer.h"

namespace {

namespace fs = std::filesystem;
using namespace sonora::analyze::app;
using sonora::json::Value;

int g_failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}
bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

struct Dir {
    fs::path path = fs::temp_directory_path() / ("sonora_separate_cli_" + std::to_string(std::rand()));
    Dir() { fs::create_directories(path); }
    ~Dir() { std::error_code ec; fs::remove_all(path, ec); }
    std::string at(const std::string& n) const { return (path / n).string(); }
    void write(const std::string& n, const std::string& t) const { std::ofstream(path / n, std::ios::binary) << t; }
};

bool write_wav(const std::string& path, int channels, std::size_t frames) {
    sonora::WavWriter w;
    if (!w.open(path, 44100, static_cast<std::uint16_t>(channels), sonora::WavWriter::Format::Float32, 0)) return false;
    std::vector<float> x(frames * channels);
    for (std::size_t i = 0; i < frames; ++i)
        for (int c = 0; c < channels; ++c) x[i * channels + c] = 0.4f * static_cast<float>(std::sin(2.0 * M_PI * 330.0 * i / 44100.0));
    return w.write(x.data(), frames) && w.close();
}

bool read_json(const std::string& path, Value& v) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    sonora::json::Error e;
    return sonora::json::parse(ss.str(), v, e);
}

std::string entry(const std::string& name, const std::string& status, bool stems) {
    return "{\"name\":\"" + name + "\",\"version\":\"1\",\"file\":\"" + name + ".onnx\",\"url\":\"https://example.invalid/x\","
           "\"sha256\":\"" + std::string(64, '1') + "\",\"size_bytes\":10,\"licence\":\"CC-BY-NC-4.0\","
           "\"licence_url\":\"https://example.invalid/l\",\"weights_status\":\"" + status + "\",\"training_data_note\":\"n\","
           "\"card\":\"brain/models/" + name + ".md\",\"onnx_opset\":13,"
           "\"input\":{\"sample_rate\":44100,\"channels\":2,\"layout\":\"waveform_stems_v1\"},\"outputs\":[\"s\"],"
           "\"ort_min_api\":1,\"attribution\":\"a\"" + (stems ? ",\"stems\":[\"vocals\",\"other\"]" : "") + "}";
}
std::string manifest(const std::vector<std::string>& entries) {
    std::string t = "{\"schema\":1,\"models\":[";
    for (std::size_t i = 0; i < entries.size(); ++i) t += (i ? "," : "") + entries[i];
    return t + "]}";
}

int run(int (*fn)(const std::vector<std::string>&, const std::atomic<bool>&), std::vector<std::string> a) {
    std::atomic<bool> cancel{false};
    return fn(a, cancel);
}
int separate(std::vector<std::string> a) { return run(run_separate_command, std::move(a)); }
int models(std::vector<std::string> a) { return run(run_models_command, std::move(a)); }

std::string str_of(const Value* v) { return v && v->is_string() ? v->text() : std::string("<not a string>"); }

void test_usage() {
    check(separate({}) == 2, "separate: no arguments is usage");
    check(separate({"x.wav"}) == 2, "separate: --out-dir is required");
    check(separate({"x.wav", "--out-dir", "d", "--method", "bogus"}) == 2, "separate: unknown method");
    check(separate({"x.wav", "--out-dir", "d", "--frobnicate", "1"}) == 2, "separate: unknown option");
    check(models({}) == 2, "models: needs --licences");
}

void test_hpss_end_to_end() {
    Dir d;
    check(write_wav(d.at("song.wav"), 2, 44100), "fixture written");
    check(separate({d.at("song.wav"), "--out-dir", d.at("out"), "--method", "hpss", "--out", d.at("r.json")}) == 0, "hpss run exits 0");
    check(fs::exists(d.at("out/song.harmonic.wav")) && fs::exists(d.at("out/song.percussive.wav")), "stem files written");
    Value r;
    check(read_json(d.at("r.json"), r), "report is JSON");
    check(str_of(r.find("pass")) == "separate" && str_of(r.find("path")) == "hpss", "report names the hpss path");
    check(r.find("label")->type() == Value::Type::Null && r.find("fallback_reason")->type() == Value::Type::Null, "asked for hpss: no label, no fallback reason");
    check(r.find("stems")->items().size() == 2, "report lists the stems");

    check(separate({d.at("song.wav"), "--out-dir", d.at("out"), "--method", "hpss"}) == 1, "a second run refuses to overwrite");
    check(fs::exists(d.at("out/song.harmonic.wav")), "the first run's files are intact");
    check(separate({d.at("missing.wav"), "--out-dir", d.at("o2"), "--method", "hpss"}) == 1, "missing input exits 1");
    check(!fs::exists(d.at("o2/missing.harmonic.wav")), "and writes nothing");
}

void test_auto_fallback_is_reported() {
    Dir d;
    write_wav(d.at("song.wav"), 1, 44100);
    Value r;
    // No manifest at all.
    check(separate({d.at("song.wav"), "--out-dir", d.at("a"), "--manifest", d.at("nope.json"), "--out", d.at("a.json")}) == 0, "auto with no manifest still separates");
    check(read_json(d.at("a.json"), r) && str_of(r.find("path")) == "hpss" && has(str_of(r.find("fallback_reason")), "manifest"), "the missing manifest is the stated reason");
    // An NC model in the manifest whose file is not here, switch on.
    d.write("m.json", manifest({entry("sep", "non_commercial", true)}));
    check(separate({d.at("song.wav"), "--out-dir", d.at("b"), "--manifest", d.at("m.json"), "--models-dir", d.at("none"),
                    "--allow-non-commercial-models", "--out", d.at("b.json")}) == 0, "not installed: auto falls back");
    check(read_json(d.at("b.json"), r) && has(str_of(r.find("fallback_reason")), "not installed"), "reason: not installed on this machine");
    // The switch off: refused, with the switch named.
    check(separate({d.at("song.wav"), "--out-dir", d.at("c"), "--manifest", d.at("m.json"), "--out", d.at("c.json")}) == 0, "switch off: auto falls back");
    check(read_json(d.at("c.json"), r) && has(str_of(r.find("fallback_reason")), "allow_non_commercial_models"), "reason names the switch");
    // Asking for a model is not asking for a fallback.
    check(separate({d.at("song.wav"), "--out-dir", d.at("d"), "--manifest", d.at("m.json"), "--method", "model"}) == 1, "method=model refused is exit 1");
    check(!fs::exists(d.at("d")), "...and nothing is written");
    check(separate({d.at("song.wav"), "--out-dir", d.at("e"), "--manifest", d.at("m.json"), "--model", "other"}) == 1, "an unknown named model is exit 1");
}

void test_models_licences() {
    Dir d;
    d.write("m.json", manifest({entry("free", "cleared", false), entry("cond", "conditional", false), entry("sep", "non_commercial", true)}));
    Value r;
    check(models({"--licences", "--manifest", d.at("m.json"), "--models-dir", d.path.string(), "--out", d.at("r.json")}) == 0, "audit exits 0");
    check(read_json(d.at("r.json"), r), "audit report is JSON");
    check(r.find("entries")->items().size() == 2, "only entries that are not cleared are listed");
    check(r.find("non_commercial_count")->is_number() && !r.find("distributable")->as_bool(), "one nc entry: not distributable");
    check(str_of(r.find("entries")->items()[1].find("weights_status")) == "non_commercial", "status shown");
    check(models({"--licences", "--distributable", "--manifest", d.at("m.json"), "--out", d.at("r2.json")}) == 1, "--distributable fails with an nc entry");
    d.write("clean.json", manifest({entry("free", "cleared", false), entry("cond", "conditional", false)}));
    check(models({"--licences", "--distributable", "--manifest", d.at("clean.json"), "--out", d.at("r3.json")}) == 0, "--distributable passes without nc");
    // The local manifest is merged in.
    d.write("local.json", manifest({entry("sep", "non_commercial", true)}));
    check(models({"--licences", "--distributable", "--manifest", d.at("clean.json"), "--local-manifest", d.at("local.json"), "--out", d.at("r4.json")}) == 1, "a local nc entry counts");
    check(models({"--licences", "--manifest", d.at("absent.json")}) == 1, "a missing manifest is exit 1");
}

}  // namespace

int main() {
    test_usage();
    test_hpss_end_to_end();
    test_auto_fallback_is_reported();
    test_models_licences();
    if (g_failures) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::puts("separate cli: ok");
    return 0;
}
