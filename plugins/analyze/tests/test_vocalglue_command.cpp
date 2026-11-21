// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora-analyze vocalglue` (ADR-0313 §1): usage, exit codes, the files it
// writes, and that it never writes the lead (byte hash before and after,
// also when --out-dir would put a voice on top of it). The command source is
// compiled into this test so the exit codes and the cancel flag run without
// a subprocess. The render cases need Rubber Band; without it they report a
// skip (77) after the rest pass.
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "commands.h"
#include "shifter_provider.h"
#include "vg_audio.h"
#include "sonora/analyze/vocal_glue_report.h"
#include "sonora/json/json.h"
#include "vocalglue_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::vgtest;
namespace app = sonora::analyze::app;
namespace vg = sonora::analyze::vocalglue;
namespace fs = std::filesystem;
namespace json = sonora::json;

namespace {

constexpr double kRate = 48000.0;

int run(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    return app::run_vocalglue_command(args, cancel);
}
int run(const std::vector<std::string>& args) {
    std::atomic<bool> no{false};
    return run(args, no);
}

std::string read_all(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::size_t count_files(const std::string& dir) {
    std::size_t n = 0;
    for (const auto& e : fs::directory_iterator(dir)) {
        (void)e;
        ++n;
    }
    return n;
}

std::string spec_text(bool confirmed, int voices) {
    HarmonySpec s;
    s.key = {0, ScaleMode::Major, 1.0};
    s.key_confirmed = confirmed;
    s.voices = harmony_preset(HarmonyPreset::ThirdAboveSixthBelow);
    if (voices == 1) s.voices.resize(1);
    std::string text, err;
    json::write(harmony_spec_json(s), text, err);
    return text;
}

void write_text(const std::string& path, const std::string& t) {
    std::ofstream(path, std::ios::binary | std::ios::trunc) << t;
}

}  // namespace

int main() {
    const std::string dir = temp_dir("command");
    const std::string vocal = dir + "/lead.wav", mix = dir + "/mix.wav", spec = dir + "/spec.json";
    const SungLine line = sing(c_major_melody(), kRate, 5);
    check(write_wav(vocal, line.audio.samples, kRate), "write the lead");
    std::vector<float> m = progression(0, false, kRate);
    m.resize(line.audio.samples.size() > m.size() ? m.size() : line.audio.samples.size());
    check(write_wav(mix, m, kRate), "write the mix");
    write_text(spec, spec_text(false, 2));
    const std::uint64_t lead_hash = file_hash(vocal);

    // Usage.
    check(run({}) == 2, "no subcommand is usage");
    check(run({"frobnicate"}) == 2, "an unknown subcommand is usage");
    check(run({"harmony"}) == 2, "harmony without files is usage");
    check(run({"harmony", "--vocal", vocal, "--mix", mix, "--spec", spec}) == 2, "harmony without --out-dir is usage");
    check(run({"harmony", "--vocal", vocal, "--mix", mix, "--detect-key", "--spec", spec}) == 2, "--detect-key takes no spec");
    check(run({"harmony", "--vocal", vocal, "--mix", mix, "--bogus", "1"}) == 2, "an unknown option is usage");
    check(run({"seat"}) == 2, "seat without --session and --track is usage (it runs in test_vocalglue_seat_session)");

    // Failures with a message, nothing written.
    check(run({"harmony", "--vocal", dir + "/none.wav", "--mix", mix, "--detect-key"}) == 1, "a missing vocal fails");
    write_text(dir + "/bad.json", "{\"schema\": 1}");
    check(run({"harmony", "--vocal", vocal, "--mix", mix, "--spec", dir + "/bad.json", "--out-dir", dir + "/o0"}) == 1,
          "a malformed spec fails");

    // Key only.
    check(run({"harmony", "--vocal", vocal, "--mix", mix, "--detect-key", "--out", dir + "/key.json"}) == 0, "detect-key runs");
    {
        json::Value root;
        json::Error jerr;
        std::string err;
        const std::string text = read_all(dir + "/key.json");
        check(json::parse(text, root, jerr), "the key report is JSON");
        KeyEstimate k;
        check(root.find("key") && parse_key_estimate(*root.find("key"), k, err), "the key report holds a key estimate");
        check(k.tonic == 0 && k.mode == ScaleMode::Major && k.confidence >= kKeyConfirmBelow,
              "C major is found, confident, from the mix and the singer");
        check(!vocal.empty() && file_hash(vocal) == lead_hash, "key detection leaves the lead alone");
    }

    // A key that is not C: a confident mix in F against a singer in C is below the line.
    {
        std::vector<float> fm = progression(5, false, kRate);
        check(write_wav(dir + "/mix_f.wav", fm, kRate), "write the F mix");
        check(run({"harmony", "--vocal", vocal, "--mix", dir + "/mix_f.wav", "--spec", spec, "--out-dir", dir + "/o1"}) == 1 ||
                  !vg::real_shifter_built(),
              "two keys at odds, unconfirmed: refused");
        check(!fs::exists(dir + "/o1") || count_files(dir + "/o1") == 0, "a refused run writes nothing");
    }

    if (vg::real_shifter_built()) {
        // Lead + mix -> files.
        const std::string out = dir + "/out";
        check(run({"harmony", "--vocal", vocal, "--mix", mix, "--spec", spec, "--out-dir", out, "--out", dir + "/r.json"}) == 0,
              "harmony renders");
        HarmonyReport rep;
        std::string err;
        check(parse_harmony_report(read_all(dir + "/r.json"), rep, err), "the report parses: " + err);
        check(rep.files.size() == 2, "one file per voice");
        for (const auto& f : rep.files) {
            check(fs::exists(fs::path(out) / f.file), "voice file " + f.file + " exists");
            check(fs::file_size(fs::path(out) / f.file) > 44 + line.audio.samples.size() * 4 - 64, "and is the lead's length");
        }
        check(fs::exists(fs::path(out) / "lead_harmony_preview.wav"), "the stereo preview exists");
        check(rep.spec.key.tonic == 0 && rep.spec.key.mode == ScaleMode::Major, "the report names the key used");
        check(file_hash(vocal) == lead_hash, "the lead's bytes are identical after the render");

        // Determinism: the same command, byte-identical files.
        // (The samples, not the bytes: the BWF header carries the date and time of the render.)
        check(run({"harmony", "--vocal", vocal, "--mix", mix, "--spec", spec, "--out-dir", dir + "/out2", "--out", dir + "/r2.json"}) == 0, "again");
        for (const char* name : {"lead_harmony_1.wav", "lead_harmony_2.wav"}) {
            MonoBuffer first, second;
            std::string rerr;
            check(vg::read_mono_file(dir + "/out/" + name, 0.0, 0.0, first, rerr) &&
                      vg::read_mono_file(dir + "/out2/" + name, 0.0, 0.0, second, rerr) &&
                      first.samples == second.samples && !first.samples.empty(),
                  std::string("the same command gives the same samples in ") + name);
        }

        // A voice file that is the lead itself (a symlink under the name the
        // first voice gets): refused, the lead's bytes untouched.
        fs::create_directories(dir + "/trap");
        std::error_code ec;
        fs::create_symlink(vocal, dir + "/trap/lead_harmony_1.wav", ec);
        check(!ec, "make the symlink");
        check(run({"harmony", "--vocal", vocal, "--mix", mix, "--spec", spec, "--out-dir", dir + "/trap"}) == 1,
              "a voice file that is the lead itself is refused");
        check(file_hash(vocal) == lead_hash, "and the lead is untouched");

        // Cancel: 130 and no file.
        std::atomic<bool> stop{true};
        check(run({"harmony", "--vocal", vocal, "--mix", mix, "--spec", spec, "--out-dir", dir + "/o3"}, stop) == 130, "cancel is 130");
        check(!fs::exists(dir + "/o3") || count_files(dir + "/o3") == 0, "a cancelled run writes nothing");
    }
    fs::remove_all(dir);
    if (failures() == 0 && !vg::real_shifter_built()) {
        std::puts("SKIP: no Rubber Band in this build; the render cases did not run");
        return 77;
    }
    if (failures() == 0) std::puts("vocalglue command: all passed");
    return failures() == 0 ? 0 : 1;
}
