// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bounce sources (ADR-0263): source=main|output:|tracks: and each=1 mapped
// onto the solo-copy stems. The plan is pinned on a snapshot (including a bus
// feeding a bus), the renders on a real session: main is today's bounce, an
// output is that output's stem of mix.stems, tracks summed are the sum of
// the tracks rendered alone, each=1 is the stems of those tracks.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "bounce_source_rig.h"
#include "sonora/bounce.h"
#include "sonora/bounce_source.h"
#include "sonora/stems.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

#define CHECK_OK(call, err)                                              \
    do {                                                                 \
        if (!(call)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         (err).c_str());                                 \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using namespace sonora;
using namespace bounce_source_rig;

api::BounceOptions options(const std::string& arg) {
    api::BounceOptions o;
    std::string why;
    if (!api::parse_bounce_argument(arg, o, why)) std::fprintf(stderr, "parse: %s\n", why.c_str());
    return o;
}

std::string ids(const std::vector<model::Id>& v) {
    std::string s;
    for (const model::Id id : v) s += (s.empty() ? "" : ",") + std::to_string(id);
    return s;
}

// A copy of the snapshot whose edit state `change` has edited.
template <class F>
model::Snapshot edited(const model::Snapshot& s, F change) {
    auto edit = std::make_shared<model::EditState>(*s.edit);
    change(*edit);
    model::Snapshot out = s;
    out.edit = edit;
    return out;
}

int the_plan_names_the_tracks_each_source_reaches() {
    Rig r;
    std::string err;
    CHECK_OK(make_rig(r, "bounce_source_t1", err), err);
    const model::Snapshot snap = r.doc->current();
    const model::Id t0 = r.track_id(0), t1 = r.track_id(1), t2 = r.track_id(2);
    StemsPlan plan;

    // Main is no stem at all: the mix, nothing soloed.
    CHECK(bounce_source_plan(snap, options("source=main"), plan, err));
    CHECK(plan.stems.empty());
    for (const model::TrackMix& m : bounce_source_snapshot(snap, plan).mix.tracks) CHECK(!m.solo);

    CHECK(bounce_source_plan(snap, options("source=output:" + std::to_string(r.bus)), plan, err));
    CHECK(plan.stems.size() == 1 && plan.stems[0].name == "Drums" &&
          plan.stems[0].tracks == std::vector<model::Id>{t2});
    // The master: everything, the bus's track included, which reaches it.
    CHECK(bounce_source_plan(snap, options("source=output:0"), plan, err));
    CHECK(plan.stems.size() == 1 && ids(plan.stems[0].tracks) == ids({t0, t1, t2}));

    // A bus feeding a bus counts as going out on the second (the open point
    // of the plan: it does), and a track on the first goes out on the master.
    constexpr model::Id kSub = 9001;
    const model::Snapshot chained = edited(snap, [&](model::EditState& e) {
        model::Bus sub;
        sub.id = kSub;
        sub.name = "Sub";
        sub.output = r.bus;
        e.buses.push_back(sub);
        auto t = std::make_shared<model::TrackEdit>(*e.tracks[0]);
        t->output = kSub;
        e.tracks[0] = t;
    });
    CHECK(bounce_source_plan(chained, options("source=output:" + std::to_string(r.bus)), plan, err));
    CHECK(ids(plan.stems[0].tracks) == ids({t0, t2}));
    CHECK(bounce_source_plan(chained, options("source=output:" + std::to_string(kSub)), plan, err));
    CHECK(ids(plan.stems[0].tracks) == ids({t0}));
    CHECK(bounce_source_plan(chained, options("source=output:0"), plan, err));
    CHECK(ids(plan.stems[0].tracks) == ids({t0, t1, t2}));
    // A bus loop in a damaged document ends the walk, with no stem.
    const model::Snapshot loop = edited(chained, [&](model::EditState& e) {
        e.buses[0].output = kSub;
    });
    CHECK(bounce_source_plan(loop, options("source=output:0"), plan, err));
    CHECK(ids(plan.stems[0].tracks) == ids({t1}));

    // Tracks: one stem holding them all, or one stem each, in the order named.
    CHECK(bounce_source_plan(snap, options("source=tracks:" + std::to_string(t1) + "," +
                                           std::to_string(t0)),
                             plan, err));
    CHECK(plan.stems.size() == 1 && ids(plan.stems[0].tracks) == ids({t1, t0}));
    CHECK(bounce_source_plan(snap, options("each=1 source=tracks:" + std::to_string(t1) + "," +
                                           std::to_string(t0)),
                             plan, err));
    CHECK(plan.stems.size() == 2 && plan.stems[0].tracks == std::vector<model::Id>{t1} &&
          plan.stems[1].tracks == std::vector<model::Id>{t0});
    CHECK(plan.folder == "Bounced Files/Source Stems");
    CHECK(bounce_source_plan(snap, options("each=1 source=output:" + std::to_string(r.bus) +
                                           ",0 name=Outs"),
                             plan, err));
    CHECK(plan.stems.size() == 2 && plan.stems[0].name == "Drums" &&
          plan.stems[1].name == "Master" && plan.folder == "Bounced Files/Outs Stems");

    // Refusals name what is wrong.
    CHECK(!bounce_source_plan(snap, options("source=tracks:424242"), plan, err) &&
          err.find("track 424242") != std::string::npos);
    CHECK(!bounce_source_plan(snap, options("source=output:424242"), plan, err) &&
          err.find("output 424242") != std::string::npos);
    const model::Snapshot empty_bus = edited(snap, [&](model::EditState& e) {
        model::Bus b;
        b.id = 9002;
        b.name = "Idle";
        e.buses.push_back(b);
    });
    CHECK(!bounce_source_plan(empty_bus, options("source=output:9002"), plan, err) &&
          err.find("Idle") != std::string::npos);
    model::Snapshot muted = snap;
    for (model::TrackMix& m : muted.mix.tracks) m.mute = m.track == t1;
    CHECK(!bounce_source_plan(muted, options("source=tracks:" + std::to_string(t1)), plan, err) &&
          err.find("muted") != std::string::npos);
    // A muted track is not among those going out on the master.
    CHECK(bounce_source_plan(muted, options("source=output:0"), plan, err));
    CHECK(ids(plan.stems[0].tracks) == ids({t0, t2}));
    return 0;
}

int render(const Rig& r, const model::Snapshot& snap, const std::string& arg, std::vector<float>& out,
           std::string& err) {
    api::BounceOptions o = options(arg);
    o.file = api::BounceFile::Wav;
    o.format = api::BounceFormat::Float32;
    StemsPlan plan;
    if (!bounce_source_plan(snap, o, plan, err)) return 1;
    BounceHooks hooks;
    BounceResult res;
    if (!bounce_offline(bounce_source_snapshot(snap, plan), r.dir, o, hooks, res, err)) return 1;
    return read_stereo(r.dir + "/" + res.relative_path, out) ? 0 : 1;
}

int main_output_and_tracks_render_what_soloing_would() {
    Rig r;
    std::string err;
    CHECK_OK(make_rig(r, "bounce_source_t2", err), err);
    const model::Snapshot snap = r.doc->current();
    const std::string t0 = std::to_string(r.track_id(0)), t1 = std::to_string(r.track_id(1)),
                      t2 = std::to_string(r.track_id(2));

    // source=main is today's bounce, sample for sample.
    std::vector<float> plain, main_src;
    {
        api::BounceOptions o;
        o.file = api::BounceFile::Wav;
        o.format = api::BounceFormat::Float32;
        o.name = "Plain";
        BounceHooks hooks;
        BounceResult res;
        CHECK_OK(bounce_offline(snap, r.dir, o, hooks, res, err), err);
        CHECK(read_stereo(r.dir + "/" + res.relative_path, plain));
    }
    CHECK_OK(render(r, snap, "source=main name=Main", main_src, err) == 0, err);
    CHECK(plain == main_src);
    // Not a null test of silence.
    CHECK(std::any_of(plain.begin(), plain.end(), [](float v) { return std::fabs(v) > 0.01f; }));

    // The full mix's stems, by output and by track, from mix.stems.
    api::StemsOptions by_out;
    std::string why;
    CHECK(api::parse_stems_argument("by=output name=ByOut", by_out, why));
    by_out.base.file = api::BounceFile::Wav;
    by_out.base.format = api::BounceFormat::Float32;
    BounceHooks hooks;
    StemsResult out_stems;
    CHECK_OK(stems_offline(snap, r.dir, by_out, hooks, out_stems, err), err);
    CHECK(out_stems.files.size() == 2);   // Master (T0, T1), then Drums (T2)
    std::vector<float> master_stem, drums_stem;
    CHECK(read_stereo(r.dir + "/" + out_stems.files[0], master_stem));
    CHECK(read_stereo(r.dir + "/" + out_stems.files[1], drums_stem));

    std::vector<float> bus_src, master_src;
    CHECK_OK(render(r, snap, "source=output:" + std::to_string(r.bus) + " name=Bus", bus_src, err) == 0, err);
    CHECK(bus_src == drums_stem);
    CHECK_OK(render(r, snap, "source=output:0 name=Master", master_src, err) == 0, err);
    // Everything goes out on the master, the bus's track too: the mix.
    CHECK(worst_difference(master_src, plain) < 1e-6);
    // And the master's own stem of mix.stems is the tracks on it directly.
    std::vector<float> direct;
    CHECK_OK(render(r, snap, "source=tracks:" + t0 + "," + t1 + " name=Direct", direct, err) == 0, err);
    CHECK(direct == master_stem);

    // Tracks summed are the tracks rendered alone, added.
    std::vector<float> a, b, both;
    CHECK_OK(render(r, snap, "source=tracks:" + t0 + " name=A", a, err) == 0, err);
    CHECK_OK(render(r, snap, "source=tracks:" + t1 + " name=B", b, err) == 0, err);
    CHECK_OK(render(r, snap, "source=tracks:" + t0 + "," + t1 + " name=AB", both, err) == 0, err);
    std::vector<float> added(a.size());
    for (std::size_t i = 0; i < a.size(); ++i) added[i] = a[i] + b[i];
    CHECK(worst_difference(added, both) < 1e-6);
    CHECK(worst_difference(a, both) > 0.01);   // each track is audible in the sum
    return 0;
}

int each_renders_one_file_per_track_into_a_folder() {
    Rig r;
    std::string err;
    CHECK_OK(make_rig(r, "bounce_source_t3", err), err);
    const model::Snapshot snap = r.doc->current();
    api::BounceOptions o = options("each=1 source=tracks:" + std::to_string(r.track_id(2)) + "," +
                                   std::to_string(r.track_id(0)) + " name=Takes");
    o.file = api::BounceFile::Wav;
    o.format = api::BounceFormat::Float32;
    StemsPlan plan;
    CHECK_OK(bounce_source_plan(snap, o, plan, err), err);
    CHECK_OK(stems_check_plan(snap, r.dir, o, plan, err), err);
    BounceHooks hooks;
    StemsResult result;
    CHECK_OK(stems_render_plan(snap, r.dir, o, plan, hooks, result, err), err);
    CHECK(result.folder == "Bounced Files/Takes Stems" && result.files.size() == 2);
    CHECK(result.files[0] == "Bounced Files/Takes Stems/01 " + plan.stems[0].name + ".wav");

    // Each file is that track alone, as the single-file source renders it.
    std::vector<float> file0, file1, alone2, alone0;
    CHECK(read_stereo(r.dir + "/" + result.files[0], file0));
    CHECK(read_stereo(r.dir + "/" + result.files[1], file1));
    CHECK_OK(render(r, snap, "source=tracks:" + std::to_string(r.track_id(2)) + " name=Z2", alone2, err) == 0, err);
    CHECK_OK(render(r, snap, "source=tracks:" + std::to_string(r.track_id(0)) + " name=Z0", alone0, err) == 0, err);
    CHECK(file0 == alone2 && file1 == alone0);
    // The folder is now in the session: a second run under the name is refused.
    CHECK(!stems_check_plan(snap, r.dir, o, plan, err) &&
          err.find("already in the session") != std::string::npos);
    return 0;
}

}  // namespace

int main() {
    if (the_plan_names_the_tracks_each_source_reaches() != 0) return 1;
    if (main_output_and_tracks_render_what_soloing_would() != 0) return 1;
    if (each_renders_one_file_per_track_into_a_folder() != 0) return 1;
    std::puts("bounce_source: ok");
    return 0;
}
