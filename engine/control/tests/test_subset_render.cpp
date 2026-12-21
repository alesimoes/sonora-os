// SPDX-License-Identifier: GPL-3.0-or-later
//
// The subset and solo render copies (subset_render.h) played by the offline
// bounce on a real session: the rig's three tracks, the third out on the
// Drums bus, plus a Room bus the first two send to (shared) and a Par bus
// only the first sends to (its own parallel path). Every track selected,
// sends in, is the full mix bit for bit, so the subset path changes nothing
// a normal bounce renders; a solo with its sends is mix.bounce's
// source=tracks file bit for bit; the room and the sends leave as asked.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "bounce_source_rig.h"
#include "sonora/bounce.h"
#include "sonora/bounce_source.h"
#include "sonora/subset_render.h"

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

struct Buses {
    model::Id room = 0;
    model::Id par = 0;
};

bool add_bus(Rig& r, const std::string& name, model::Id& id, std::string& err) {
    model::AddBus b;
    b.bus = r.doc->current().next_id;
    b.name = name;
    if (!apply(r, b, err)) return false;
    id = b.bus;
    return true;
}

bool add_send(Rig& r, model::Id strip, uint8_t slot, model::Id bus, float level_db, std::string& err) {
    model::AddSend s;
    s.strip = strip;
    s.send = r.doc->current().next_id;
    s.slot = slot;
    s.bus = bus;
    s.mix.level_db = level_db;
    return apply(r, s, err);
}

bool make_sends_rig(Rig& r, const std::string& dir, Buses& b, std::string& err) {
    if (!make_rig(r, dir, err)) return false;
    if (!add_bus(r, "Room", b.room, err) || !add_bus(r, "Par", b.par, err)) return false;
    return add_send(r, r.track_id(0), 0, b.room, -3.0f, err) &&
           add_send(r, r.track_id(1), 0, b.room, -6.0f, err) &&
           add_send(r, r.track_id(0), 1, b.par, -2.0f, err);
}

bool bounce(const Rig& r, const model::Snapshot& snap, const std::string& arg,
            const std::string& name, std::vector<float>& out, std::string& err) {
    api::BounceOptions o;
    if (!api::parse_bounce_argument(arg, o, err)) return false;
    o.file = api::BounceFile::Wav;
    o.format = api::BounceFormat::Float32;
    o.name = name;
    BounceHooks hooks;
    BounceResult res;
    if (!bounce_offline(snap, r.dir, o, hooks, res, err)) return false;
    return read_stereo(r.dir + "/" + res.relative_path, out);
}

bool render(const Rig& r, const SubsetRequest& q, const std::string& name, std::vector<float>& out,
            std::string& err) {
    model::Snapshot snap;
    if (!subset_render_snapshot(r.doc->current(), q, snap, err)) return false;
    return bounce(r, snap, "source=main", name, out, err);
}

std::string trk(const Rig& r, int t) { return "trk:" + std::to_string(r.track_id(t)); }

SubsetRequest subset(std::vector<std::string> strips, SubsetSends sends) {
    SubsetRequest q;
    q.strips = std::move(strips);
    q.sends = sends;
    return q;
}

double peak(const std::vector<float>& v) {
    double p = 0.0;
    for (const float x : v) p = std::max(p, std::fabs(static_cast<double>(x)));
    return p;
}

int strip_refs_parse_strictly() {
    model::Id id = 0;
    bool bus = false;
    CHECK(parse_strip_ref("trk:12", id, bus) && id == 12 && !bus);
    CHECK(parse_strip_ref("bus:3", id, bus) && id == 3 && bus);
    for (const char* bad : {"trk:", "trk:0", "trk:-1", "trk:1x", "12", "bus: 3", "vca:1", "trk:99999999999999999999"}) {
        CHECK(!parse_strip_ref(bad, id, bus));
    }
    return 0;
}

int everything_selected_is_the_mix_bit_for_bit() {
    Rig r;
    Buses b;
    std::string err;
    CHECK_OK(make_sends_rig(r, "subset_render_t1", b, err), err);
    std::vector<float> mix, all;
    CHECK_OK(bounce(r, r.doc->current(), "source=main", "Mix", mix, err), err);
    CHECK(peak(mix) > 0.05);
    CHECK_OK(render(r, subset({trk(r, 0), trk(r, 1), trk(r, 2)}, SubsetSends::Include), "All", all, err),
             err);
    CHECK(mix == all);
    // The order named, a bus naming a track already named: the same render.
    CHECK_OK(render(r, subset({"bus:" + std::to_string(r.bus), trk(r, 1), trk(r, 0), trk(r, 2)},
                            SubsetSends::Include),
                    "Again", all, err),
             err);
    CHECK(mix == all);
    return 0;
}

int a_solo_with_its_room_is_the_tracks_source_and_without_it_is_less() {
    Rig r;
    Buses b;
    std::string err;
    CHECK_OK(make_sends_rig(r, "subset_render_t2", b, err), err);
    const model::Snapshot snap = r.doc->current();
    const model::Id t0 = r.track_id(0);

    api::BounceOptions o;
    CHECK_OK(api::parse_bounce_argument("source=tracks:" + std::to_string(t0), o, err), err);
    StemsPlan plan;
    CHECK_OK(bounce_source_plan(snap, o, plan, err), err);
    std::vector<float> source, with_room, private_only, dry;
    CHECK_OK(bounce(r, bounce_render_snapshot(snap, o, plan), "source=main", "Source", source, err), err);
    CHECK_OK(render(r, solo_request(trk(r, 0), true), "WithRoom", with_room, err), err);
    CHECK(source == with_room);

    CHECK_OK(render(r, solo_request(trk(r, 0), false), "Private", private_only, err), err);
    CHECK_OK(render(r, subset({trk(r, 0)}, SubsetSends::Exclude), "Dry", dry, err), err);
    CHECK(worst_difference(with_room, private_only) > 1e-3);   // the room left
    CHECK(worst_difference(private_only, dry) > 1e-3);         // Par stayed
    CHECK(peak(dry) > 0.01);

    // The copies say why: Room's send muted, Par's kept, the document untouched.
    model::Snapshot copy;
    CHECK_OK(subset_render_snapshot(snap, solo_request(trk(r, 0), false), copy, err), err);
    const model::TrackEdit* t = stems_find_track(snap, t0);
    CHECK(t != nullptr && t->sends.size() == 2);
    for (const model::Send& s : t->sends) {
        const model::SendMix* m = copy.mix.find_send(s.id);
        CHECK(m != nullptr && m->mute == (s.bus == b.room));
        const model::SendMix* live = snap.mix.find_send(s.id);
        CHECK(live == nullptr || !live->mute);
    }
    return 0;
}

int sends_excluded_change_nothing_on_a_track_without_them() {
    Rig r;
    Buses b;
    std::string err;
    CHECK_OK(make_sends_rig(r, "subset_render_t3", b, err), err);
    std::vector<float> in, out, by_bus;
    CHECK_OK(render(r, subset({trk(r, 2)}, SubsetSends::Include), "In", in, err), err);
    CHECK_OK(render(r, subset({trk(r, 2)}, SubsetSends::Exclude), "Out", out, err), err);
    CHECK(in == out && peak(in) > 0.01);
    // The Drums bus selects the track out on it.
    CHECK_OK(render(r, subset({"bus:" + std::to_string(r.bus)}, SubsetSends::Include), "Bus", by_bus, err),
             err);
    CHECK(in == by_bus);
    return 0;
}

int a_muted_strip_plays_when_its_mute_is_ignored() {
    Rig r;
    Buses b;
    std::string err;
    CHECK_OK(make_sends_rig(r, "subset_render_t4", b, err), err);
    std::vector<float> open, muted;
    CHECK_OK(render(r, subset({trk(r, 1)}, SubsetSends::Include), "Open", open, err), err);
    model::SetMix m;
    m.mix = *r.doc->current().mix.find(r.track_id(1));
    m.mix.mute = true;
    CHECK_OK(apply(r, m, err), err);
    CHECK_OK(render(r, subset({trk(r, 1)}, SubsetSends::Include), "Muted", muted, err), err);
    CHECK(open == muted);
    SubsetRequest respect = subset({trk(r, 1)}, SubsetSends::Include);
    respect.ignore_mute = false;
    model::Snapshot copy;
    CHECK(!subset_render_snapshot(r.doc->current(), respect, copy, err) &&
          err.find("muted") != std::string::npos);
    return 0;
}

int bad_selections_and_ranges_are_refused() {
    Rig r;
    Buses b;
    std::string err;
    CHECK_OK(make_sends_rig(r, "subset_render_t5", b, err), err);
    const model::Snapshot snap = r.doc->current();
    model::Snapshot copy;
    CHECK(!subset_render_snapshot(snap, subset({}, SubsetSends::Include), copy, err));
    CHECK(!subset_render_snapshot(snap, subset({"trk:4242"}, SubsetSends::Include), copy, err));
    CHECK(!subset_render_snapshot(snap, subset({"bus:4242"}, SubsetSends::Include), copy, err));
    // Room has sends into it but no track goes out on it.
    CHECK(!subset_render_snapshot(snap, subset({"bus:" + std::to_string(b.room)}, SubsetSends::Include),
                                  copy, err));
    model::Frames s = 0, e = 0;
    CHECK(subset_range_frames(snap, 0.25, 0.5, s, e, err) && s == 12000 && e == 24000);
    CHECK(!subset_range_frames(snap, 0.5, 0.5, s, e, err));
    CHECK(!subset_range_frames(snap, -1.0, 0.5, s, e, err));
    CHECK(!subset_range_frames(snap, 0.0, std::nan(""), s, e, err));
    return 0;
}

}  // namespace

int main() {
    if (strip_refs_parse_strictly() != 0) return 1;
    if (everything_selected_is_the_mix_bit_for_bit() != 0) return 1;
    if (a_solo_with_its_room_is_the_tracks_source_and_without_it_is_less() != 0) return 1;
    if (sends_excluded_change_nothing_on_a_track_without_them() != 0) return 1;
    if (a_muted_strip_plays_when_its_mute_is_ignored() != 0) return 1;
    if (bad_selections_and_ranges_are_refused() != 0) return 1;
    std::puts("subset_render: ok");
    return 0;
}
