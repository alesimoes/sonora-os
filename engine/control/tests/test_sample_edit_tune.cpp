// SPDX-License-Identifier: GPL-3.0-or-later
//
// The `tune` verb of sample.edit (ADR-0360 sections 5 and 6) with a fake
// planner and common/pitch's FakeContourShifter: the parser, one undo step
// that leaves the take byte-identical, the sidecar written beside the copy
// and parsed back, the second edit read from the ORIGINAL take and never
// from the copy, and every refusal leaving neither copy, sidecar nor history
// entry. Built from engine/pitch/pitch.cmake.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "sonora/closed_take.h"
#include "sonora/model/operations.h"
#include "sonora/sample_edit.h"
#include "sonora/session.h"
#include "sonora/tune_render.h"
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

using namespace sonora;
namespace fs = std::filesystem;

float source_at(std::int64_t i) { return static_cast<float>((i * 7) % 1000) / 1000.0f - 0.5f; }

constexpr std::size_t kHop = 240;

struct Rig {
    SessionConfig cfg;
    std::unique_ptr<Session> session;
    std::unique_ptr<model::Document> doc;
    model::Id source = 0, region = 0;
    std::string take, audio;
    std::uint16_t channels = 1;
};

// A 1000-frame take; one region of 300 frames at timeline 100 playing from
// source frame 200.
bool make_rig(Rig& r, const char* dir) {
    fs::remove_all(dir);
    r.cfg.dir = dir;
    r.cfg.track_count = 1;
    r.cfg.ring_seconds = 0.01;
    r.cfg.format = WavWriter::Format::Float32;
    r.session = std::make_unique<Session>(r.cfg);
    if (!r.session->create_dirs()) return false;
    r.doc = std::make_unique<model::Document>(engine_document(*r.session));
    const model::TrackEdit& t = *r.doc->current().edit->tracks[0];
    r.channels = t.channels;
    r.audio = r.cfg.dir + "/Audio Files";
    r.take = r.audio + "/take.wav";
    {
        WavWriter w;
        if (!w.open(r.take, r.doc->current().settings.sample_rate, t.channels,
                    WavWriter::Format::Float32, 0)) {
            return false;
        }
        std::vector<float> block(1000u * t.channels);
        for (std::size_t i = 0; i < 1000; ++i) {
            for (std::uint16_t c = 0; c < t.channels; ++c) block[i * t.channels + c] = source_at(i);
        }
        if (!w.write(block.data(), 1000) || !w.close()) return false;
    }
    std::string err;
    model::ReplicationUpdate u;
    model::AddSource add;
    add.source.id = r.doc->current().next_id;
    add.source.path = "Audio Files/take.wav";
    add.source.channels = t.channels;
    add.source.length = 1000;
    add.source.format = model::AudioFormat::Float32;
    r.source = add.source.id;
    if (!r.doc->apply(add, u, err)) return false;
    model::PlaceRegion p;
    p.playlist = t.active_playlist;
    p.region.id = r.doc->current().next_id;
    p.region.name = "vox";
    p.region.position = 100;
    p.region.length = 300;
    p.region.source_offset = 200;
    for (std::uint16_t c = 0; c < t.channels; ++c) p.region.channels.push_back({r.source, c});
    r.region = p.region.id;
    return r.doc->apply(p, u, err);
}

const model::Region* region_of(const Rig& r) {
    for (const auto& t : r.doc->current().edit->tracks) {
        for (const auto& p : t->playlists) {
            for (const model::Region& g : p->regions) {
                if (g.id == r.region) return &g;
            }
        }
    }
    return nullptr;
}

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}

std::size_t files_in(const std::string& dir) {
    std::size_t n = 0;
    for (const auto& e : fs::directory_iterator(dir)) {
        (void)e;
        ++n;
    }
    return n;
}

std::uint64_t plenty(const std::string&) { return std::numeric_limits<std::uint64_t>::max(); }

// Records what it was given; the curves are unit but for `gain` everywhere.
class FakePlanner : public TunePlanner {
public:
    std::vector<std::vector<float>> analysed;
    std::vector<api::TuneSpec> edits;
    float gain = 0.5f;
    std::string refuse;

    bool analyse(const std::vector<float>& mono, uint32_t, pitch::VoiceAnalysis& out,
                 std::string& why) override {
        if (!refuse.empty()) {
            why = refuse;
            return false;
        }
        analysed.push_back(mono);
        out = pitch::VoiceAnalysis{};
        out.marks.length = mono.size();
        return true;
    }
    bool curves(const pitch::VoiceAnalysis&, const api::TuneSpec& e, std::size_t length,
                pitch::RenderCurves& out, std::string&) override {
        edits.push_back(e);
        out = pitch::unit_curves(48000, kHop, length);
        for (float& g : out.gain) g = gain;
        return true;
    }
};

// Returns a result one frame short: the engine must refuse it, never ripple.
class ShortShifter : public pitch::ContourShifter {
public:
    bool render(const pitch::Planar& input, uint32_t, const pitch::PitchMarks&,
                const pitch::RenderCurves&, pitch::Planar& output, std::string&) override {
        output = input;
        for (auto& ch : output) ch.pop_back();
        return true;
    }
};

bool write_ok(const std::string& path, const std::string& text, std::string& why) {
    return write_text_durably(path, text, why);
}

const char* const kParam = "n=10:50:-900:100:50:100:0";

TuneRenderRequest request(const Rig& r, const std::string& param = kParam,
                          model::Frames from = 100, model::Frames to = 400) {
    TuneRenderRequest q;
    q.region = r.region;
    q.from = from;
    q.to = to;
    q.param = param;
    std::string why;
    if (!api::parse_tune_param(param, q.spec, why)) std::fprintf(stderr, "bad param: %s\n", why.c_str());
    return q;
}

bool read_sidecar(const std::string& path, pitch::TuneSidecar& sc) {
    std::string why;
    if (!pitch::read_tune_sidecar(slurp(path), sc, why)) {
        std::fprintf(stderr, "%s: %s\n", path.c_str(), why.c_str());
        return false;
    }
    return true;
}

bool mono_is_take(const std::vector<float>& mono) {
    if (mono.size() != 1000) return false;
    for (std::size_t i = 0; i < mono.size(); ++i) {
        if (std::fabs(mono[i] - source_at(static_cast<std::int64_t>(i))) > 1e-6f) return false;
    }
    return true;
}

int test_parse() {
    SampleEditRequest r;
    std::string why;
    CHECK(parse_sample_edit(std::string("tune 12 100 400 all ") + kParam, r, why));
    CHECK(r.verb == SampleVerb::Tune && r.region == 12 && r.channel == -1);
    CHECK(r.tune.notes.size() == 1 && r.tune.notes[0].target_cents == -900 &&
          r.tune_param == kParam);
    CHECK(!parse_sample_edit(std::string("tune 12 100 400 1 ") + kParam, r, why));
    CHECK(why.find("every channel") != std::string::npos);
    CHECK(!parse_sample_edit("tune 12 100 400 all", r, why));
    CHECK(!parse_sample_edit("tune 12 100 400 all n=10:50:9000:100:50:100:0", r, why));
    std::vector<float> buf(4, 0.5f);
    SampleEditRequest p;
    p.verb = SampleVerb::Tune;
    CHECK(!process_samples(p, buf, 0, 4, 0, 0, why));
    return 0;
}

int test_apply_writes_copy_and_sidecar_one_undo() {
    Rig r;
    CHECK(make_rig(r, "test_tune_apply"));
    const std::string before = slurp(r.take);
    const std::size_t files = files_in(r.audio);
    const std::size_t undo = r.doc->history().undo_depth();
    FakePlanner planner;
    pitch::FakeContourShifter shifter;
    TuneServices sv{planner, shifter, plenty, write_ok};
    std::vector<model::ReplicationUpdate> updates;
    std::string err;
    CHECK(render_tune(*r.doc, *r.session, r.cfg.dir, request(r), sv, updates, err));
    CHECK(updates.size() == 1 && r.doc->history().undo_depth() == undo + 1);
    CHECK(slurp(r.take) == before);
    CHECK(files_in(r.audio) == files + 2);
    // The planner saw the take and the notes in the copy's frames.
    CHECK(planner.analysed.size() == 1 && mono_is_take(planner.analysed[0]));
    CHECK(planner.edits.size() == 1 && planner.edits[0].notes[0].start == 210 &&
          planner.edits[0].notes[0].end == 250);
    CHECK(shifter.calls().size() == 1 && shifter.calls()[0].frames == 1000);

    const model::Region* g = region_of(r);
    CHECK(g != nullptr && g->position == 100 && g->length == 300 && g->source_offset == 200);
    const model::Source* made = r.doc->current().sources->find(g->channels[0].source);
    CHECK(made != nullptr && made->path == "Audio Files/Audio 1_pitch_01.wav");
    WavReader rd;
    std::string why;
    CHECK(rd.open(r.cfg.dir + "/" + made->path, why));
    std::vector<float> all(static_cast<std::size_t>(1000) * rd.channels());
    CHECK(rd.read(0, 1000, all.data()) == 1000);
    for (std::int64_t i = 0; i < 1000; ++i) {
        CHECK(std::fabs(all[static_cast<std::size_t>(i) * rd.channels()] - 0.5f * source_at(i)) < 1e-6f);
    }

    pitch::TuneSidecar sc;
    CHECK(read_sidecar(r.audio + "/Audio 1_pitch_01.tune.json", sc));
    CHECK(sc.original_path == "Audio Files/take.wav" && sc.original_start == 0 &&
          sc.original_length == 1000 && sc.notes == "n=210:250:-900:100:50:100:0");

    model::ReplicationUpdate u;
    CHECK(r.doc->undo(u, err));
    g = region_of(r);
    CHECK(g != nullptr && g->channels[0].source == r.source && g->source_offset == 200);
    CHECK(r.doc->history().undo_depth() == undo && slurp(r.take) == before);
    return 0;
}

// O5: tuned audio is never tuned again. The second edit reads the take the
// sidecar names, renders into the next number, and its sidecar still names
// the take.
// The region is trimmed, then split, after the Apply: it plays the copy
// from another source_offset. The next edit must still read the original at
// the frames the region plays (sidecar start + the region's offset in the
// copy), and the new sidecar keeps the notes in the new copy's frames.
int test_trimmed_and_split_after_apply() {
    Rig r;
    CHECK(make_rig(r, "test_tune_trimmed"));
    FakePlanner planner;
    pitch::FakeContourShifter shifter;
    TuneServices sv{planner, shifter, plenty, write_ok};
    std::vector<model::ReplicationUpdate> updates;
    std::string err;
    CHECK(render_tune(*r.doc, *r.session, r.cfg.dir, request(r), sv, updates, err));
    model::ReplicationUpdate u;
    model::TrimRegion trim;
    trim.playlist = r.doc->current().edit->tracks[0]->active_playlist;
    trim.region = r.region;
    trim.edge = model::Edge::Start;
    trim.to = 150;
    CHECK(r.doc->apply(trim, u, err));
    const model::Region* g = region_of(r);
    CHECK(g->position == 150 && g->length == 250 && g->source_offset == 250);

    // Region frame 10 is copy frame 260, original frame 260.
    CHECK(render_tune(*r.doc, *r.session, r.cfg.dir, request(r, kParam, 150, 400), sv, updates, err));
    CHECK(planner.analysed.size() == 2 && mono_is_take(planner.analysed[1]));
    CHECK(planner.edits[1].notes[0].start == 260 && planner.edits[1].notes[0].end == 300);
    pitch::TuneSidecar sc;
    CHECK(read_sidecar(r.audio + "/Audio 1_pitch_02.tune.json", sc));
    CHECK(sc.original_start == 0 && sc.notes == "n=260:300:-900:100:50:100:0");
    g = region_of(r);
    CHECK(g->source_offset == 250 && g->length == 250);

    model::SplitRegion split;
    split.playlist = trim.playlist;
    split.region = r.region;
    split.at = 300;
    split.new_right_id = r.doc->current().next_id;
    CHECK(r.doc->apply(split, u, err));
    r.region = split.new_right_id;
    g = region_of(r);
    CHECK(g != nullptr && g->position == 300 && g->source_offset == 400 && g->length == 100);
    CHECK(render_tune(*r.doc, *r.session, r.cfg.dir,
                      request(r, "n=0:40:-700:100:50:100:0", 300, 400), sv, updates, err));
    CHECK(planner.edits[2].notes[0].start == 400 && planner.edits[2].notes[0].end == 440);
    CHECK(read_sidecar(r.audio + "/Audio 1_pitch_03.tune.json", sc));
    CHECK(sc.original_path == "Audio Files/take.wav" && sc.notes == "n=400:440:-700:100:50:100:0");
    return 0;
}

// A sidecar naming a file outside the session is not followed.
int test_sidecar_outside_the_session_is_refused() {
    Rig r;
    CHECK(make_rig(r, "test_tune_outside"));
    FakePlanner planner;
    pitch::FakeContourShifter shifter;
    TuneServices sv{planner, shifter, plenty, write_ok};
    std::vector<model::ReplicationUpdate> updates;
    std::string err;
    CHECK(render_tune(*r.doc, *r.session, r.cfg.dir, request(r), sv, updates, err));
    const std::string sidecar = r.audio + "/Audio 1_pitch_01.tune.json";
    std::string text = slurp(sidecar);
    const std::size_t at = text.find("Audio Files/take.wav");
    CHECK(at != std::string::npos);
    text.replace(at, 20, "../../elsewhere.wav");
    std::ofstream(sidecar, std::ios::binary | std::ios::trunc) << text;
    updates.clear();
    CHECK(!render_tune(*r.doc, *r.session, r.cfg.dir, request(r), sv, updates, err));
    CHECK(err.find("not inside the session folder") != std::string::npos && updates.empty());
    CHECK(planner.analysed.size() == 1);
    return 0;
}

int test_second_apply_reads_the_original() {
    Rig r;
    CHECK(make_rig(r, "test_tune_reedit"));
    const std::string before = slurp(r.take);
    FakePlanner planner;
    pitch::FakeContourShifter shifter;
    TuneServices sv{planner, shifter, plenty, write_ok};
    std::vector<model::ReplicationUpdate> updates;
    std::string err;
    CHECK(render_tune(*r.doc, *r.session, r.cfg.dir, request(r), sv, updates, err));
    const char* second = "n=20:80:-800:50:50:100:0";
    CHECK(render_tune(*r.doc, *r.session, r.cfg.dir, request(r, second), sv, updates, err));
    CHECK(planner.analysed.size() == 2 && mono_is_take(planner.analysed[1]));
    const model::Region* g = region_of(r);
    const model::Source* made = r.doc->current().sources->find(g->channels[0].source);
    CHECK(made != nullptr && made->path == "Audio Files/Audio 1_pitch_02.wav");
    CHECK(g->source_offset == 200 && g->length == 300);
    pitch::TuneSidecar sc;
    CHECK(read_sidecar(r.audio + "/Audio 1_pitch_02.tune.json", sc));
    CHECK(sc.original_path == "Audio Files/take.wav" && sc.notes == "n=220:280:-800:50:50:100:0");
    CHECK(slurp(r.take) == before);
    return 0;
}

int test_refusals_leave_nothing() {
    Rig r;
    CHECK(make_rig(r, "test_tune_refusals"));
    const std::string before = slurp(r.take);
    const std::size_t files = files_in(r.audio);
    const std::size_t undo = r.doc->history().undo_depth();
    FakePlanner planner;
    pitch::FakeContourShifter shifter;
    ShortShifter short_one;
    std::vector<model::ReplicationUpdate> updates;
    std::string err;
    const auto refused = [&](const TuneRenderRequest& q, TuneServices sv, const char* why) {
        err.clear();
        const bool ok = render_tune(*r.doc, *r.session, r.cfg.dir, q, sv, updates, err);
        if (ok || err.find(why) == std::string::npos) {
            std::fprintf(stderr, "expected \"%s\", got \"%s\"\n", why, err.c_str());
            return false;
        }
        return updates.empty() && files_in(r.audio) == files &&
               r.doc->history().undo_depth() == undo && slurp(r.take) == before;
    };
    const TuneServices ok{planner, shifter, plenty, write_ok};
    CHECK(refused(request(r, "n=250:350:0:100:50:100:0"), ok, "ends past the region"));
    CHECK(refused(request(r, kParam, 150, 200), ok, "outside the selection"));
    CHECK(refused(request(r, kParam, 50, 200), ok, "inside the region"));
    TuneRenderRequest nowhere = request(r);
    nowhere.region = 9999;
    CHECK(refused(nowhere, ok, "no such region"));
    CHECK(refused(request(r), TuneServices{planner, shifter,
                                           [](const std::string&) { return std::uint64_t{4096}; },
                                           write_ok},
                  "free space"));
    CHECK(planner.analysed.empty());
    // After the copy was created: each failure removes it.
    planner.refuse = "tune: not one voice";
    CHECK(refused(request(r), ok, "not one voice"));
    planner.refuse.clear();
    shifter.refuse_with("tune: the render gave up");
    CHECK(refused(request(r), ok, "the render gave up"));
    CHECK(refused(request(r), TuneServices{planner, short_one, plenty, write_ok}, "length"));
    const DurableWriter full_disk = [](const std::string&, const std::string&, std::string& why) {
        why = "No space left on device";
        return false;
    };
    pitch::FakeContourShifter fine;
    CHECK(refused(request(r), TuneServices{planner, fine, plenty, full_disk}, "No space left"));
    CHECK(!fs::exists(r.audio + "/Audio 1_pitch_01.wav"));
    CHECK(!fs::exists(r.audio + "/Audio 1_pitch_01.tune.json"));
    return 0;
}

// A copy whose sidecar is damaged cannot be re-edited: its take is unknown,
// and tuning the copy itself would compound artefacts.
int test_broken_sidecar_refuses_the_reedit() {
    Rig r;
    CHECK(make_rig(r, "test_tune_broken"));
    FakePlanner planner;
    pitch::FakeContourShifter shifter;
    TuneServices sv{planner, shifter, plenty, write_ok};
    std::vector<model::ReplicationUpdate> updates;
    std::string err;
    CHECK(render_tune(*r.doc, *r.session, r.cfg.dir, request(r), sv, updates, err));
    std::ofstream(r.audio + "/Audio 1_pitch_01.tune.json", std::ios::trunc) << "{\"schema\":";
    const std::size_t files = files_in(r.audio);
    const std::size_t undo = r.doc->history().undo_depth();
    updates.clear();
    CHECK(!render_tune(*r.doc, *r.session, r.cfg.dir, request(r), sv, updates, err));
    CHECK(err.find("does not parse") != std::string::npos);
    CHECK(updates.empty() && files_in(r.audio) == files && r.doc->history().undo_depth() == undo);
    return 0;
}

int test_take_open_refused() {
    Rig r;
    CHECK(make_rig(r, "test_tune_take_open"));
    FakePlanner planner;
    pitch::FakeContourShifter shifter;
    TuneServices sv{planner, shifter, plenty, write_ok};
    std::vector<model::ReplicationUpdate> updates;
    std::string err;
    r.session->tracks()[0]->set_rec_armed(true);
    CHECK(r.session->start_recording(1, &err));
    CHECK(!render_tune(*r.doc, *r.session, r.cfg.dir, request(r), sv, updates, err));
    CHECK(err.find("stop recording") != std::string::npos);
    CHECK(updates.empty() && planner.analysed.empty());
    CHECK(!fs::exists(r.audio + "/Audio 1_pitch_01.wav"));
    return 0;
}

// sample.edit hands the verb to the tune render.
int test_sample_edit_dispatches() {
    Rig r;
    CHECK(make_rig(r, "test_tune_dispatch"));
    SampleEditRequest q;
    std::string err;
    CHECK(parse_sample_edit(std::string("tune 9999 100 400 all ") + kParam, q, err));
    std::vector<model::ReplicationUpdate> updates;
    CHECK(!sample_edit(*r.doc, *r.session, r.cfg.dir, q, updates, err));
    CHECK(err.find("no such region") != std::string::npos && updates.empty());
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_parse();
    failed += test_apply_writes_copy_and_sidecar_one_undo();
    failed += test_second_apply_reads_the_original();
    failed += test_trimmed_and_split_after_apply();
    failed += test_sidecar_outside_the_session_is_refused();
    failed += test_refusals_leave_nothing();
    failed += test_broken_sidecar_refuses_the_reedit();
    failed += test_take_open_refused();
    failed += test_sample_edit_dispatches();
    if (failed == 0) std::printf("ok\n");
    return failed == 0 ? 0 : 1;
}
