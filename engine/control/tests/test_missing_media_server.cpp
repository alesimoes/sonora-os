// SPDX-License-Identifier: GPL-3.0-or-later
//
// Missing media through the control server (ADR-0301): an edit naming a
// file that is not there is applied and heard, the MissingMedia set is sent
// once per change and an empty one clears it; RelinkSource takes a path
// inside the folder as relative and copies one outside it in; a bounce and a
// stem export refuse, naming the file; and a take records whole beside a
// missing source, while a relink during it is refused.
#include <cstdio>
#include <string>
#include <vector>

#include "mix_move_rig.h"
#include "sonora/api/missing_media.h"
#include "sonora/model/relink_source.h"
#include "sonora/wav_reader.h"

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

namespace {

namespace api = sonora::api;
namespace model = sonora::model;
using mix_move::Rig;
using mix_move::fs::path;

path temp(const char* name) {
    const path d = mix_move::fs::temp_directory_path() / name;
    mix_move::fs::remove_all(d);
    return d;
}

bool write_wav(const path& p, int64_t frames) {
    mix_move::fs::create_directories(p.parent_path());
    sonora::WavWriter w;
    if (!w.open(p.string(), mix_move::kRate, 1, sonora::WavWriter::Format::Float32, 0)) return false;
    const std::vector<float> buf(static_cast<std::size_t>(frames), 0.125f);
    return w.write(buf.data(), buf.size()) && w.close();
}

// Every MissingMedia set sent so far, in order.
std::vector<api::MissingMedia> sets(Rig& rig) {
    rig.engine->poll(rig.inbox);
    std::vector<api::MissingMedia> out;
    for (const api::EngineEvent& e : rig.inbox.events) {
        if (e.kind != api::EventKind::MissingMedia) continue;
        api::MissingMedia m;
        std::string why;
        if (api::from_event(e, m, why)) out.push_back(m);
    }
    return out;
}

std::size_t unplayable(Rig& rig) {
    rig.engine->poll(rig.inbox);
    std::size_t n = 0;
    for (const auto& e : rig.inbox.events) {
        if (e.text.find("cannot be played") != std::string::npos) ++n;
    }
    return n;
}

// A source at "Audio Files/<name>" with one region on the rig's track 1.
struct Placer {
    Rig& rig;
    model::Id next;
    model::Id place(const std::string& name, model::Frames at) {
        model::AddSource src;
        src.source.id = next++;
        src.source.path = "Audio Files/" + name;
        src.source.length = 48000;
        src.source.format = model::AudioFormat::Float32;
        src.source.kind = model::SourceKind::Imported;
        model::PlaceRegion place;
        place.playlist = rig.start.edit->tracks[1]->active_playlist;
        place.region.id = next++;
        place.region.name = name;
        place.region.position = at;
        place.region.length = 1000;
        place.region.channels = {model::SourceRef{src.source.id, 0}};
        place.split_right_id = next++;
        model::Compound c;
        c.ops.emplace_back(src);
        c.ops.emplace_back(place);
        return rig.apply(model::Operation{c}) ? src.source.id : 0;
    }
};

const api::CommandReply* command(Rig& rig, const std::string& id, const std::string& argument,
                                 int32_t target = -1) {
    api::CommandRequest c;
    c.command = id;
    c.argument = argument;
    c.target = target;
    return rig.await(rig.engine->send(c));
}

model::Operation relink(model::Id source, const std::string& to) {
    model::RelinkSource r;
    r.source = source;
    r.path = to;
    return model::Operation{r};
}

int test_set_said_once_per_change() {
    Rig rig(temp("sonora_test_missing_once"), 2, 4);
    CHECK(rig.ok);
    CHECK(rig.sync());
    CHECK(sets(rig).empty());
    Placer p{rig, rig.start.next_id};
    const model::Id kick = p.place("Kick_01.wav", 96000);
    CHECK(kick != 0);
    for (int i = 0; i < 250; ++i) {
        model::SetTrackName name;
        name.track = rig.start.edit->tracks[1]->id;
        name.name = "take " + std::to_string(i);
        CHECK(rig.apply(model::Operation{name}));
    }
    CHECK(rig.sync());
    std::vector<api::MissingMedia> said = sets(rig);
    std::printf("250 edits with a file missing: %zu sets, %zu unplayable notices\n", said.size(),
                unplayable(rig));
    CHECK(said.size() == 1);
    CHECK(unplayable(rig) == 0);
    CHECK(said[0].total == 1 && said[0].sources.size() == 1);
    CHECK(said[0].sources[0].source_id == kick);
    CHECK(said[0].sources[0].path == "Audio Files/Kick_01.wav");
    CHECK(said[0].sources[0].reason == "not found");
    CHECK(said[0].sources[0].clips == 1);

    // Copied back by hand: the next edit's plan plays it and clears the set.
    CHECK(write_wav(rig.dir / "Audio Files/Kick_01.wav", 48000));
    model::SetTrackName name;
    name.track = rig.start.edit->tracks[1]->id;
    name.name = "back";
    CHECK(rig.apply(model::Operation{name}));
    CHECK(rig.sync());
    said = sets(rig);
    CHECK(said.size() == 2);
    CHECK(said[1].sources.empty() && said[1].total == 0);
    return 0;
}

int test_relink_inside_and_outside() {
    Rig rig(temp("sonora_test_missing_relink"), 2, 4);
    CHECK(rig.ok);
    CHECK(rig.sync());
    Placer p{rig, rig.start.next_id};
    const model::Id a = p.place("Gone_A.wav", 96000);
    const model::Id b = p.place("Gone_B.wav", 120000);
    CHECK(a != 0 && b != 0);
    CHECK(rig.sync());
    CHECK(sets(rig).back().total == 2);

    // Outside the folder: copied into Audio Files, and relinked to the copy.
    const path outside = temp("sonora_test_missing_relink_outside") / "Kick.wav";
    CHECK(write_wav(outside, 48000));
    CHECK(rig.apply(relink(a, outside.string())));
    CHECK(rig.sync());
    CHECK(mix_move::fs::exists(rig.dir / "Audio Files/Kick.wav"));
    CHECK(mix_move::fs::exists(outside));
    std::vector<api::MissingMedia> said = sets(rig);
    CHECK(said.back().total == 1 && said.back().sources[0].source_id == b);

    // Inside it, by absolute path: stored relative, nothing copied.
    CHECK(write_wav(rig.dir / "Audio Files/Snare.wav", 48000));
    CHECK(rig.apply(relink(b, (rig.dir / "Audio Files/Snare.wav").string())));
    CHECK(rig.sync());
    CHECK(!mix_move::fs::exists(rig.dir / "Audio Files/Snare 2.wav"));
    said = sets(rig);
    CHECK(said.back().total == 0);

    // The interface's Undo: the old path sent back, and the file is missing again.
    CHECK(rig.apply(relink(a, "Audio Files/Gone_A.wav")));
    CHECK(rig.sync());
    said = sets(rig);
    CHECK(said.back().total == 1 && said.back().sources[0].source_id == a);
    mix_move::fs::remove_all(outside.parent_path());
    return 0;
}

int test_bounce_and_stems_refuse() {
    Rig rig(temp("sonora_test_missing_bounce"), 2, 4);
    CHECK(rig.ok);
    CHECK(rig.sync());
    Placer p{rig, rig.start.next_id};
    CHECK(p.place("Kick_01.wav", 96000) != 0);
    CHECK(rig.sync());
    const api::CommandReply* r = command(rig, "mix.bounce", "mode=offline name=Mix");
    CHECK(r != nullptr && r->result == sonora::DispatchResult::Failed);
    std::printf("bounce: %s\n", r->message.c_str());
    CHECK(r->message.find("Audio Files/Kick_01.wav") != std::string::npos);
    r = command(rig, "mix.stems", "by=track name=Stems");
    CHECK(r != nullptr && r->result == sonora::DispatchResult::Failed);
    std::printf("stems: %s\n", r->message.c_str());
    CHECK(r->message.find("Audio Files/Kick_01.wav") != std::string::npos);
    return 0;
}

// A take never waits on a missing file (ADR-0301), and the folder does not
// change under it (ADR-0018).
int test_take_records_beside_a_missing_source() {
    Rig rig(temp("sonora_test_missing_take"), 2, 4);
    CHECK(rig.ok);
    CHECK(rig.sync());
    Placer p{rig, rig.start.next_id};
    const model::Id kick = p.place("Kick_01.wav", 96000);
    CHECK(kick != 0);
    CHECK(rig.sync());
    CHECK(rig.audio.connect_inputs_in_order() == 2);
    const api::CommandReply* r = command(rig, "track.toggle_arm", "", 0);
    CHECK(r != nullptr && r->result == sonora::DispatchResult::Ok);
    r = command(rig, "transport.record", "");
    CHECK(r != nullptr && r->result == sonora::DispatchResult::Ok);
    constexpr uint32_t kBlocks = 100;
    CHECK(rig.audio.run_blocks(kBlocks) == kBlocks);

    r = rig.await(rig.submit(relink(kick, "Audio Files/Other.wav")));
    CHECK(r != nullptr && r->result == sonora::DispatchResult::Failed);
    CHECK(r->message == api::missing_media_relink_recording());

    r = command(rig, "transport.stop", "");
    CHECK(r != nullptr && r->result == sonora::DispatchResult::Ok);
    // Every block from the take's start, which the record reply precedes.
    const uint64_t frames = rig.session.tracks()[0]->writer().frames_written();
    std::printf("take: %llu frames written over %u blocks\n",
                static_cast<unsigned long long>(frames), kBlocks);
    CHECK(frames > 0 && frames <= uint64_t{kBlocks} * mix_move::kQuantum);
    const std::string take = rig.session.tracks()[0]->writer().path();
    // Closed by the disk thread: each sync is a full turn of the control
    // thread, which follows the close.
    bool closed = false;
    for (int i = 0; i < 2000 && !closed; ++i) {
        CHECK(rig.sync());
        sonora::WavReader in;
        std::string why;
        closed = in.open(take, why) && in.frames() == static_cast<int64_t>(frames);
    }
    std::printf("take beside a missing source: %s, closed %d\n", take.c_str(), closed ? 1 : 0);
    CHECK(closed);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_set_said_once_per_change();
    failed += test_relink_inside_and_outside();
    failed += test_bounce_and_stems_refuse();
    failed += test_take_records_beside_a_missing_source();
    if (failed != 0) return 1;
    std::printf("missing media server: ok\n");
    return 0;
}
