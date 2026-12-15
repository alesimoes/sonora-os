// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rendered Guitar Rebuild as one mix.plan.apply (ADR-0379 §6, ADR-0307
// amendment of 2026-12-15): the "Gtr Match" track, its source and region,
// the guitar bus muted and the layers fed from the new track, in one
// Compound; undo gives the EditState back with the source still pooled,
// redo the applied one. An unpaired AddSource, a path outside Audio Files/
// and a file that is not what the source states are refused.
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "guitar_rebuild_rig.h"
#include "model_test.h"
#include "sonora/guitar_rebuild_plan.h"
#include "sonora/mix_assist_service.h"
#include "sonora/model/history.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/operations.h"
#include "sonora/wav_writer.h"

using namespace model_test;
using namespace sonora;
using namespace guitar_rig;
namespace fs = std::filesystem;

namespace {

constexpr Frames kLen = 4800;
constexpr const char* kWav = "Audio Files/Guitars_01.wav";

struct Rig {
    fs::path dir = fs::temp_directory_path() / "sonora_test_guitar_render_apply";
    History h{new_session(SessionSettings{})};
    Ids ids{h.current()};
    Id bus = 0;
    std::string err;

    Rig() {
        fs::remove_all(dir);
        fs::create_directories(dir / "Audio Files");
        std::vector<float> data(static_cast<std::size_t>(kLen) * 2, 0.1f);
        WavWriter w;
        if (!w.open((dir / kWav).string(), h.current().settings.sample_rate, 2,
                    WavWriter::Format::Float32, 0) ||
            !w.write(data.data(), static_cast<std::size_t>(kLen)) || !w.close())
            std::fprintf(stderr, "rig: cannot write the render\n");
        AddBus b;
        b.bus = ids();
        b.name = "Guitars";
        if (h.apply(b, err)) bus = b.bus;
        else std::fprintf(stderr, "rig: %s\n", err.c_str());
    }
    ~Rig() { fs::remove_all(dir); }

    bool prepare(const api::MixPlanApply& a, Compound& c, std::string& why) {
        NoAnalysis none;
        MixAssistService service(none);
        return service.prepare_apply(h.current(), dir.string(), api::encode_mix_plan_apply(a), c,
                                     why);
    }
};

api::RebuildProposal rendered() {
    api::RebuildProposal p = proposal();
    p.render.track_name = "Gtr Match";
    p.render.audio_file = kWav;
    p.render.gains_file = "Audio Files/Guitars_01.spectral.f32";
    p.render.sidecar = "Audio Files/Guitars_01.spectral.json";
    return p;
}

const RenderedFile kFile{0, 2, kLen, true};

const TrackEdit* track_named(const EditState& e, const char* name) {
    for (const auto& t : e.tracks)
        if (t->name == name) return t.get();
    return nullptr;
}

int one_compound_and_undo_redo() {
    Rig r;
    CHECK(r.bus != 0);
    Plan plan;
    api::MixPlanApply apply;
    std::string why;
    CHECK(plan_guitar_rebuild(r.h.current(), r.bus, rendered(), plan, why, &kFile));
    CHECK(plan_to_mix_apply(plan, apply, why));
    CHECK(model::get_if<AddTrack>(&plan.steps.at(0).op) != nullptr);
    CHECK(model::get_if<AddSource>(&plan.steps.at(1).op) != nullptr);
    CHECK(model::get_if<PlaceRegion>(&plan.steps.at(2).op) != nullptr);
    // No corrective EQ: rendered, the bell chain was the preview.
    for (const PlanStep& s : plan.steps) {
        const auto* ai = model::get_if<AddInsert>(&s.op);
        CHECK(ai == nullptr || ai->track != r.bus);
    }
    Compound c;
    if (!r.prepare(apply, c, why)) std::fprintf(stderr, "  prepare: %s\n", why.c_str());
    CHECK(c.ops.size() == apply.members.size());

    const Snapshot before = r.h.current();
    const std::size_t depth = r.h.undo_depth();
    if (!r.h.apply(Operation{c}, why)) std::fprintf(stderr, "  apply: %s\n", why.c_str());
    CHECK(r.h.undo_depth() == depth + 1);
    const Snapshot applied = r.h.current();
    const TrackEdit* match = track_named(*applied.edit, "Gtr Match");
    CHECK(match != nullptr && match->channels == 2);
    const Playlist& pl = *match->playlists.front();
    CHECK(pl.regions.size() == 1 && pl.regions.front().length == kLen);
    CHECK(match->sends.size() == 2);
    CHECK(applied.mix.find_bus(r.bus)->mute);
    CHECK(applied.edit->buses.size() == 3);

    CHECK(r.h.undo());
    CHECK(*r.h.current().edit == *before.edit);
    const auto& pool = r.h.current().sources->sources;
    CHECK(pool.size() == 1 && pool.front().path == kWav);
    CHECK(r.h.redo());
    CHECK(*r.h.current().edit == *applied.edit);
    return 0;
}

// The members of one AddSource at `path` and, when `placed`, a track and a
// region of it.
api::MixPlanApply source_plan(const Snapshot& at, const std::string& path, bool placed,
                              Frames length = kLen, AudioFormat format = AudioFormat::Float32) {
    Ids ids(at);
    AddSource src;
    src.source.id = ids();
    src.source.path = path;
    src.source.channels = 2;
    src.source.length = length;
    src.source.format = format;
    src.source.kind = SourceKind::Imported;
    std::vector<Operation> ops{Operation{src}};
    if (placed) {
        const AddTrack t = add_track(ids, "Gtr Match", 2);
        PlaceRegion pr;
        pr.playlist = t.playlist;
        pr.region.id = ids();
        pr.region.name = "Gtr Match";
        pr.region.length = length;
        pr.region.channels = {{src.source.id, 0}, {src.source.id, 1}};
        ops.push_back(Operation{t});
        ops.push_back(Operation{pr});
    }
    api::MixPlanApply a;
    a.base_revision = at.revision;
    for (const Operation& op : ops) {
        std::string bytes, why;
        if (encode_operation(op, bytes, why)) a.members.push_back(bytes);
    }
    return a;
}

int refusals() {
    Rig r;
    Compound c;
    std::string why;
    CHECK(r.prepare(source_plan(r.h.current(), kWav, true), c, why));

    CHECK(!r.prepare(source_plan(r.h.current(), kWav, false), c, why));
    CHECK(mentions(why, "placed by the same apply"));
    CHECK(!r.prepare(source_plan(r.h.current(), "Bounces/Guitars_01.wav", true), c, why));
    CHECK(mentions(why, "under Audio Files/"));
    CHECK(!r.prepare(source_plan(r.h.current(), "Audio Files/../x.wav", true), c, why));
    CHECK(mentions(why, "under Audio Files/"));
    CHECK(!r.prepare(source_plan(r.h.current(), kWav, true, kLen + 1), c, why));
    CHECK(mentions(why, "not the planned"));
    // The file is float: a plan that calls it Int24 would read it wrong.
    CHECK(!r.prepare(source_plan(r.h.current(), kWav, true, kLen, AudioFormat::Int24), c, why));
    CHECK(mentions(why, "the plan says integer"));
    CHECK(!r.prepare(source_plan(r.h.current(), "Audio Files/missing.wav", true), c, why));
    CHECK(mentions(why, "missing.wav"));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += one_compound_and_undo_redo();
    failed += refusals();
    std::printf("%s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
