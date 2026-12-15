// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora-analyze guitar-rebuild` (ADR-0379): exit codes, the refusals, and the
// proposal and fine report it writes for WAV files of synthetic signals.
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>

#include "commands.h"
#include "guitar_rebuild_synth.h"
#include "sonora/api/guitar_rebuild.h"

using namespace sonora::analyze;
using namespace sonora::analyze::test;
namespace app = sonora::analyze::app;
namespace fs = std::filesystem;

namespace {

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

int run(const std::vector<std::string>& args, const std::atomic<bool>& cancel) { return app::run_guitar_rebuild_command(args, cancel); }

}  // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / ("dsp_guitar_rebuild_command_" + std::to_string(std::random_device{}()));
    fs::create_directories(dir);
    const std::atomic<bool> no{false}, yes{true};
    check(run({}, no) == 2, "no arguments is a usage error");
    check(run({"ref.wav", "--region", "0:3", "--bus", "g.wav"}, no) == 2, "a 3 s region is refused");
    check(run({"ref.wav", "--region", "0:10"}, no) == 2, "the bus is required");
    check(run({"ref.wav", "--region", "0:10", "--bus", "g.wav", "--frob", "1"}, no) == 2, "an unknown option is refused");
    check(run({"ref.wav", "--region", "0:10", "--bus", "g.wav", "--tolerance", "9"}, no) == 2, "a tolerance of 9 dB is refused");
    check(run({"nothing.wav", "--region", "0:10", "--bus", "nothing_bus.wav", "--isolate", "none"}, no) == 1, "a missing file fails");

    MonoBuffer ref = part_noise({{80, 150}, {150, 500}, {500, 1200}, {1200, 3500, 1.0}, {3500, 5000}, {5000, 9000, -3.0}}, 0.1, 6.0, 51, 3.0);
    MonoBuffer bus = part_noise({{80, 150}, {150, 500, 5.0}, {500, 1200}, {1200, 3500, -4.0}, {3500, 5000}, {5000, 9000, 3.0}}, 0.1, 6.0, 52, 3.0);
    const std::string rp = (dir / "ref.wav").string(), bp = (dir / "bus.wav").string();
    check(write_wav(rp, ref) && write_wav(bp, bus), "wavs written");
    check(run({rp, "--region", "0:6", "--bus", bp, "--isolate", "none", "--out", (dir / "p.json").string()}, yes) == 130, "a raised flag is exit 130");
    const std::string out = (dir / "p.json").string();
    const int rc = run({rp, "--region", "0:6", "--bus", bp, "--isolate", "none", "--out", out, "--session", (dir / "session").string()}, no);
    check(rc == 0, "the run succeeds");
    sonora::api::RebuildProposal p;
    std::string why;
    check(sonora::api::decode_rebuild_proposal(slurp(out), p, why), "the proposal decodes: " + why);
    check(p.render.rendered() && fs::exists(dir / "session" / p.render.audio_file) && fs::exists(dir / "session" / p.render.gains_file) &&
              fs::exists(dir / "session" / p.render.sidecar),
          "the render's three files are under Audio Files/");
    check(p.predicted.iterations >= 1 && p.predicted.iterations <= 50, "the passes are counted");
    check(!p.notes.empty(), "notes say what was approximate");
    fs::remove_all(dir);
    if (failures() == 0) std::puts("dsp_guitar_rebuild_command: ok");
    return failures() == 0 ? 0 : 1;
}
