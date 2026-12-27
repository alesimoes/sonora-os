// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Match target file (plan tonaltrim.match_mode): any number of points up
// to 16384, an optional per-point weight, resampled onto the match grid in
// log frequency; and its hand-over to the audio thread. The adaptive reader
// is unchanged: it still refuses the weight key and more than 128 points.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "check.h"
#include "sonora/tonaltrim/match_geometry.h"
#include "sonora/tonaltrim/match_target.h"
#include "sonora/tonaltrim/match_target_slot.h"
#include "sonora/tonaltrim/target.h"
#include "sonora/tonaltrim/target_slot.h"

using namespace sonora::tonaltrim;
namespace fs = std::filesystem;

namespace {

std::string number(double v) {
    char b[48];
    std::snprintf(b, sizeof b, "%.9g", v);
    return b;
}

// points log-spaced from lo to hi; db is a straight line in log f (3 dB per
// octave about 1 kHz); weight (when w >= 0) constant.
std::string file_text(std::size_t points, double lo, double hi, double w, const char* extra = "") {
    std::string hz = "[", db = "[", wt = "[";
    for (std::size_t i = 0; i < points; ++i) {
        const double f = lo * std::pow(hi / lo, static_cast<double>(i) / (points - 1));
        const char* sep = i ? "," : "";
        hz += sep + number(f);
        db += sep + number(3.0 * std::log2(f / 1000.0));
        wt += sep + number(w);
    }
    std::string s = "{\"bands_hz\":" + hz + "],\"db\":" + db + "]";
    if (w >= 0.0) s += ",\"weight\":" + wt + "]";
    return s + extra + "}";
}

int parsing() {
    std::vector<double> grid;
    CHECK(build_match_grid(kGuitarMatchGrid, grid));
    CHECK(grid.size() >= 590 && grid.size() <= 610);
    CHECK(std::fabs(grid.front() - 80.0) < 1e-9 && std::fabs(grid.back() - 6000.0) < 1e-6);

    MatchTarget t;
    std::string err;
    CHECK(parse_match_target_json(file_text(700, 40.0, 12000.0, 0.5), grid, t, err));
    CHECK(t.db.size() == grid.size() && t.weight.size() == grid.size());
    for (std::size_t i = 0; i < grid.size(); ++i) {
        CHECK(std::fabs(t.db[i] - 3.0 * std::log2(grid[i] / 1000.0)) < 0.01);  // exact on a straight line in log f
        CHECK(std::fabs(t.weight[i] - 0.5) < 1e-6);
    }
    // Reaching both edges, the file covers the whole grid and says nothing.
    CHECK(t.cover_first == 0 && t.cover_last == grid.size() - 1 && t.cover_low_hz == 0.0 && t.cover_high_hz == 0.0);
    // Missing weight is 1; a file narrower than the grid holds its end values,
    // with no weight beyond them, and says what it covers.
    CHECK(parse_match_target_json(file_text(40, 200.0, 3000.0, -1.0), grid, t, err));
    CHECK(t.weight.front() == 0.0 && t.weight.back() == 0.0);
    CHECK(t.weight[grid.size() / 2] == 1.0);  // 690 Hz
    CHECK(std::fabs(t.cover_low_hz - 200.0) < 1e-6 && std::fabs(t.cover_high_hz - 3000.0) < 1e-3);
    CHECK(grid[t.cover_first] >= 199.9 && grid[t.cover_first - 1] < 200.0);
    CHECK(grid[t.cover_last] <= 3000.1 && grid[t.cover_last + 1] > 3000.0);
    CHECK(std::fabs(t.db.front() - 3.0 * std::log2(0.2)) < 1e-6);
    CHECK(std::fabs(t.db.back() - 3.0 * std::log2(3.0)) < 1e-6);
    // Under an octave in common with the band: taken, and matched nowhere.
    CHECK(parse_match_target_json(file_text(40, 5000.0, 12000.0, 1.0), grid, t, err));
    for (const double w : t.weight) CHECK(w == 0.0);
    CHECK(t.cover_low_hz > 0.0 && t.cover_low_hz == t.cover_high_hz);
    CHECK(parse_match_target_json(file_text(40, 9000.0, 16000.0, 1.0), grid, t, err));
    CHECK(t.weight.back() == 0.0 && t.cover_low_hz == t.cover_high_hz && t.cover_low_hz <= 6000.0 + 1e-6);
    // An edge missed by less than a twelfth of an octave is reached.
    CHECK(parse_match_target_json(file_text(40, 82.0, 5800.0, -1.0), grid, t, err));
    CHECK(t.weight.front() == 1.0 && t.weight.back() == 1.0 && t.cover_high_hz == 0.0);
    // A mix-sized file.
    CHECK(parse_match_target_json(file_text(5200, 20.0, 20000.0, 1.0), grid, t, err));

    for (const std::string& bad : {
             std::string("this is not json"),
             file_text(700, 40.0, 12000.0, 0.5, ",\"x\":1"),   // unknown key
             file_text(4, 100.0, 1000.0, 1.0),                  // too few points
             file_text(100, 100.0, 1000.0, 1.5),                // weight over 1
             file_text(100, 100.0, 1000.0, -1.0, ",\"weight\":[1]"),  // weight of another length
             std::string("{\"bands_hz\":[1,2,3,4,5,6,7,8],\"db\":[0,0,0,0,0,0,0]}"),
             std::string("{\"bands_hz\":[8,7,6,5,4,3,2,1],\"db\":[0,0,0,0,0,0,0,0]}"),
         }) {
        err.clear();
        CHECK(!parse_match_target_json(bad, grid, t, err));
        CHECK(!err.empty());
    }
    // The adaptive reader takes this format too, by weights or by more than
    // 128 points (values: native_tonaltrim_target), and its own as before.
    TargetShape s;
    CHECK(parse_target_json(file_text(40, 100.0, 8000.0, 0.5), s, err));
    CHECK(parse_target_json(file_text(200, 100.0, 8000.0, -1.0), s, err));
    CHECK(parse_target_json(file_text(40, 100.0, 8000.0, -1.0), s, err));
    return 0;
}

int slot(const fs::path& dir) {
    std::vector<double> grid;
    CHECK(build_match_grid(kGuitarMatchGrid, grid));
    MatchTargetSlot slot;
    slot.set_grid(grid);
    const auto write = [&](const char* name, const std::string& text) {
        const fs::path p = dir / name;
        std::ofstream(p, std::ios::binary) << text;
        return p.string();
    };
    std::vector<double> db(grid.size()), w(grid.size());
    bool present = true;
    CHECK(slot.generation() == 0);
    CHECK(slot.read(db.data(), w.data(), static_cast<std::uint32_t>(grid.size()), present) && !present);

    std::string err;
    const std::string good = write("good.json", file_text(300, 60.0, 9000.0, 0.25));
    CHECK(slot.load(good, err));
    const std::uint32_t gen = slot.generation();
    CHECK(gen != 0 && slot.path() == good);
    CHECK(slot.read(db.data(), w.data(), static_cast<std::uint32_t>(grid.size()), present) && present);
    CHECK(std::fabs(db[100] - 3.0 * std::log2(grid[100] / 1000.0)) < 0.01 && std::fabs(w[100] - 0.25) < 1e-6);

    // A bad file changes nothing: not the values, the path or the generation.
    CHECK(!slot.load(write("bad.json", "{"), err) && !err.empty());
    CHECK(!slot.load((dir / "missing.json").string(), err));
    CHECK(slot.generation() == gen && slot.path() == good);

    // A reference spectrum report (bands_hz and reference_db among other keys,
    // a silent band as null) is a target too. It used to be refused, by both
    // readers: the owner's reference profile would not open.
    std::string ref = "{\"pass\":\"tone\",\"bands_hz\":[", lev = "],\"reference_db\":[";
    for (int i = 0; i < 31; ++i) {
        const double f = 20.0 * std::pow(2.0, i / 3.0);
        ref += (i ? "," : "") + std::to_string(f);
        lev += (i ? "," : "") + (i == 0 ? std::string("null") : std::to_string(3.0 * std::log2(f / 1000.0)));
    }
    const std::string report = write("reference.json", ref + lev + "]}");
    CHECK(slot.load(report, err));
    CHECK(slot.generation() != gen && slot.path() == report);
    CHECK(slot.read(db.data(), w.data(), static_cast<std::uint32_t>(grid.size()), present) && present);
    CHECK(std::fabs(db[100] - 3.0 * std::log2(grid[100] / 1000.0)) < 0.05 && std::fabs(w[100] - 1.0) < 1e-6);
    TargetSlot adaptive;
    CHECK(adaptive.load(report, err));
    CHECK(!adaptive.load(write("recording.wav", "RIFF....WAVEfmt "), err) && !err.empty());
    CHECK(adaptive.path() == report);
    // A change of grid (match_band) resamples the loaded file onto it.
    std::vector<double> mix;
    CHECK(build_match_grid(kMixMatchGrid, mix));
    slot.set_grid(mix);
    std::vector<double> mdb(mix.size()), mw(mix.size());
    CHECK(slot.read(mdb.data(), mw.data(), static_cast<std::uint32_t>(mix.size()), present) && present);
    CHECK(std::fabs(mdb[3000] - 3.0 * std::log2(mix[3000] / 1000.0)) < 0.01 && std::fabs(mw[3000] - 0.25) < 1e-6);
    slot.set_grid(grid);

    CHECK(slot.load("", err));
    CHECK(slot.generation() != gen && slot.path().empty());
    CHECK(slot.read(db.data(), w.data(), static_cast<std::uint32_t>(grid.size()), present) && !present);
    return 0;
}

}  // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / ("sonora_tonaltrim_match_target_" + std::to_string(std::rand()) + "_" +
                                                       std::to_string(reinterpret_cast<std::uintptr_t>(&dir)));
    fs::create_directories(dir);
    int r = parsing();
    r = r != 0 ? r : slot(dir);
    std::error_code ec;
    fs::remove_all(dir, ec);
    if (r == 0) std::printf("test_native_tonaltrim_match_target: pass\n");
    return r;
}
