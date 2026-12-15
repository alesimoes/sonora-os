// SPDX-License-Identifier: GPL-3.0-or-later
//
// A rendered AS Guitar Layer placed as one mix.plan.apply (ADR-0381 §4): the
// mono "<source> Layer" track with its source and region where the bounce
// began, its own bus playing where the guitar plays, the track routed into
// it, all one Compound; one undo gives the EditState back (track, bus and
// region gone), redo the applied one. A second render gets a numbered bus
// rather than a refusal. Nothing here is on the audio thread.
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "guitar_rebuild_rig.h"
#include "model_test.h"
#include "sonora/mix_assist_service.h"
#include "sonora/model/history.h"
#include "sonora/model/layer_track.h"
#include "sonora/model/op_codec.h"
#include "sonora/wav_writer.h"

using namespace model_test;
using namespace sonora;
using namespace sonora::model;
using guitar_rig::NoAnalysis;
namespace fs = std::filesystem;

namespace {

constexpr Frames kLen = 4800;
constexpr Frames kAt = 96000;
constexpr const char* kWav = "Audio Files/Gtr Bus Layer.wav";

struct Rig {
    fs::path dir = fs::temp_directory_path() / "sonora_test_guitar_layer_apply";
    History h{new_session(SessionSettings{})};
    Ids ids{h.current()};
    Id guitar = 0, out_bus = 0;
    std::string err;

    Rig() {
        fs::remove_all(dir);
        fs::create_directories(dir / "Audio Files");
        std::vector<float> data(static_cast<std::size_t>(kLen), 0.05f);
        WavWriter w;
        if (!w.open((dir / kWav).string(), h.current().settings.sample_rate, 1, WavWriter::Format::Float32, 0) ||
            !w.write(data.data(), static_cast<std::size_t>(kLen)) || !w.close())
            std::fprintf(stderr, "rig: cannot write the render\n");
        AddBus guitars;
        guitars.bus = ids();
        guitars.name = "Gtr Bus";
        AddBus mix;
        mix.bus = ids();
        mix.name = "Band";
        if (h.apply(Operation{guitars}, err) && h.apply(Operation{mix}, err)) {
            guitar = guitars.bus;
            out_bus = mix.bus;
            SetOutput o;
            o.strip = guitar;
            o.output = out_bus;
            if (!h.apply(Operation{o}, err)) std::fprintf(stderr, "rig: %s\n", err.c_str());
        } else {
            std::fprintf(stderr, "rig: %s\n", err.c_str());
        }
    }
    ~Rig() { fs::remove_all(dir); }

    api::MixPlanApply plan() {
        LayerFile f;
        f.path = kWav;
        f.track_name = "Gtr Bus Layer";
        f.length = kLen;
        f.position = kAt;
        f.output = out_bus;
        for (const Bus& b : h.current().edit->buses) f.bus_names.push_back(b.name);
        Id next = h.current().next_id;
        const LayerTrackOps ops = layer_track_ops(f, [&next] { return next++; });
        api::MixPlanApply a;
        a.base_revision = h.current().revision;
        for (const Operation& op : layer_track_members(ops)) {
            std::string bytes, why;
            if (encode_operation(op, bytes, why)) a.members.push_back(bytes);
        }
        return a;
    }

    bool place(Compound& c, std::string& why) {
        NoAnalysis none;
        MixAssistService service(none);
        return service.prepare_apply(h.current(), dir.string(), api::encode_mix_plan_apply(plan()), c, why);
    }
};

const TrackEdit* track_named(const EditState& e, const std::string& name) {
    for (const auto& t : e.tracks)
        if (t->name == name) return t.get();
    return nullptr;
}

const Bus* bus_named(const EditState& e, const std::string& name) {
    for (const Bus& b : e.buses)
        if (b.name == name) return &b;
    return nullptr;
}

int one_step_and_undo_redo() {
    Rig r;
    CHECK(r.guitar != 0);
    Compound c;
    std::string why;
    if (!r.place(c, why)) std::fprintf(stderr, "  prepare: %s\n", why.c_str());
    CHECK(c.ops.size() == 6);
    const Snapshot before = r.h.current();
    const std::size_t depth = r.h.undo_depth();
    if (!r.h.apply(Operation{c}, why)) std::fprintf(stderr, "  apply: %s\n", why.c_str());
    CHECK(r.h.undo_depth() == depth + 1);
    const Snapshot applied = r.h.current();
    const TrackEdit* layer = track_named(*applied.edit, "Gtr Bus Layer");
    CHECK(layer != nullptr && layer->channels == 1);
    const Playlist& pl = *layer->playlists.front();
    CHECK(pl.regions.size() == 1 && pl.regions.front().length == kLen && pl.regions.front().position == kAt);
    const Bus* bus = bus_named(*applied.edit, "Gtr Bus Layer Bus");
    CHECK(bus != nullptr && bus->output == r.out_bus);
    CHECK(layer->output == bus->id);

    CHECK(r.h.undo());
    CHECK(*r.h.current().edit == *before.edit);
    CHECK(track_named(*r.h.current().edit, "Gtr Bus Layer") == nullptr);
    CHECK(bus_named(*r.h.current().edit, "Gtr Bus Layer Bus") == nullptr);
    CHECK(r.h.redo());
    CHECK(*r.h.current().edit == *applied.edit);
    return 0;
}

int a_second_render_numbers_its_bus() {
    LayerFile f;
    f.track_name = "Gtr Bus Layer";
    f.bus_names = {"Gtr Bus", "Gtr Bus Layer Bus"};
    CHECK(layer_bus_name(f) == "Gtr Bus Layer Bus 2");
    Id next = 50;
    f.output = kMasterOutput;
    const LayerTrackOps o = layer_track_ops(f, [&next] { return next++; });
    CHECK(o.track.track == 50 && o.track.playlist == 51 && o.source.source.id == 52 && o.region.region.id == 53);
    CHECK(o.bus.bus == 54 && !o.route_bus);
    CHECK(layer_track_members(o).size() == 5);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += one_step_and_undo_redo();
    failed += a_second_render_numbers_its_bus();
    std::printf("%s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
