// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0358 §2 over fakes: every rule that makes a file used keeps it out of
// the report, a session file that does not parse refuses the scan by name,
// and only plain files of Audio Files/ and Rendered/ are ever listed.
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "sonora/media_references.h"
#include "sonora/unused_media_scan.h"

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

using namespace sonora;

namespace {

struct FakeFolder : FolderLister, SessionFileParser, TakeProbe {
    std::vector<MediaFile> media;
    std::map<std::string, std::vector<std::string>> sessions;   // file -> paths it names
    std::string unparsable;
    bool list_fails = false;
    std::vector<std::string> takes;

    bool media_files(std::vector<MediaFile>& out, ListFailure& failed) override {
        if (list_fails) {
            failed.path = "Audio Files";
            failed.why = "no";
            return false;
        }
        out = media;
        return true;
    }
    bool session_files(std::vector<std::string>& out, ListFailure&) override {
        for (const auto& s : sessions) out.push_back(s.first);
        if (!unparsable.empty()) out.push_back(unparsable);
        return true;
    }
    bool media_paths(const std::string& path, std::vector<std::string>& out,
                     std::string& why) override {
        if (path == unparsable) {
            why = "line 1: not JSON";
            return false;
        }
        const auto it = sessions.find(path);
        if (it != sessions.end()) out.insert(out.end(), it->second.begin(), it->second.end());
        return true;
    }
    bool is_take(const std::string& path) override {
        for (const std::string& t : takes) {
            if (t == path) return true;
        }
        return false;
    }

    void add(const std::string& path, uint64_t bytes = 10, bool plain = true) {
        MediaFile f;
        f.path = path;
        f.bytes = bytes;
        f.modified_ns = 5'000'000;
        f.plain = plain;
        media.push_back(f);
    }
};

std::vector<std::string> listed(const UnusedScan& s) {
    std::vector<std::string> out;
    for (const auto& e : s.report.entries) out.push_back(e.path);
    return out;
}

UnusedScan run(FakeFolder& f, const std::vector<std::string>& named) {
    return scan_unused_media("/s/Song", named, f, f, f);
}

void test_keys() {
    CHECK(media_key("Audio Files/Take.WAV") == "audio files/take.wav");
    CHECK(media_key("./Audio Files//x/../Take.wav") == "audio files/take.wav");
    CHECK(media_key("Audio Files\\Take.wav") == "audio files/take.wav");
}

// Rules 1-3 and 6 arrive as named paths (the pool, left takes, the orphan
// offer); rule 4 from every session file; a different case is the same file.
void test_every_reader_keeps_its_file() {
    FakeFolder f;
    for (const char* p : {"Audio Files/pool.wav", "Audio Files/left.wav", "Audio Files/orphan.wav",
                          "Audio Files/autosave.wav", "Audio Files/other.wav", "Audio Files/Case.wav",
                          "Audio Files/abs.wav", "Audio Files/unused.wav"}) {
        f.add(p);
    }
    f.sessions["Session File Backups/Song.autosave.sonora"] = {"Audio Files/autosave.wav"};
    f.sessions["Other Mix.sonora"] = {"Audio Files/other.wav"};
    f.takes = {"Audio Files/unused.wav"};
    const UnusedScan s = run(f, {"Audio Files/pool.wav", "Audio Files/left.wav",
                                 "Audio Files/orphan.wav", "audio files/case.WAV",
                                 "/s/Song/Audio Files/abs.wav"});
    CHECK(s.report.refusal == api::UnusedMediaRefusal::None);
    CHECK(listed(s) == std::vector<std::string>{"Audio Files/unused.wav"});
    CHECK(s.report.entries.size() == 1 && s.report.entries[0].kind == api::UnusedMediaKind::Take);
    CHECK(s.report.total_bytes == 10);
    CHECK(s.files.size() == 1 && s.files[0].path == "Audio Files/unused.wav");
}

// Rule 4: a session file that does not parse refuses everything, by name.
void test_unparsable_session_refuses() {
    FakeFolder f;
    f.add("Audio Files/a.wav");
    f.unparsable = "Session File Backups/Song.autosave.sonora";
    const UnusedScan s = run(f, {});
    CHECK(s.report.refusal == api::UnusedMediaRefusal::UnparsableSession);
    CHECK(s.report.refused_file == "Session File Backups/Song.autosave.sonora");
    CHECK(s.report.entries.empty());
    FakeFolder g;
    g.add("Audio Files/a.wav");
    g.list_fails = true;
    CHECK(run(g, {}).report.refusal == api::UnusedMediaRefusal::UnparsableSession);
}

// Rule 5: a sidecar follows its audio file; one whose file is gone or
// unused is listed as a sidecar.
void test_sidecars_follow_their_audio() {
    FakeFolder f;
    f.add("Audio Files/kept.wav");
    f.add("Audio Files/kept.wav.wraps");
    f.add("Audio Files/gone.wav.wraps");
    f.add("Audio Files/unused.wav");
    f.add("Audio Files/unused.wav.wraps");
    f.add("Audio Files/named.wav.peaks");   // its audio is named but missing
    const UnusedScan s = run(f, {"Audio Files/kept.wav", "Audio Files/named.wav"});
    CHECK(listed(s) == (std::vector<std::string>{"Audio Files/gone.wav.wraps", "Audio Files/unused.wav",
                                                 "Audio Files/unused.wav.wraps"}));
    CHECK(s.report.entries[0].kind == api::UnusedMediaKind::Sidecar);
    CHECK(s.report.entries[1].kind == api::UnusedMediaKind::Import);
    CHECK(s.report.entries[2].kind == api::UnusedMediaKind::Sidecar);
}

// Rule 8 and when in doubt: a symlink, a file being written, a file outside
// the media folders are never candidates; Rendered/ files are renders.
void test_never_candidates() {
    FakeFolder f;
    f.add("Audio Files/link.wav", 10, false);
    f.add("Audio Files/copy.wav.part");
    f.add("Audio Files/state.tmp");
    f.add("Bounced Files/mix.wav");
    f.add("Rendered/freeze.wav");
    const UnusedScan s = run(f, {});
    CHECK(listed(s) == std::vector<std::string>{"Rendered/freeze.wav"});
    CHECK(s.report.entries.size() == 1 && s.report.entries[0].kind == api::UnusedMediaKind::Render);
}

// A name that cannot go on the wire is counted, never listed; past the cap
// the rest is counted in `more`.
void test_overflow_is_counted() {
    FakeFolder f;
    f.add("Audio Files/bad\x01name.wav");
    for (std::size_t i = 0; i < api::kMaxUnusedEntries + 3; ++i) {
        f.add("Audio Files/t" + std::to_string(100000 + i) + ".wav", 1);
    }
    const UnusedScan s = run(f, {});
    CHECK(s.report.unlisted == 1);
    CHECK(s.report.entries.size() == api::kMaxUnusedEntries);
    CHECK(s.report.more == 3);
    CHECK(s.report.total_bytes == api::kMaxUnusedEntries);
}

}  // namespace

int main() {
    test_keys();
    test_every_reader_keeps_its_file();
    test_unparsable_session_refuses();
    test_sidecars_follow_their_audio();
    test_never_candidates();
    test_overflow_is_counted();
    if (failures == 0) std::printf("media_references: ok\n");
    return failures == 0 ? 0 : 1;
}
