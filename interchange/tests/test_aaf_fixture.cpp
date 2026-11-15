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
    // Volume envelopes are not expressible as a region gain: said, not dropped silently.
    CHECK(has_unmapped(d, "automation"));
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
    protools_import_copies_media(dir);
    return failures ? 1 : 0;
}
