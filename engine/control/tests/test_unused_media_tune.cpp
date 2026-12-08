// SPDX-License-Identifier: GPL-3.0-or-later
//
// Remove Unused Audio and the tune sidecar (ADR-0358 section 2 as amended by
// ADR-0360 section 6): the take a used copy was tuned from is used, through
// any chain of copies; the copy's ".tune.json" follows the copy; a sidecar
// that cannot be read refuses the scan, naming it. Losing a take is the one
// outcome this must never allow. Built from engine/pitch/pitch.cmake.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "sonora/media_folder_disk.h"
#include "sonora/tune_render.h"
#include "sonora/unused_media_scan.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using namespace sonora;

class Folder : public FolderLister, public SessionFileParser, public TakeProbe {
public:
    std::vector<std::string> media;
    bool media_files(std::vector<MediaFile>& out, ListFailure&) override {
        for (const std::string& p : media) out.push_back(MediaFile{p, 100, 0, true});
        return true;
    }
    bool session_files(std::vector<std::string>&, ListFailure&) override { return true; }
    bool media_paths(const std::string&, std::vector<std::string>&, std::string&) override {
        return true;
    }
    bool is_take(const std::string&) override { return true; }
};

class Links : public TuneLinkReader {
public:
    std::map<std::string, std::string> originals;  // sidecar -> original; absent: unreadable
    int asked = 0;
    bool original_of(const std::string& sidecar, std::string& original, std::string& why) override {
        ++asked;
        const auto it = originals.find(sidecar);
        if (it == originals.end()) {
            why = "broken";
            return false;
        }
        original = it->second;
        return true;
    }
};

bool listed(const UnusedScan& s, const std::string& path) {
    for (const api::UnusedMediaEntry& e : s.report.entries) {
        if (e.path == path) return true;
    }
    return false;
}

const std::string kTake = "Audio Files/Vox_01.wav";
const std::string kCopy = "Audio Files/Audio 1_pitch_01.wav";
const std::string kCopySide = "Audio Files/Audio 1_pitch_01.tune.json";

int test_used_copy_keeps_its_take() {
    Folder f;
    f.media = {kTake, kCopy, kCopySide, "Audio Files/orphan.wav"};
    Links links;
    links.originals[kCopySide] = kTake;
    // The document names only the copy: the undo history that held the take is gone.
    const UnusedScan s = scan_unused_media("/s", {kCopy}, f, f, f, &links);
    CHECK(s.report.refusal == api::UnusedMediaRefusal::None);
    CHECK(!listed(s, kTake));
    CHECK(!listed(s, kCopy) && !listed(s, kCopySide));
    CHECK(listed(s, "Audio Files/orphan.wav") && s.report.entries.size() == 1);
    return 0;
}

int test_chain_of_copies_keeps_the_take() {
    Folder f;
    const std::string b = "Audio Files/Audio 1_pitch_02.wav";
    const std::string b_side = "Audio Files/Audio 1_pitch_02.tune.json";
    // Listed before the copy it names, so one pass is not enough.
    f.media = {kCopy, kCopySide, b, b_side, kTake};
    Links links;
    links.originals[b_side] = kCopy;
    links.originals[kCopySide] = kTake;
    const UnusedScan s = scan_unused_media("/s", {b}, f, f, f, &links);
    CHECK(s.report.refusal == api::UnusedMediaRefusal::None);
    CHECK(s.report.entries.empty());
    return 0;
}

int test_unreadable_sidecar_refuses() {
    Folder f;
    f.media = {kTake, kCopy, kCopySide};
    Links links;
    const UnusedScan s = scan_unused_media("/s", {kCopy}, f, f, f, &links);
    CHECK(s.report.refusal == api::UnusedMediaRefusal::UnparsableSession);
    CHECK(s.report.refused_file == kCopySide && s.report.entries.empty());
    // Without a reader the original cannot be known either.
    const UnusedScan blind = scan_unused_media("/s", {kCopy}, f, f, f);
    CHECK(blind.report.refusal == api::UnusedMediaRefusal::UnparsableSession);
    CHECK(blind.report.refused_file == kCopySide);
    return 0;
}

int test_unused_copy_goes_with_its_sidecar() {
    Folder f;
    f.media = {kTake, kCopy, kCopySide};
    Links links;
    links.originals[kCopySide] = kTake;
    // The take is used again (the copy was undone): the copy and its list are unused.
    const UnusedScan s = scan_unused_media("/s", {kTake}, f, f, f, &links);
    CHECK(s.report.refusal == api::UnusedMediaRefusal::None);
    CHECK(links.asked == 0);
    CHECK(!listed(s, kTake) && listed(s, kCopy) && listed(s, kCopySide));
    for (const api::UnusedMediaEntry& e : s.report.entries) {
        if (e.path == kCopySide) CHECK(e.kind == api::UnusedMediaKind::Sidecar);
    }
    std::string audio;
    CHECK(media_sidecar_of(kCopySide, audio) && audio == kCopy);
    return 0;
}

int test_disk_reads_the_sidecar() {
    namespace fs = std::filesystem;
    const std::string dir = "test_unused_media_tune_disk";
    fs::remove_all(dir);
    fs::create_directories(dir + "/Audio Files");
    pitch::TuneSidecar sc;
    sc.original_path = kTake;
    sc.original_length = 1000;
    sc.notes = "n=0:100:0:100:50:100:0";
    std::string text, why;
    CHECK(pitch::write_tune_sidecar(sc, text, why));
    std::ofstream(dir + "/" + kCopySide) << text;
    std::ofstream(dir + "/Audio Files/bad.tune.json") << "{";
    DiskMediaFolder disk(dir);
    std::string original;
    CHECK(disk.original_of(kCopySide, original, why) && original == kTake);
    CHECK(!disk.original_of("Audio Files/bad.tune.json", original, why));
    CHECK(why.find("bad.tune.json") != std::string::npos);
    fs::remove_all(dir);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_used_copy_keeps_its_take();
    failed += test_chain_of_copies_keeps_the_take();
    failed += test_unreadable_sidecar_refuses();
    failed += test_unused_copy_goes_with_its_sidecar();
    failed += test_disk_reads_the_sidecar();
    if (failed == 0) std::printf("ok\n");
    return failed == 0 ? 0 : 1;
}
