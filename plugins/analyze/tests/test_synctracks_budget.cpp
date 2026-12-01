// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks budget (owner, 2026-12-01): 40 tracks of 5 minutes at 48 kHz
// through run_sync in at most 180 s, peak memory under about 1 GB. The one
// wall-clock assertion in the suite, by the owner's explicit request; it
// carries the `slow;timing` labels and runs serially, in the nightly only.
// Tracks are generated on each render, so the test itself holds none.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

#include "sync_scenes.h"

using namespace sync_test;

namespace {

constexpr double kSeconds = 300.0;
constexpr int kTracks = 40;

class SessionRenderer final : public UnitRenderer {
public:
    std::vector<double> beats = constant_beats(120.0, kSeconds);
    double rate() const override { return kRate; }
    bool render(const UnitSpec& u, std::vector<std::vector<float>>& m, std::string&) override {
        const int k = std::stoi(u.name);
        m.assign(1, silence(kSeconds));
        if (k == 0) {
            kit_signal(m[0], kit(beats), 1);
            return true;
        }
        Notes n = k % 3 == 0 ? quarters(beats) : bassline(beats, std::uint64_t(k));
        jitter(n, 8.0, 30.0, std::uint64_t(100 + k));
        if (k % 4 == 1) bass(m[0], n, true, std::uint64_t(k));
        else burst(m[0], n, std::uint64_t(k));
        return true;
    }
};

// Peak resident set from /proc when the platform has it; 0 elsewhere.
double peak_mb() {
    std::ifstream f("/proc/self/status");
    std::string line;
    while (std::getline(f, line))
        if (line.rfind("VmHWM:", 0) == 0) return std::stod(line.substr(6)) / 1024.0;
    return 0.0;
}

}  // namespace

int main() {
    SessionRenderer r;
    std::vector<UnitSpec> units;
    for (int k = 0; k < kTracks; ++k) units.push_back({std::to_string(k), {std::uint64_t(k + 1)}});
    SyncSettings s = tight();
    s.reference = "1";
    // The budget is for 4 cores: SONORA_SYNC_THREADS=3 under taskset -c 0-3
    // reproduces the default pool there on a bigger machine.
    if (const char* t = std::getenv("SONORA_SYNC_THREADS")) s.threads = std::atoi(t);
    SyncReport rep;
    std::string error;
    using clock = std::chrono::steady_clock;
    const auto t0 = clock::now();
    auto last = t0;
    int stage_done = 0;
    auto progress = [&](int done, int total) {
        const auto now = clock::now();
        if (done == kTracks || done == total)
            std::printf("  pass %d done at %.1f s\n", done == kTracks ? 1 : 2, std::chrono::duration<double>(now - t0).count());
        last = now;
        stage_done = done;
    };
    SyncDiagnostics diag;
    const bool ok = run_sync(r, units, s, nullptr, progress, rep, error, &diag);
    const double secs = std::chrono::duration<double>(clock::now() - t0).count();
    const double mb = peak_mb();
    std::printf("40 tracks x 5 min: %s in %.1f s, peak memory %.0f MB (%d steps)\n", ok ? "analysed" : error.c_str(), secs, mb,
                stage_done);
    std::printf("  threads %d: pass1 %.1f s, song %.1f s, pass2 %.1f s, same-source %.1f s\n", diag.threads,
                diag.timing.pass1_s, diag.timing.song_s, diag.timing.pass2_s, diag.timing.same_source_s);
    CHECK(ok);
    CHECK(secs <= 180.0);
    CHECK(mb < 1024.0);
    return finish("analyze_synctracks_budget");
}
