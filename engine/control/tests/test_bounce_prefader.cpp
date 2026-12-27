// SPDX-License-Identifier: GPL-3.0-or-later
//
// tap=prefader (ADR-0315, amendment 2026-12-08): one track as it enters its
// fader, for Mix Balance's analysis. The copy is pinned on a snapshot (no
// fader, pan, send, VCA, bus or Master processing; the document untouched),
// and the render on a real session: a track's pre-fader file is its own
// signal at the same scale whatever its fader, pan or bus say, so two tracks
// of the rig, one of them through a bus with a gain of its own, come out at
// the same ratio to what they play.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "bounce_source_rig.h"
#include "sonora/bounce.h"
#include "sonora/bounce_source.h"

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

const model::TrackEdit* track_in(const model::Snapshot& s, model::Id id) {
    for (const auto& t : s.edit->tracks)
        if (t->id == id) return t.get();
    return nullptr;
}

// The rig with a send, a VCA, Master and bus inserts and a fader lane on
// track 2, so the copy has something to take away.
model::Snapshot dressed(const Rig& r) {
    model::Snapshot s = r.doc->current();
    auto edit = std::make_shared<model::EditState>(*s.edit);
    const model::Id t2 = r.track_id(2);
    for (auto& t : edit->tracks) {
        if (t->id != t2) continue;
        auto copy = std::make_shared<model::TrackEdit>(*t);
        model::Send send;
        send.id = 7001;
        send.bus = r.bus;
        copy->sends.push_back(send);
        auto fader = std::make_shared<model::AutomationLane>();
        fader->param = model::AutomationParam::Volume;
        auto plugin = std::make_shared<model::AutomationLane>();
        plugin->param = model::AutomationParam::Plugin;
        plugin->insert = 7002;
        plugin->key = "gain";
        copy->automation = {fader, plugin};
        t = copy;
    }
    model::Vca vca;
    vca.id = 7003;
    vca.name = "All";
    vca.members = {r.track_id(0), t2};
    edit->vcas.push_back(vca);
    model::Insert master;
    master.id = 7004;
    master.active = true;
    edit->master_inserts.push_back(master);
    for (model::Bus& b : edit->buses) b.inserts.push_back(master);
    s.edit = edit;
    s.mix.bus.gain_db = -6.0f;
    return s;
}

int the_copy_is_the_track_before_its_fader() {
    Rig r;
    std::string err;
    CHECK_OK(make_rig(r, "bounce_prefader_t1", err), err);
    const model::Snapshot snap = dressed(r);
    const model::Id t0 = r.track_id(0), t2 = r.track_id(2);
    const model::Snapshot pre = bounce_prefader_snapshot(snap, t2);

    const model::TrackEdit* t = track_in(pre, t2);
    CHECK(t != nullptr && t->output == model::kMasterOutput && t->sends.empty());
    CHECK(t->automation.size() == 1 && t->automation[0]->param == model::AutomationParam::Plugin);
    const model::TrackMix* m = pre.mix.find(t2);
    CHECK(m != nullptr && m->solo && m->gain_db == 0.0f && m->pan == 0.0f && !m->mute);
    for (const model::TrackMix& other : pre.mix.tracks) CHECK(other.track == t2 || !other.solo);
    CHECK(pre.edit->master_inserts.empty() && pre.edit->master_automation.empty());
    CHECK(pre.mix.bus.gain_db == 0.0f);
    for (const model::Bus& b : pre.edit->buses) CHECK(b.inserts.empty());
    CHECK(pre.edit->vcas.size() == 1 && pre.edit->vcas[0].members == std::vector<model::Id>{t0});

    // The document is a value: what it held is still there.
    const model::TrackEdit* was = track_in(snap, t2);
    CHECK(was->output == r.bus && was->sends.size() == 1 && was->automation.size() == 2);
    CHECK(snap.edit->master_inserts.size() == 1 && snap.mix.bus.gain_db == -6.0f);
    CHECK(snap.mix.find(t2)->gain_db == -3.0f);

    // bounce_render_snapshot picks it only for tap=prefader.
    api::BounceOptions o;
    std::string why;
    CHECK(api::parse_bounce_argument("source=tracks:" + std::to_string(t2) + " tap=prefader", o, why));
    StemsPlan plan;
    CHECK_OK(bounce_source_plan(snap, o, plan, err), err);
    CHECK(track_in(bounce_render_snapshot(snap, o, plan), t2)->output == model::kMasterOutput);
    o.pre_fader = false;
    CHECK(track_in(bounce_render_snapshot(snap, o, plan), t2)->output == r.bus);
    return 0;
}

// before= (ADR-0389): the Master up to an insert, and nothing after it.
int the_master_before_an_insert() {
    Rig r;
    std::string err;
    CHECK_OK(make_rig(r, "bounce_before_t1", err), err);
    model::Snapshot snap = dressed(r);  // Master insert 7004, fader at -6 dB
    auto edit = std::make_shared<model::EditState>(*snap.edit);
    model::Insert console;
    console.id = 7005;
    console.slot = 1;
    edit->master_inserts.push_back(console);
    auto fader = std::make_shared<model::AutomationLane>();
    fader->param = model::AutomationParam::Volume;
    auto first = std::make_shared<model::AutomationLane>();
    first->param = model::AutomationParam::Plugin;
    first->insert = 7004;
    auto second = std::make_shared<model::AutomationLane>(*first);
    second->insert = 7005;
    edit->master_automation = {fader, first, second};
    snap.edit = edit;

    api::BounceOptions o;
    std::string why;
    CHECK(api::parse_bounce_argument("before=7005", o, why));
    StemsPlan plan;
    CHECK_OK(bounce_source_plan(snap, o, plan, err), err);
    const model::Snapshot cut = bounce_render_snapshot(snap, o, plan);
    CHECK(cut.edit->master_inserts.size() == 1 && cut.edit->master_inserts[0].id == 7004);
    CHECK(cut.edit->master_automation.size() == 1 && cut.edit->master_automation[0]->insert == 7004);
    CHECK(cut.mix.bus.gain_db == 0.0f);
    CHECK(cut.edit->tracks.size() == snap.edit->tracks.size());
    CHECK(snap.edit->master_inserts.size() == 2 && snap.mix.bus.gain_db == -6.0f);

    CHECK(api::parse_bounce_argument("before=99", o, why));
    CHECK(!bounce_source_plan(snap, o, plan, err) && err.find("no insert of the Master") != std::string::npos);
    return 0;
}

// Left channel over the tone the track plays, at the loudest sample.
double scale_of(const std::vector<float>& lr, int track) {
    double best = 0.0, ratio = 0.0;
    for (int64_t i = 0; i < kLength; ++i) {
        const double x = tone(track, i);
        if (std::fabs(x) > best) {
            best = std::fabs(x);
            ratio = lr[static_cast<std::size_t>(i) * 2] / x;
        }
    }
    return ratio;
}

int render_pre(const Rig& r, const model::Snapshot& snap, model::Id track, const std::string& name,
               std::vector<float>& out, std::string& err) {
    api::BounceOptions o;
    if (!api::parse_bounce_argument("source=tracks:" + std::to_string(track) + " tap=prefader", o, err)) return 1;
    o.file = api::BounceFile::Wav;
    o.format = api::BounceFormat::Float32;
    o.name = name;
    StemsPlan plan;
    if (!bounce_source_plan(snap, o, plan, err)) return 1;
    BounceHooks hooks;
    BounceResult res;
    if (!bounce_offline(bounce_render_snapshot(snap, o, plan), r.dir, o, hooks, res, err)) return 1;
    return read_stereo(r.dir + "/" + res.relative_path, out) ? 0 : 1;
}

int the_render_ignores_fader_pan_and_bus() {
    Rig r;
    std::string err;
    CHECK_OK(make_rig(r, "bounce_prefader_t2", err), err);
    const model::Snapshot snap = r.doc->current();
    const model::Id t0 = r.track_id(0), t2 = r.track_id(2);

    // Track 0: on the Master at 0 dB, panned left. Track 2: through the bus
    // at -4.5 dB, its own fader at -3 dB, panned. Pre-fader, both are their
    // own tone at one scale, centred.
    std::vector<float> a, b;
    CHECK_OK(render_pre(r, snap, t0, "Pre0", a, err) == 0, err);
    CHECK_OK(render_pre(r, snap, t2, "Pre2", b, err) == 0, err);
    const double sa = scale_of(a, 0), sb = scale_of(b, 2);
    CHECK(sa > 0.5 && std::fabs(sa - sb) < 1e-4);
    for (int64_t i = 0; i < kLength; ++i) {
        const std::size_t k = static_cast<std::size_t>(i) * 2;
        CHECK(std::fabs(a[k] - a[k + 1]) < 1e-6 && std::fabs(b[k] - b[k + 1]) < 1e-6);
    }

    // A fader pulled down changes nothing before it.
    model::Snapshot quieter = snap;
    for (model::TrackMix& m : quieter.mix.tracks)
        if (m.track == t2) m.gain_db = -20.0f;
    std::vector<float> c;
    CHECK_OK(render_pre(r, quieter, t2, "Pre2q", c, err) == 0, err);
    CHECK(worst_difference(b, c) < 1e-6);

    // Not a null test: the post-fader source is quieter than the pre-fader one.
    std::vector<float> post;
    api::BounceOptions o;
    std::string why;
    CHECK(api::parse_bounce_argument("source=tracks:" + std::to_string(t2), o, why));
    o.file = api::BounceFile::Wav;
    o.format = api::BounceFormat::Float32;
    o.name = "Post2";
    StemsPlan plan;
    CHECK_OK(bounce_source_plan(snap, o, plan, err), err);
    BounceHooks hooks;
    BounceResult res;
    CHECK_OK(bounce_offline(bounce_render_snapshot(snap, o, plan), r.dir, o, hooks, res, err), err);
    CHECK(read_stereo(r.dir + "/" + res.relative_path, post));
    CHECK(worst_difference(post, b) > 0.01);
    return 0;
}

}  // namespace

int main() {
    if (the_copy_is_the_track_before_its_fader() != 0) return 1;
    if (the_master_before_an_insert() != 0) return 1;
    if (the_render_ignores_fader_pan_and_bus() != 0) return 1;
    std::puts("bounce_prefader: ok");
    return 0;
}
