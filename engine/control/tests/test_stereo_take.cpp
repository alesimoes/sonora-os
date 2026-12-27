// SPDX-License-Identifier: GPL-3.0-or-later
//
// A stereo track's take from the document to the timeline (ADR-0391): the
// controller gives the engine track the document's input pair, and the closed
// take, or the one recovered after a crash, is one clip whose two channels are
// the file's two. The regression: the file had one channel, and the take was
// refused with "1 channels for a 2-channel track" and placed nowhere
// (2026-12-27 mixer and recording review, item 1).
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "sonora/closed_take.h"
#include "sonora/model/history.h"
#include "sonora/model/operations.h"
#include "sonora/model/replication.h"
#include "sonora/orphan_offer.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"
#include "sonora/wav_reader.h"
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

namespace fs = std::filesystem;
using namespace sonora;

constexpr uint32_t kBlock = 64;
constexpr model::Id kKeys = 100, kVox = 102;

bool add(model::History& h, model::Id id, const std::string& name,
         const std::vector<uint16_t>& inputs) {
    model::AddTrack op;
    op.track = id;
    op.playlist = id + 1;
    op.name = name;
    op.playlist_name = name + ".01";
    op.channels = static_cast<uint16_t>(inputs.size());
    op.mix.input = inputs;
    std::string error;
    if (h.apply(op, error)) return true;
    std::fprintf(stderr, "  %s: %s\n", name.c_str(), error.c_str());
    return false;
}

// "Keys" on inputs 3 and 4, "Vox" on input 1.
struct Rig {
    fs::path dir;
    std::unique_ptr<Session> session;
    std::unique_ptr<model::Document> doc;

    explicit Rig(const std::string& name) {
        dir = fs::temp_directory_path() / ("sonora_test_stereo_take_" + name);
        fs::remove_all(dir);
        SessionConfig cfg;
        cfg.dir = dir.string();
        cfg.track_count = 2;
        cfg.ring_seconds = 0.5;
        cfg.format = WavWriter::Format::Float32;
        session = std::make_unique<Session>(cfg);
        session->create_dirs();
        model::History h(model::new_session(model::SessionSettings{}));
        if (!add(h, kKeys, "Keys", {2, 3}) || !add(h, kVox, "Vox", {0})) return;
        doc = std::make_unique<model::Document>(h.current());
    }
    ~Rig() {
        session.reset();
        std::error_code ec;
        fs::remove_all(dir, ec);
    }

    // Input k is the constant (k + 1) / 8.
    void block() {
        std::vector<std::vector<float>> in;
        std::vector<const float*> ins;
        for (int k = 0; k < 4; ++k) in.emplace_back(kBlock, static_cast<float>(k + 1) / 8.0f);
        for (const auto& c : in) ins.push_back(c.data());
        backend::AudioBlock b{};
        b.inputs = ins.data();
        b.input_count = 4;
        b.nframes = kBlock;
        session->process(b);
    }

    const model::Region* only_region(std::size_t track) const {
        const model::TrackEdit& t = *doc->current().edit->tracks[track];
        for (const auto& p : t.playlists) {
            if (p->id == t.active_playlist && p->regions.size() == 1) return &p->regions[0];
        }
        return nullptr;
    }
};

bool is_the_files_pair(const model::Region& r) {
    return r.channels.size() == 2 && r.channels[0].source == r.channels[1].source &&
           r.channels[0].channel == 0 && r.channels[1].channel == 1;
}

int test_a_stereo_take_lands_on_the_timeline() {
    Rig rig("lands");
    CHECK(rig.doc != nullptr);
    Session& s = *rig.session;
    PlaybackController ctl(s);
    ctl.apply_mix(rig.doc->current());
    CHECK(s.tracks()[0]->input() == 2 && s.tracks()[0]->input_right() == 3);
    CHECK(s.tracks()[0]->capture_width() == 2 && s.tracks()[1]->capture_width() == 1);

    for (auto& t : s.tracks()) t->set_rec_armed(true);
    s.disk().start();
    std::string error;
    CHECK(s.start_recording(1, &error));
    for (int b = 0; b < 20; ++b) rig.block();
    CHECK(s.stop(&error));
    const std::vector<Session::ClosedTake> closed = s.closed_takes();
    CHECK(closed.size() == 1);
    const TakeAdded r = add_closed_take(*rig.doc, s, closed[0]);
    for (const std::string& n : r.track_notices) std::fprintf(stderr, "  %s\n", n.c_str());
    CHECK(r.track_notices.empty() && r.refused.empty());
    CHECK(rig.doc->history().undo_depth() == 1);

    const model::Region* keys = rig.only_region(0);
    CHECK(keys != nullptr && is_the_files_pair(*keys));
    CHECK(keys->position == 0 && keys->length == 20 * kBlock);
    const model::Region* vox = rig.only_region(1);
    CHECK(vox != nullptr && vox->channels.size() == 1);

    const model::Source* src = rig.doc->current().sources->find(keys->channels[0].source);
    CHECK(src != nullptr && src->channels == 2 && src->length == 20 * kBlock);
    WavReader w;
    CHECK(w.open((rig.dir / src->path).string(), error));
    float frame[2] = {};
    CHECK(w.channels() == 2 && w.read(0, 1, frame) == 1);
    CHECK(frame[0] == 3.0f / 8.0f && frame[1] == 4.0f / 8.0f);
    return 0;
}

int test_a_recovered_stereo_take_lands_too() {
    Rig rig("recovered");
    CHECK(rig.doc != nullptr);
    WavWriter w;
    w.set_description(take_description(1, kKeys, "Untitled", nullptr, nullptr,
                                       rig.doc->current().settings.session_id));
    CHECK(w.open((rig.dir / "Audio Files" / "Keys_01.wav").string(), 48000, 2,
                 WavWriter::Format::Int24, 9600));
    const std::vector<float> audio(2 * 4800, 0.25f);
    CHECK(w.write(audio.data(), 4800) && w.close());
    const OrphanOffer offer = find_orphan_takes(rig.doc->current(), rig.dir.string());
    CHECK(offer.takes.size() == 1);
    CHECK(place_orphan_takes(*rig.doc, *rig.session, offer).placed == 1);
    const model::Region* r = rig.only_region(0);
    CHECK(r != nullptr && is_the_files_pair(*r) && r->position == 9600 && r->length == 4800);
    return 0;
}

}  // namespace

int main() {
    if (test_a_stereo_take_lands_on_the_timeline() != 0) return 1;
    if (test_a_recovered_stereo_take_lands_too() != 0) return 1;
    std::printf("stereo_take: ok\n");
    return 0;
}
