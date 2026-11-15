// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bounce Mix to a compressed file (ADR-0182, amended 2026-11-14): file=opus
// and file=ogg write an Ogg stream from the float render, under its own
// extension, with no render left behind; a codec this build lacks is refused
// before anything is written, naming it, and is never replaced by a WAV.
// Which half runs depends on whether libopus and libvorbis were found when
// this was built; the half that cannot run says so.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "sonora/bounce.h"
#include "sonora/bounce_lossy.h"
#include "sonora/closed_take.h"
#include "sonora/model/operations.h"
#include "sonora/session.h"
#include "sonora/wav_writer.h"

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
namespace fs = std::filesystem;

constexpr uint32_t kRate = 48000;
constexpr int64_t kLength = 48000;

struct Rig {
    std::string dir;
    std::unique_ptr<Session> session;
    std::unique_ptr<model::Document> doc;
};

// One mono track playing a 1 kHz sine from frame 0 for kLength frames.
bool make_rig(Rig& r, const std::string& dir) {
    fs::remove_all(dir);
    r.dir = dir;
    SessionConfig cfg;
    cfg.dir = dir;
    cfg.track_count = 1;
    cfg.ring_seconds = 0.1;
    cfg.sample_rate = kRate;
    r.session = std::make_unique<Session>(cfg);
    if (!r.session->create_dirs()) return false;
    r.doc = std::make_unique<model::Document>(engine_document(*r.session));
    WavWriter w;
    if (!w.open(dir + "/Audio Files/s.wav", kRate, 1, WavWriter::Format::Float32, 0)) return false;
    std::vector<float> data(static_cast<std::size_t>(kLength));
    for (int64_t i = 0; i < kLength; ++i) {
        data[static_cast<std::size_t>(i)] =
            0.1f * std::sin(2.0f * 3.14159265f * static_cast<float>(i % 48) / 48.0f);
    }
    if (!w.write(data.data(), data.size()) || !w.close()) return false;

    const model::TrackEdit& t = *r.doc->current().edit->tracks[0];
    std::string err;
    model::ReplicationUpdate u;
    model::AddSource add;
    add.source.id = r.doc->current().next_id;
    add.source.path = "Audio Files/s.wav";
    add.source.channels = 1;
    add.source.length = kLength;
    add.source.format = model::AudioFormat::Float32;
    if (!r.doc->apply(add, u, err)) return false;
    model::PlaceRegion p;
    p.playlist = t.active_playlist;
    p.region.id = r.doc->current().next_id;
    p.region.name = "r";
    p.region.position = 0;
    p.region.length = kLength;
    p.region.channels.push_back({add.source.id, 0});
    p.split_right_id = p.region.id + 100;
    return r.doc->apply(p, u, err);
}

bool starts_with(const std::string& path, const char* magic) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) return false;
    char head[4] = {};
    const std::size_t n = std::fread(head, 1, 4, f);
    std::fclose(f);
    return n == 4 && std::memcmp(head, magic, 4) == 0;
}

int files_in(const std::string& dir) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return 0;
    int n = 0;
    for (const auto& e : fs::directory_iterator(dir)) {
        (void)e;
        ++n;
    }
    return n;
}

int a_lossy_bounce_is_an_ogg_stream_or_a_named_refusal(api::BounceFile file, const char* ext,
                                                       const char* codec) {
    Rig r;
    CHECK(make_rig(r, std::string("bounce_lossy_") + api::bounce_file_word(file)));
    BounceHooks hooks;
    BounceResult res;
    std::string err;
    api::BounceOptions o;
    o.file = file;
    o.name = "Web";
    // What the window sends: depth and dither are those of the float render.
    o.format = api::BounceFormat::Int24;
    o.bitrate_kbps = 96;
    const std::string bounced = r.dir + "/" + kBouncedDir;

    if (!bounce_file_available(file)) {
        std::printf("bounce lossy: %s is not in this build; checking its refusal only\n", codec);
        CHECK(!bounce_check(r.doc->current(), o, err));
        CHECK(err.find(codec) != std::string::npos);
        CHECK(err.find("not available in this build") != std::string::npos);
        err.clear();
        CHECK(!bounce_offline(r.doc->current(), r.dir, o, hooks, res, err));
        CHECK(err.find(codec) != std::string::npos);
        CHECK(files_in(bounced) == 0);   // no WAV in its place, no render
        return 0;
    }

    CHECK(bounce_check(r.doc->current(), o, err));
    if (!bounce_offline(r.doc->current(), r.dir, o, hooks, res, err)) {
        std::fprintf(stderr, "FAIL %s bounce: %s\n", codec, err.c_str());
        return 1;
    }
    CHECK(res.relative_path == std::string(kBouncedDir) + "/Web_01" + ext);
    CHECK(starts_with(r.dir + "/" + res.relative_path, "OggS"));
    // Both keep 48 kHz here: Opus always, Vorbis because the session is.
    CHECK(res.frames == static_cast<uint64_t>(kLength));
    // Compressed: well under the 24-bit stereo PCM of the same second.
    CHECK(fs::file_size(r.dir + "/" + res.relative_path) < static_cast<uintmax_t>(kLength) * 6 / 4);
    CHECK(files_in(bounced) == 1);   // the render is gone
    std::printf("bounce lossy: %s ok\n", codec);
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= a_lossy_bounce_is_an_ogg_stream_or_a_named_refusal(api::BounceFile::Opus, ".opus", "Opus");
    rc |= a_lossy_bounce_is_an_ogg_stream_or_a_named_refusal(api::BounceFile::Ogg, ".ogg",
                                                             "Ogg Vorbis");
    if (rc == 0) std::printf("bounce lossy: ok\n");
    return rc;
}
