// SPDX-License-Identifier: GPL-3.0-or-later
// The mix half of the AAF import on hand-built documents: fader, pan, mute,
// solo, their automation, clip gain lines, curves, stereo and missing media.
// No libaaf and no file.
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "aaf_map.h"
#include "aaf_mix.h"

using namespace sonora::interchange;
namespace model = sonora::model;

static int fails = 0;
#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++fails;                                                \
        }                                                           \
    } while (0)

namespace {

const std::string kMob(64, 'a');
const std::string kMobB(64, 'b');

AafMob source_mob(const std::string& id, const std::string& file, int channels = 1) {
    AafMob m;
    m.mob_id = id;
    m.name = file;
    m.is_source = true;
    m.media_path = "Audio Files/" + file;
    m.channels = channels;
    return m;
}

AafSourceClip clip(std::int64_t start, std::int64_t length, const std::string& id = kMob) {
    AafSourceClip c;
    c.mob_id = id;
    c.start = start;
    c.length = length;
    return c;
}

AafDocument doc_with(AafSlot slot, std::vector<AafMob> sources = {source_mob(kMob, "kick.wav")}) {
    AafDocument d;
    for (AafMob& s : sources) d.mobs.push_back(std::move(s));
    AafMob comp;
    comp.name = "Mix";
    slot.name = "Kick";
    slot.edit_rate = {48000, 1};
    comp.slots.push_back(std::move(slot));
    d.mobs.push_back(std::move(comp));
    return d;
}

bool run(const AafDocument& d, model::Snapshot& s, ConversionReport& r, std::string& e,
         const AafMapOptions& o = {}) {
    return map_aaf(d, 48000, s, r, e, o);
}

bool near(double a, double b) { return std::fabs(a - b) < 1e-3; }

bool mentions(const std::vector<std::string>& lines, const std::string& what) {
    for (const std::string& l : lines)
        if (l.find(what) != std::string::npos) return true;
    return false;
}

void test_constant_strip() {
    AafSlot slot;
    slot.clips = {clip(0, 48000)};
    slot.gain_db = -6.0;
    slot.pan = 0.25;
    slot.mute = true;
    slot.solo = true;
    model::Snapshot s;
    ConversionReport r;
    std::string e;
    CHECK(run(doc_with(slot), s, r, e));
    const model::TrackMix& tm = s.mix.tracks[0];
    CHECK(near(tm.gain_db, -6.0));
    CHECK(near(tm.pan, -0.5));
    CHECK(tm.mute && tm.solo);
    CHECK(s.edit->tracks[0]->automation.empty());
}

void test_fader_and_pan_automation() {
    AafSlot slot;
    slot.clips = {clip(0, 48000)};
    AafEnvelope vol;
    vol.points = {{0.0, 1.0}, {0.5, 0.5}, {1.0, 0.0}};
    slot.gain_envelope = vol;
    AafEnvelope pan;
    pan.points = {{0.0, 0.0}, {1.0, 1.0}};
    slot.pan_envelope = pan;
    model::Snapshot s;
    ConversionReport r;
    std::string e;
    CHECK(run(doc_with(slot), s, r, e));
    const model::TrackEdit& t = *s.edit->tracks[0];
    CHECK(t.automation.size() == 2);
    const model::AutomationLane* v = t.lane(model::AutomationParam::Volume);
    const model::AutomationLane* p = t.lane(model::AutomationParam::Pan);
    CHECK(v && v->points.size() == 3);
    if (v && v->points.size() == 3) {
        CHECK(v->points[1].at == 24000 && near(v->points[1].value, -6.0206));
        CHECK(v->points[2].at == 48000 && v->points[2].value == model::kMinGainDb);
    }
    CHECK(p && p->points.size() == 2 && near(p->points[0].value, -1.0) &&
          near(p->points[1].value, 1.0));
    // The static fader and pan are the first values.
    CHECK(near(s.mix.tracks[0].gain_db, 0.0) && near(s.mix.tracks[0].pan, -1.0));
    CHECK(mentions(r.approximated, "interpolated in dB"));
    CHECK(mentions(r.approximated, "clamped"));
}

void test_step_automation_is_held() {
    AafSlot slot;
    slot.clips = {clip(0, 48000)};
    AafEnvelope vol;
    vol.curve = AafCurve::Constant;
    vol.points = {{0.0, 1.0}, {0.5, 0.5}};
    slot.gain_envelope = vol;
    model::Snapshot s;
    ConversionReport r;
    std::string e;
    CHECK(run(doc_with(slot), s, r, e));
    const model::AutomationLane* v = s.edit->tracks[0]->lane(model::AutomationParam::Volume);
    CHECK(v && v->points.size() == 3);
    if (v && v->points.size() == 3) {
        CHECK(v->points[1].at == 24000 && v->points[1].value == v->points[0].value);
        CHECK(v->points[2].at == 24000 && v->points[2].value < v->points[1].value);
    }
}

void test_clip_gain_line_and_mute() {
    AafSourceClip c = clip(1000, 48000);
    c.gain_db = -3.0;
    c.mute = true;
    AafEnvelope env;
    env.points = {{0.0, 1.0}, {0.5, 2.0}, {1.0, 1.0}};
    c.gain_envelope = env;
    AafSlot slot;
    slot.clips = {c};
    model::Snapshot s;
    ConversionReport r;
    std::string e;
    CHECK(run(doc_with(slot), s, r, e));
    const model::Region& reg = s.edit->tracks[0]->playlists[0]->regions[0];
    CHECK(near(reg.gain_db, -3.0) && reg.mute);
    CHECK(reg.gain_line.size() == 3);
    if (reg.gain_line.size() == 3) {
        // Source frames: the region's own offset plus the position in it.
        CHECK(reg.gain_line[0].at == 1000 && reg.gain_line[1].at == 25000 &&
              reg.gain_line[2].at == 49000);
        CHECK(near(reg.gain_line[1].db, 6.0206));
    }
}

void test_silent_clip_gain_is_clamped_not_unity() {
    AafEnvelope env;
    env.points = {{0.0, 0.0}, {1.0, 0.0}};
    ConversionReport r;
    const auto line = aaf_detail::clip_gain_line(env, 0, 1000, "clip", r);
    CHECK(line.size() == 2 && line[0].db == model::kMinGainDb);
    CHECK(mentions(r.approximated, "clamped"));
}

void test_gain_line_thinned_and_merged() {
    AafEnvelope env;
    for (int i = 0; i <= 1000; ++i) env.points.push_back({i / 1000.0, 1.0});
    ConversionReport r;
    const auto line = aaf_detail::clip_gain_line(env, 0, 100000, "clip", r);
    CHECK(line.size() == model::kMaxGainPoints);
    CHECK(model::gain_line_problem(line).empty());
    CHECK(mentions(r.approximated, "thinned"));
    AafEnvelope tight;
    tight.points = {{0.0, 1.0}, {0.0001, 2.0}, {1.0, 1.0}};
    ConversionReport r2;
    const auto l2 = aaf_detail::clip_gain_line(tight, 0, 100, "clip", r2);
    CHECK(l2.size() == 2 && mentions(r2.approximated, "one frame"));
}

void test_fade_and_crossfade_curves() {
    AafSourceClip a = clip(0, 48000), b = clip(48000, 48000);
    a.fade_in = AafFade{100, AafCurve::Power};
    b.fade_out = AafFade{200, AafCurve::BSpline};
    AafTransition t;
    t.length = 200;
    t.cut_point = 100;
    t.curve = AafCurve::Linear;
    AafSlot slot;
    slot.clips = {a, t, b};
    model::Snapshot s;
    ConversionReport r;
    std::string e;
    CHECK(run(doc_with(slot), s, r, e));
    const model::Playlist& pl = *s.edit->tracks[0]->playlists[0];
    CHECK(pl.regions.size() == 2);
    CHECK(pl.regions[0].fade_in.shape == model::FadeShape::EqualPower);
    CHECK(pl.regions[1].fade_out.shape == model::FadeShape::SCurve);
    CHECK(pl.crossfades.size() == 1 && pl.crossfades[0].shape == model::FadeShape::Linear);
    CHECK(mentions(r.approximated, "S-curve"));
}

void test_stereo_one_file_and_two_files() {
    AafSourceClip a = clip(0, 48000, kMob);
    a.channel_sources = {{kMob, 0}, {kMob, 1}};
    AafSlot slot;
    slot.channels = 2;
    slot.clips = {a};
    model::Snapshot s;
    ConversionReport r;
    std::string e;
    CHECK(run(doc_with(slot, {source_mob(kMob, "st.wav", 2)}), s, r, e));
    CHECK(s.edit->tracks[0]->channels == 2 && s.mix.tracks[0].input.size() == 2);
    const model::Region& one = s.edit->tracks[0]->playlists[0]->regions[0];
    CHECK(one.channels.size() == 2 && one.channels[0].source == one.channels[1].source);
    CHECK(one.channels[0].channel == 0 && one.channels[1].channel == 1);

    AafSourceClip m = clip(0, 48000, kMob);
    m.channel_sources = {{kMob, 0}, {kMobB, 0}};
    AafSlot slot2;
    slot2.channels = 2;
    slot2.clips = {m};
    model::Snapshot s2;
    ConversionReport r2;
    CHECK(run(doc_with(slot2, {source_mob(kMob, "l.wav"), source_mob(kMobB, "r.wav")}), s2, r2, e));
    const model::Region& two = s2.edit->tracks[0]->playlists[0]->regions[0];
    CHECK(two.channels.size() == 2 && two.channels[0].source != two.channels[1].source);
    CHECK(r2.approximated.empty());
}

void test_mono_clip_on_stereo_track_is_said() {
    AafSlot slot;
    slot.channels = 2;
    slot.clips = {clip(0, 48000)};
    model::Snapshot s;
    ConversionReport r;
    std::string e;
    CHECK(run(doc_with(slot), s, r, e));
    CHECK(s.edit->tracks[0]->channels == 2);
    CHECK(mentions(r.approximated, "last source channel is repeated"));
}

void test_missing_media_is_skipped_and_reported() {
    AafSlot slot;
    slot.clips = {clip(0, 48000, kMob), clip(48000, 48000, kMobB), clip(96000, 48000, kMobB)};
    AafMapOptions o;
    std::vector<std::string> missing;
    o.missing = &missing;
    o.media_present = [](const std::string& path) { return path.find("r.wav") == std::string::npos; };
    model::Snapshot s;
    ConversionReport r;
    std::string e;
    CHECK(run(doc_with(slot, {source_mob(kMob, "l.wav"), source_mob(kMobB, "r.wav")}), s, r, e, o));
    CHECK(s.edit->tracks[0]->playlists[0]->regions.size() == 1);
    CHECK(s.sources->sources.size() == 1);
    CHECK(missing.size() == 1 && missing[0] == "r.wav");
    CHECK(mentions(r.dropped, "Missing audio: r.wav (2 clips skipped)"));
    CHECK(!mentions(r.dropped, "not in the file"));
}

void test_nothing_missing_without_a_probe() {
    AafSlot slot;
    slot.clips = {clip(0, 48000)};
    model::Snapshot s;
    ConversionReport r;
    std::string e;
    CHECK(run(doc_with(slot), s, r, e));
    CHECK(!mentions(r.dropped, "Missing audio"));
}

}  // namespace

int main() {
    test_constant_strip();
    test_fader_and_pan_automation();
    test_step_automation_is_held();
    test_clip_gain_line_and_mute();
    test_silent_clip_gain_is_clamped_not_unity();
    test_gain_line_thinned_and_merged();
    test_fade_and_crossfade_curves();
    test_stereo_one_file_and_two_files();
    test_mono_clip_on_stereo_track_is_said();
    test_missing_media_is_skipped_and_reported();
    test_nothing_missing_without_a_probe();
    if (fails) std::printf("%d failure(s)\n", fails);
    return fails ? 1 : 0;
}
