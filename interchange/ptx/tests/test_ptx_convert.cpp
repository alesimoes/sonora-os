// SPDX-License-Identifier: GPL-3.0-or-later
// .ptx wiring: importer through the mapper, media copy, the convert glue with
// an injected reader.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

#include "convert_ptx.h"
#include "fake_ptx_reader.h"
#include "ptx_media.h"
#include "sonora/interchange/ptx_import.h"

using namespace sonora::interchange;
namespace fs = std::filesystem;

static int fails = 0;
#define CHECK(c)                                             \
    do {                                                     \
        if (!(c)) {                                          \
            std::printf("FAIL line %d: %s\n", __LINE__, #c); \
            ++fails;                                         \
        }                                                    \
    } while (0)

namespace {

void write_wav(const fs::path& p, int frames) {
    std::vector<unsigned char> b;
    auto le32 = [&](unsigned v) { for (int i = 0; i < 4; ++i) b.push_back((unsigned char)(v >> (8 * i))); };
    auto le16 = [&](unsigned v) { b.push_back((unsigned char)v); b.push_back((unsigned char)(v >> 8)); };
    auto tag = [&](const char* s) { for (int i = 0; i < 4; ++i) b.push_back((unsigned char)s[i]); };
    const unsigned data = unsigned(frames) * 2;
    tag("RIFF"); le32(36 + data); tag("WAVE"); tag("fmt ");
    le32(16); le16(1); le16(1); le32(48000); le32(96000); le16(2); le16(16);
    tag("data"); le32(data);
    b.resize(b.size() + data, 0);
    std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), (std::streamsize)b.size());
}

PtxDocument doc_with(const std::string& wav_path) {
    PtxDocument d;
    d.sample_rate = 48000;
    d.sources.push_back({"kick", wav_path, 4800});
    PtxTrack t;
    t.name = "Kick";
    PtxRegion r;
    r.length_samples = 1000;
    t.regions.push_back(r);
    d.tracks.push_back(t);
    d.unsupported.push_back("plug-in: EQ on Kick");
    return d;
}

bool has(const std::vector<std::string>& v, const std::string& s) {
    for (const auto& x : v) if (x == s) return true;
    return false;
}

}  // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / "sonora_ptx_convert";
    fs::remove_all(root);
    fs::create_directories(root / "in");
    write_wav(root / "in" / "kick.wav", 4800);

    {  // importer: decode, map, unsupported features reach report.dropped
        FakePtxReader r;
        r.doc = doc_with("kick.wav");
        PtxImporter imp(&r);
        sonora::model::Snapshot s;
        ConversionReport rep;
        std::string err;
        CHECK(imp.read("a.ptx", s, rep, err));
        CHECK(s.edit->tracks.size() == 1);
        CHECK(s.sources->sources.size() == 1);
        CHECK(has(rep.dropped, "plug-in: EQ on Kick"));
    }
    {  // media copy on a real WAV, and the missing-file error naming it
        PtxDocument d = doc_with("kick.wav");
        std::string err;
        ConversionReport crep;
        CHECK(copy_ptx_media(d, (root / "in").string(), (root / "out" / "Audio Files").string(), crep, err));
        CHECK(crep.dropped.empty());
        CHECK(fs::is_regular_file(root / "out" / "Audio Files" / "kick.wav"));
        PtxDocument m = doc_with("nope.wav");
        CHECK(copy_ptx_media(m, (root / "in").string(), (root / "out2").string(), crep, err));
        CHECK(m.sources.empty() && m.tracks.size() == 1 && m.tracks[0].regions.empty());
        CHECK(crep.dropped.size() == 1 && crep.dropped[0] == "Missing audio: nope.wav (1 clip skipped)");
    }
    {  // a stereo clip keeps both sources through the renumbering; one missing side drops the clip
        PtxDocument d = doc_with("gone.wav");  // source 0 missing
        d.sources.push_back({"kick", "kick.wav", 4800});
        d.sources.push_back({"kick2", "kick.wav", 4800});
        d.tracks[0].channels = 2;
        d.tracks[0].regions[0].source_index = 1;
        d.tracks[0].regions[0].right_source_index = 2;
        PtxRegion half = d.tracks[0].regions[0];
        half.right_source_index = 0;
        d.tracks[0].regions.push_back(half);
        std::string err;
        ConversionReport crep;
        CHECK(copy_ptx_media(d, (root / "in").string(), (root / "out3").string(), crep, err));
        CHECK(d.tracks[0].regions.size() == 1);
        CHECK(d.tracks[0].regions[0].source_index == 0 && d.tracks[0].regions[0].right_source_index == 1);
    }
    {  // one present and one missing source: the present clip imports, the report names the other
        PtxDocument d = doc_with("gone.wav");
        d.sources.push_back({"snare", "kick.wav", 4800});
        PtxRegion r;
        r.source_index = 1;
        r.start_samples = 2000;
        r.length_samples = 500;
        d.tracks[0].regions.push_back(r);
        d.tracks[0].regions.push_back(d.tracks[0].regions[0]);  // second clip of the missing file
        FakePtxReader fr;
        fr.doc = d;
        const fs::path dest = root / "partial" / "s.sonora";
        fs::create_directories(dest.parent_path());
        sonora::model::Snapshot s;
        ConversionReport rep;
        std::string err;
        CHECK(ptx_import_with(&fr, (root / "in" / "a.ptx").string(), dest.string(), s, rep, err));
        CHECK(s.edit->tracks.size() == 1);
        CHECK(s.sources->sources.size() == 1);
        CHECK(has(rep.dropped, "Missing audio: gone.wav (2 clips skipped)"));
        CHECK(fs::is_regular_file(root / "partial" / "Audio Files" / "kick.wav"));
    }
    {  // the scan names what is missing; a file filed in a subfolder is found by name
        fs::create_directories(root / "in" / "deep" / "er");
        fs::copy_file(root / "in" / "kick.wav", root / "in" / "deep" / "er" / "tom.wav");
        FakePtxReader fr;
        fr.doc = doc_with("gone.wav");
        fr.doc.sources.push_back({"tom", "C:/Old/tom.wav", 4800});
        fr.doc.sources.push_back({"kick", "kick.wav", 4800});
        std::vector<std::string> missing;
        std::string err;
        CHECK(ptx_missing_media_with(&fr, (root / "in" / "a.ptx").string(), missing, err));
        CHECK(missing.size() == 1 && missing[0] == "gone.wav");
        CHECK(!ptx_missing_media_with(nullptr, "a.ptx", missing, err));
    }
    {  // glue: fake reader to a session with a copied Audio Files/ entry
        FakePtxReader r;
        r.doc = doc_with("kick.wav");
        const fs::path dest = root / "sess" / "s.sonora";
        fs::create_directories(dest.parent_path());
        // the .ptx sits beside the audio
        sonora::model::Snapshot s;
        ConversionReport rep;
        std::string err;
        CHECK(ptx_import_with(&r, (root / "in" / "a.ptx").string(), dest.string(), s, rep, err));
        CHECK(s.edit->tracks.size() == 1);
        CHECK(fs::is_regular_file(root / "sess" / "Audio Files" / "kick.wav"));
        CHECK(fs::exists(dest));
    }
    {  // null reader fails loudly
        sonora::model::Snapshot s;
        ConversionReport rep;
        std::string err;
        CHECK(!ptx_import_with(nullptr, "a.ptx", (root / "x.sonora").string(), s, rep, err));
        CHECK(err.find("no .ptx reader") != std::string::npos);
    }
    {  // reader failure is an error
        FakePtxReader r;
        r.succeed = false;
        sonora::model::Snapshot s;
        ConversionReport rep;
        std::string err;
        CHECK(!ptx_import_with(&r, "a.ptx", (root / "y.sonora").string(), s, rep, err));
        CHECK(err == "fake failure");
        r.succeed = true;
        r.doc = doc_with("gone.wav");  // every file missing still imports, with the report
        CHECK(ptx_import_with(&r, (root / "in" / "a.ptx").string(), (root / "y.sonora").string(), s,
                              rep, err));
        CHECK(has(rep.dropped, "Missing audio: gone.wav (1 clip skipped)"));
        CHECK(s.edit->tracks.size() == 1);
    }
    fs::remove_all(root);
    return fails ? 1 : 0;
}
