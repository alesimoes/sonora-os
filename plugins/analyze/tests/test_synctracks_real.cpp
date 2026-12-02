// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks on the owner's real session (a live band, no click; ADR-0353
// amendment 2026-12-01). The audio is private and never in the repository:
// the test runs where SONORA_REAL_STEMS (default /mnt/dados/sonora-test-stems)
// and SONORA_REAL_SESSION (default the read-only backup below) exist, and
// is reported skipped (exit 77) everywhere else.
//
// Expected values, measured with a Python replica of the onset detector and
// of live_tempo.cpp on the session's regions rendered pre-fader
// (2026-12-01): every source of the kit gave 107.1 to 109.0 bpm (kick 108.1,
// snare 109.0, overheads 107.2, the whole band 107.1; local 20 s windows
// 104 to 112), the beat line 107.9; the owner hears the drummer "around
// 110". Kick and snare: 489 and 482 strong own onsets over 197 s of playing,
// about 5 a bar. The binary before the fix: BMB 0 onsets (fader -140.6 dB),
// no tempo found in the full session.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "bed_render.h"
#include "synctracks/sync_pipeline.h"
#include "synctracks/units.h"

namespace {

using namespace sonora::analyze;

int failures = 0;

#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);     \
            ++failures;                                                  \
        }                                                                \
    } while (0)

bool exists(const std::string& p) {
    std::error_code ec;
    return std::filesystem::exists(p, ec);
}

std::string env_or(const char* name, const char* fallback) {
    const char* v = std::getenv(name);
    return v && *v ? std::string(v) : std::string(fallback);
}

constexpr double kMeasuredBpm = 108.0;  // 107.1..109.0 by source, see above
constexpr double kBpmTolerance = 3.0;
constexpr double kMinOnsetsPerBar = 2.0;

bool is_kit(const std::string& name) {
    for (const char* k : {"BMB", "BMB.dup1", "BMB.dup2", "CX", "CXVerb", "CX.dup2", "T1", "T2", "T3", "CH", "OVERS"})
        if (name == k) return true;
    return false;
}

}  // namespace

int main() {
    const std::string stems = env_or("SONORA_REAL_STEMS", "/mnt/dados/sonora-test-stems");
    const std::string session = env_or("SONORA_REAL_SESSION", "/mnt/dados/backup-uofend-2026-12-01/uofend-sonora-os.sonora");
    if (!exists(stems) || !exists(session)) {
        std::printf("SKIPPED: the owner's real session is not on this machine (SONORA_REAL_STEMS=%s, SONORA_REAL_SESSION=%s)\n",
                    stems.c_str(), session.c_str());
        return 77;
    }
    std::string error;
    vocalglue::SessionBedRenderer bed;
    if (!bed.load(session, error)) {
        std::printf("FAIL: %s\n", error.c_str());
        return 1;
    }
    synctracks::SyncSettings set;
    const auto units = synctracks::session_units(bed.snapshot(), {});
    set.session_bpm = synctracks::session_bpm(bed.snapshot());
    set.session_bpm_set = synctracks::session_bpm_set(bed.snapshot());
    set.beats_per_bar = synctracks::session_beats_per_bar(bed.snapshot());
    synctracks::SessionUnitRenderer renderer(bed);
    SyncReport report;
    synctracks::SyncDiagnostics diag;
    const bool ok = synctracks::run_sync(renderer, units, set, nullptr, {}, report, error, &diag);
    std::printf("real session: %s\n", ok ? "ran" : error.c_str());
    CHECK(ok);
    if (!ok) return 1;
    std::printf("tempo %.2f bpm (live %d, class %s), reference %s\n", report.bpm, int(diag.live),
                synctracks::tempo_class_name(diag.tempo.klass), report.units[diag.reference].name.c_str());
    CHECK(report.tempo_found);
    CHECK(std::fabs(report.bpm - kMeasuredBpm) <= kBpmTolerance);
    CHECK(is_kit(report.units[diag.reference].name));
    const double bars = double(report.frames) / double(report.sample_rate) * report.bpm / (60.0 * set.beats_per_bar);
    bool saw_kick = false, saw_snare = false;
    for (const auto& u : report.units) {
        std::printf("  %-18s onsets %4d (%.1f a bar) %s %s\n", u.name.c_str(), u.onsets, double(u.onsets) / bars,
                    u.reference ? "[ref]" : "", u.reason.c_str());
        if (!is_kit(u.name)) continue;
        CHECK(u.reason.find("too few clear notes") == std::string::npos);
        if (u.name == "BMB" || u.name == "BMB.dup1" || u.name == "CX") {
            CHECK(double(u.onsets) / bars >= kMinOnsetsPerBar);
            saw_kick = saw_kick || u.name != "CX";
            saw_snare = saw_snare || u.name == "CX";
        }
    }
    CHECK(saw_kick && saw_snare);
    // The live rule (owner, 2026-12-02): no unit is refused by the rhythm
    // test or a low-confidence cut; the confidence is the beat coverage.
    int moved = 0, refused_rhythm = 0;
    for (const auto& u : report.units) {
        refused_rhythm += u.reason.find("rhythm") != std::string::npos || u.reason.find("low confidence") != std::string::npos;
        if (!u.applied) continue;
        ++moved;
        std::printf("  moves %-16s cover %.0f %%, %zu piece(s):", u.name.c_str(), 100.0 * u.confidence, u.segments.size());
        for (const auto& g : u.segments) std::printf(" %+.1f", 1000.0 * double(g.offset) / double(report.sample_rate));
        std::printf(" ms\n");
    }
    CHECK(refused_rhythm == 0);
    CHECK(moved >= 7);
    for (const auto& u : report.units)
        if (u.name == "Baixo" || u.name == "BaixoM") CHECK(u.applied);
    std::printf("%s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
