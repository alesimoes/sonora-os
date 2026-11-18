// SPDX-License-Identifier: GPL-3.0-or-later
// Registered only with SONORA_WITH_LIBAAF. Real AAF files from libaaf's own
// test set (GPL-2.0-or-later, see tests/fixtures/aaf/README.txt): one written by
// Pro Tools, two by Media Composer. Reads them through libaaf and the mapper and
// checks fades, gain and the essence copy. Exit 77 is ctest's SKIP code: a
// missing fixture shows as skipped, never as a pass.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <variant>

#include "aaf_map.h"
#include "sonora/interchange/aaf_import.h"
#include "sonora/interchange/foreign_import.h"
#include "sonora/interchange/interchange.h"

using namespace sonora::interchange;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

const AafMob* composition(const AafDocument& d) {
    for (const AafMob& m : d.mobs) if (!m.is_source) return &m;
    return nullptr;
}

template <class T>
int count_of(const AafSlot& s) {
    int n = 0;
    for (const AafComponent& c : s.clips) n += std::holds_alternative<T>(c) ? 1 : 0;
    return n;
}

const AafSourceClip* nth_clip(const AafSlot& s, int n) {
    for (const AafComponent& c : s.clips)
        if (const auto* sc = std::get_if<AafSourceClip>(&c); sc && n-- == 0) return sc;
    return nullptr;
}

bool has_unmapped(const AafDocument& d, const std::string& what) {
    for (const std::string& u : d.unmapped) if (u.find(what) != std::string::npos) return true;
    return false;
}

bool read_fixture(AafReader& r, const fs::path& dir, const char* name, AafDocument& d) {
    std::string error;
    const bool ok = r.read((dir / name).string(), d, error);
    if (!ok) std::printf("%s: %s\n", name, error.c_str());
    return ok;
}

void fades_survive(AafReader& r, const fs::path& dir) {
    AafDocument d;
    CHECK(read_fixture(r, dir, "MC_Fades.aaf", d));
    const AafMob* c = composition(d);
    CHECK(c && c->slots.size() >= 2);
    if (!c || c->slots.size() < 2) return;
    const AafSlot& t1 = c->slots[0];
    CHECK(count_of<AafTransition>(t1) == 2);
    // aaftool lists 8008 samples; at 30000/1001 edit units that is 5 frames.
    const AafSourceClip* first = nth_clip(t1, 0);
    CHECK(first && first->fade_in && first->fade_in->length == 5);
    CHECK(first && first->fade_out && first->fade_out->length == 5);
    const AafSourceClip* solo = nth_clip(c->slots[1], 0);
    CHECK(solo && solo->fade_in && solo->fade_out);
}

void gain_survives(AafReader& r, const fs::path& dir) {
    AafDocument d;
    CHECK(read_fixture(r, dir, "MC_Audio_Levels.aaf", d));
    const AafMob* c = composition(d);
    CHECK(c && !c->slots.empty());
    if (!c || c->slots.empty()) return;
    const AafSourceClip* second = nth_clip(c->slots[0], 1);
    CHECK(second && second->gain_db && std::fabs(*second->gain_db - 3.0) < 0.1);
    // Real envelopes: clip 0 of the first track has a 3-point gain line, clip 1 a
    // constant +3 dB and a 4-point one; the third track is soloed.
    const AafSourceClip* first = nth_clip(c->slots[0], 0);
    CHECK(first && first->gain_envelope && first->gain_envelope->points.size() == 3);
    CHECK(second && second->gain_envelope && second->gain_envelope->points.size() == 4);
    CHECK(c->slots.size() >= 3 && c->slots[2].solo && !c->slots[0].solo);
    CHECK(!has_unmapped(d, "automation"));
}

void mix_maps_to_the_model(const fs::path& dir, AafReader& r) {
    AafImporter importer(&r);
    sonora::model::Snapshot snap;
    ConversionReport report;
    std::string error;
    CHECK(importer.read((dir / "MC_Audio_Levels.aaf").string(), snap, report, error));
    CHECK(snap.edit && snap.edit->tracks.size() >= 3);
    if (!snap.edit || snap.edit->tracks.size() < 3) return;
    const auto& reg = snap.edit->tracks[0]->playlists[0]->regions;
    CHECK(reg.size() == 2 && reg[0].gain_line.size() == 3 && reg[1].gain_line.size() == 4);
    CHECK(reg.size() == 2 && std::fabs(reg[1].gain_db - 3.0f) < 0.1f);
    CHECK(snap.mix.tracks[2].solo && !snap.mix.tracks[0].solo);
}

void stereo_maps_to_two_channels(const fs::path& dir, AafReader& r) {
    AafImporter importer(&r);
    sonora::model::Snapshot snap;
    ConversionReport report;
    std::string error;
    CHECK(importer.read((dir / "MC_Fades.aaf").string(), snap, report, error));
    CHECK(snap.edit && snap.edit->tracks.size() >= 3);
    if (!snap.edit || snap.edit->tracks.size() < 3) return;
    const auto& t = *snap.edit->tracks[2];
    CHECK(t.channels == 2 && snap.mix.tracks[2].input.size() == 2);
    const auto& regs = t.playlists[0]->regions;
    CHECK(!regs.empty() && regs[0].channels.size() == 2 &&
          regs[0].channels[0].source != regs[0].channels[1].source);
}

void missing_media_is_skipped(const fs::path& dir) {
    const fs::path out = fs::temp_directory_path() / "sonora_aaf_missing_out";
    std::error_code ec;
    fs::remove_all(out, ec);
    fs::create_directories(out / "in", ec);
    // The AAF alone: its WAV (../res) is not beside it.
    fs::copy_file(dir / "PT_WAV_External.aaf", out / "in" / "pt.aaf", ec);
    std::vector<std::string> missing;
    std::string error;
    CHECK(scan_foreign_missing_media((out / "in" / "pt.aaf").string(), missing, error));
    CHECK(missing.size() == 1 && missing[0] == "1000hz-18dbs16b44.1k.wav");
    ForeignImportResult result;
    CHECK(import_foreign((out / "in" / "pt.aaf").string(), (out / "s" / "pt.sonora").string(),
                         result));
    bool said = false;
    for (const std::string& d : result.report.dropped) said |= d.find("Missing audio") == 0;
    CHECK(said);
    fs::remove_all(out, ec);
}

void protools_import_copies_media(const fs::path& dir) {
    const fs::path out = fs::temp_directory_path() / "sonora_aaf_fixture_out";
    fs::remove_all(out);
    fs::create_directories(out);
    std::string so, se;
    const int rc = run_convert({"import", (dir / "PT_WAV_External.aaf").string(),
                                (out / "pt.sonora").string()}, so, se);
    if (rc != 0) std::printf("convert: %s %s\n", so.c_str(), se.c_str());
    CHECK(rc == 0);
    CHECK(fs::exists(out / "pt.sonora"));
    bool wav = false;
    std::error_code ec;
    for (const auto& e : fs::recursive_directory_iterator(out, ec))
        if (e.path().extension() == ".wav") wav = true;
    CHECK(wav);
    fs::remove_all(out, ec);
}

}  // namespace

int main() {
    const fs::path dir(SONORA_AAF_FIXTURE_DIR);
    if (!fs::exists(dir / "MC_Fades.aaf")) {
        std::printf("SKIP: fixtures under %s are missing\n", dir.string().c_str());
        return 77;
    }
    std::unique_ptr<AafReader> reader(make_libaaf_reader());
    CHECK(reader != nullptr);
    if (!reader) return 1;
    fades_survive(*reader, dir);
    gain_survives(*reader, dir);
    mix_maps_to_the_model(dir, *reader);
    stereo_maps_to_two_channels(dir, *reader);
    missing_media_is_skipped(dir);
    protools_import_copies_media(dir);
    return failures ? 1 : 0;
}
