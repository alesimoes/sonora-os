// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora-analyze measure | compare | role-profile` end to end (plan
// finisher.role_rack, A1): WAV files in, one JSON report on stdout that the
// contract validator accepts, and the exit codes. argv[1] is the binary.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

#include "measure_synth.h"
#include "sonora/wav_writer.h"

namespace m = sonora::analyze::measure;
namespace fs = std::filesystem;
using mt::check;
using mt::near;

namespace {

constexpr int kRate = 48000;

struct Run {
    int rc = -1;
    std::string out;
};

// The binary's stdout in a file (stderr stays on the terminal for the log),
// and its exit code.
Run run(const std::string& binary, const std::string& args, const fs::path& dir) {
    const fs::path out = dir / "stdout.json";
    const std::string cmd = "'" + binary + "' " + args + " > '" + out.string() + "'";
    const int status = std::system(cmd.c_str());
    Run r;
    r.rc = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    std::ifstream f(out);
    std::stringstream ss;
    ss << f.rdbuf();
    r.out = ss.str();
    return r;
}

bool write_wav(const fs::path& path, const std::vector<float>& interleaved, int channels) {
    sonora::WavWriter w;
    if (!w.open(path.string(), kRate, static_cast<uint16_t>(channels), sonora::WavWriter::Format::Float32, 0))
        return false;
    const bool ok = w.write(interleaved.data(), interleaved.size() / channels);
    w.close();
    return ok;
}

}  // namespace

int main(int, char** argv) {
    const std::string bin = argv[1];
    char tmpl[] = "/tmp/sonora_measure_cli_XXXXXX";
    if (!mkdtemp(tmpl)) return 1;
    const fs::path dir = tmpl;

    const auto l = mt::pink(8.0, kRate, 1, 0.1), r2 = mt::pink(8.0, kRate, 2, 0.1);
    const auto eq = mt::Biquad::peaking(kRate, 1000.0, 1.0, 6.0);
    const auto raw = mt::interleave(l, r2);
    const auto fin = mt::interleave(mt::through(l, eq), mt::through(r2, eq));
    const auto mix = mt::interleave(mt::pink(8.0, kRate, 3, 0.3), mt::pink(8.0, kRate, 4, 0.3));
    check(write_wav(dir / "raw.wav", raw, 2) && write_wav(dir / "fin.wav", fin, 2) &&
              write_wav(dir / "mix.wav", mix, 2) && write_wav(dir / "mono.wav", mt::pink(2.0, kRate, 5, 0.1), 1),
          "test files written");
    const std::string d = dir.string();

    Run a = run(bin, "measure '" + d + "/raw.wav'", dir);
    m::MeasureReport rep;
    std::string error;
    check(a.rc == 0 && m::read_report(a.out, rep, error), "measure: exit 0 and a valid report (" + error + ")");
    check(rep.kind == m::ReportKind::Measure && rep.source == "raw.wav" && rep.sample_rate == kRate, "measure: kind, label, rate");
    check(near(rep.sections[0].duration_s, 8.0, 1e-3), "measure: whole file");

    a = run(bin, "measure '" + d + "/raw.wav' --section 1:3,4:6 --source take", dir);
    check(a.rc == 0 && m::read_report(a.out, rep, error) && rep.sections.size() == 2 && rep.source == "take",
          "measure: --section and --source");
    a = run(bin, "measure '" + d + "/mono.wav'", dir);
    check(a.rc == 0 && m::read_report(a.out, rep, error), "measure: mono file");

    check(run(bin, "measure '" + d + "/raw.wav' --section 3:1", dir).rc == 2, "measure: inverted --section is usage, exit 2");
    check(run(bin, "measure '" + d + "/raw.wav' --section 0:99", dir).rc == 1, "measure: window past the end, exit 1");
    check(run(bin, "measure", dir).rc == 2, "measure: no file, exit 2");
    check(run(bin, "measure '" + d + "/missing.wav'", dir).rc == 1, "measure: missing file, exit 1");

    a = run(bin, "compare '" + d + "/raw.wav' '" + d + "/fin.wav'", dir);
    check(a.rc == 0 && m::read_report(a.out, rep, error) && rep.kind == m::ReportKind::Compare,
          "compare: exit 0 and a compare report (" + error + ")");
    check(rep.tone.size() == 6 && rep.tone[3].delta_db > 1.5, "compare: the boost shows in the mid tone");
    check(run(bin, "compare '" + d + "/raw.wav' '" + d + "/fin.wav' --check", dir).rc == 3,
          "compare --check: out of tolerance, exit 3");
    check(run(bin, "compare '" + d + "/raw.wav' '" + d + "/raw.wav' --check", dir).rc == 0,
          "compare --check: identical, exit 0");
    check(run(bin, "compare '" + d + "/raw.wav'", dir).rc == 2, "compare: one file, exit 2");

    a = run(bin, "role-profile --role role_a --raw '" + d + "/raw.wav' --finished '" + d + "/fin.wav' --mix '" + d +
                     "/mix.wav' --path boost='" + d + "/raw.wav'",
            dir);
    check(a.rc == 0 && m::read_report(a.out, rep, error) && rep.kind == m::ReportKind::RoleProfile && rep.role == "role_a",
          "role-profile: exit 0 and a role_profile report (" + error + ")");
    check(rep.paths.size() == 1 && rep.paths[0].name == "boost", "role-profile: --path becomes a paths entry");
    check(run(bin, "role-profile --role role_a --raw '" + d + "/raw.wav'", dir).rc == 2, "role-profile: missing options, exit 2");
    check(run(bin, "role-profile --role role_a --raw '" + d + "/raw.wav' --finished '" + d + "/fin.wav' --mix '" + d +
                       "/mix.wav' --path nofile",
              dir)
                  .rc == 2,
          "role-profile: bad --path, exit 2");

    fs::remove_all(dir);
    if (mt::failures()) {
        std::fprintf(stderr, "%d check(s) failed\n", mt::failures());
        return 1;
    }
    std::puts("measure cli: ok");
    return 0;
}
