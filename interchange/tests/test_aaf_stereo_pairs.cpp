// SPDX-License-Identifier: GPL-3.0-or-later
// Pro Tools writes a stereo track as two mono slots. The mapper folds them
// into one 2-channel track; hand-built documents, no libaaf, no file.
#include <cstdint>
#include <cstdio>
#include <string>

#include "aaf_map.h"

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

const std::string kL(64, 'a');
const std::string kR(64, 'b');

AafMob source_mob(const std::string& id, const std::string& file) {
    AafMob m;
    m.mob_id = id;
    m.name = file;
    m.is_source = true;
    m.media_path = "Audio Files/" + file;
    m.channels = 1;
    return m;
}

AafSourceClip clip(std::int64_t start, std::int64_t length, const std::string& id) {
    AafSourceClip c;
    c.mob_id = id;
    c.start = start;
    c.length = length;
    return c;
}

AafSlot slot(const std::string& name, const std::string& id) {
    AafSlot s;
    s.name = name;
    s.edit_rate = {48000, 1};
    s.channels = 1;
    s.clips = {clip(0, 48000, id), AafFiller{4800}, clip(48000, 24000, id)};
    return s;
}

AafDocument doc_of(std::vector<AafSlot> slots) {
    AafDocument d;
    d.mobs.push_back(source_mob(kL, "g.L.wav"));
    d.mobs.push_back(source_mob(kR, "g.R.wav"));
    AafMob comp;
    comp.name = "Session";
    comp.slots = std::move(slots);
    d.mobs.push_back(std::move(comp));
    return d;
}

bool run(const AafDocument& d, model::Snapshot& s, ConversionReport& r) {
    std::string e;
    return map_aaf(d, 48000, s, r, e);
}

bool mentions(const std::vector<std::string>& lines, const std::string& what) {
    for (const std::string& l : lines)
        if (l.find(what) != std::string::npos) return true;
    return false;
}

void test_same_name_pair_becomes_one_stereo_track() {
    AafSlot l = slot("guia", kL), r = slot("guia", kR);
    l.gain_db = -3.0;
    model::Snapshot s;
    ConversionReport rep;
    CHECK(run(doc_of({l, r}), s, rep));
    CHECK(s.edit->tracks.size() == 1);
    const model::TrackEdit& t = *s.edit->tracks[0];
    CHECK(t.name == "guia" && t.channels == 2);
    CHECK(s.mix.tracks.size() == 1 && s.mix.tracks[0].input.size() == 2);
    const model::Playlist& pl = *t.playlists[0];
    CHECK(pl.regions.size() == 2);
    for (const model::Region& g : pl.regions) {
        CHECK(g.channels.size() == 2 && g.channels[0].source != g.channels[1].source);
    }
    // The left side's fader is kept; the right side had none and it is said.
    CHECK(mentions(rep.approximated, "folded into one"));
    CHECK(mentions(rep.approximated, "fader"));
}

void test_dot_l_dot_r_pair_takes_the_stem() {
    AafSlot l = slot("Teclado.L", kL), r = slot("Teclado.R", kR);
    l.pan = 0.0;
    r.pan = 1.0;
    model::Snapshot s;
    ConversionReport rep;
    CHECK(run(doc_of({l, r}), s, rep));
    CHECK(s.edit->tracks.size() == 1 && s.edit->tracks[0]->name == "Teclado");
    // Hard left and hard right is the pair itself, not a difference to report.
    CHECK(!mentions(rep.approximated, "pan"));
    CHECK(s.mix.tracks[0].pan > -0.001f && s.mix.tracks[0].pan < 0.001f);
}

void test_not_a_pair_stays_two_tracks() {
    model::Snapshot s;
    ConversionReport rep;
    // Both left.
    CHECK(run(doc_of({slot("Guit L", kL), slot("Guit L 2", kR)}), s, rep));
    CHECK(s.edit->tracks.size() == 2 && s.edit->tracks[0]->channels == 1);
    // Same name, different layout (a clip shorter on the right).
    AafSlot r = slot("OVERS", kR);
    std::get<AafSourceClip>(r.clips[2]).length = 100;
    model::Snapshot s2;
    ConversionReport rep2;
    CHECK(run(doc_of({slot("OVERS", kL), r}), s2, rep2));
    CHECK(s2.edit->tracks.size() == 2);
    // Same name over the same file: a duplicate, not a pair.
    model::Snapshot s3;
    ConversionReport rep3;
    CHECK(run(doc_of({slot("X", kL), slot("X", kL)}), s3, rep3));
    CHECK(s3.edit->tracks.size() == 2);
}

void test_pairs_and_mono_tracks_mix_in_order() {
    model::Snapshot s;
    ConversionReport rep;
    CHECK(run(doc_of({slot("Bass", kL), slot("Mix", kL), slot("Mix", kR), slot("Vox", kR)}), s,
              rep));
    CHECK(s.edit->tracks.size() == 3);
    CHECK(s.edit->tracks[0]->name == "Bass" && s.edit->tracks[0]->channels == 1);
    CHECK(s.edit->tracks[1]->name == "Mix" && s.edit->tracks[1]->channels == 2);
    CHECK(s.edit->tracks[2]->name == "Vox" && s.edit->tracks[2]->channels == 1);
}

void test_marker_forms_and_edge_tolerance() {
    const char* lefts[] = {"Guit L", "X.L", "X L", "XL", "Teclado distL.L"};
    const char* rights[] = {"Guit R", "X.R", "X R", "XR", "Teclado Disto R.R"};
    for (int i = 0; i < 5; ++i) {
        AafSlot l = slot(lefts[i], kL), r = slot(rights[i], kR);
        // The right side's first clip is 6 units longer and its source starts
        // 6 earlier: edges 6 apart, audio not misplaced.
        std::get<AafSourceClip>(r.clips[0]).length += 6;
        std::get<AafFiller>(r.clips[1]).length -= 6;
        model::Snapshot s;
        ConversionReport rep;
        CHECK(run(doc_of({l, r}), s, rep));
        CHECK(s.edit->tracks.size() == 1 && s.edit->tracks[0]->channels == 2);
        CHECK(mentions(rep.approximated, "up to 6 edit units"));
    }
    // 100 units apart is not a pair.
    AafSlot l = slot("Guit L", kL), r = slot("Guit R", kR);
    std::get<AafSourceClip>(r.clips[0]).length += 100;
    std::get<AafFiller>(r.clips[1]).length -= 100;
    model::Snapshot s;
    ConversionReport rep;
    CHECK(run(doc_of({l, r}), s, rep));
    CHECK(s.edit->tracks.size() == 2 && mentions(rep.approximated, "look like a stereo pair"));
}

// A track sits between the two sides (cause 1: only the neighbour was tried).
void test_partner_not_adjacent() {
    AafSlot l = slot("Over L", kL), r = slot("Over R", kR), other = slot("Kick", kL);
    model::Snapshot s;
    ConversionReport rep;
    CHECK(run(doc_of({l, other, r}), s, rep));
    CHECK(s.edit->tracks.size() == 2);
    CHECK(s.edit->tracks[0]->name == "Over" && s.edit->tracks[0]->channels == 2);
    CHECK(s.edit->tracks[1]->name == "Kick" && s.edit->tracks[1]->channels == 1);
}

// The right side is listed before the left.
void test_right_first() {
    AafSlot l = slot("Teclado L", kL), r = slot("Teclado R", kR);
    model::Snapshot s;
    ConversionReport rep;
    CHECK(run(doc_of({r, l}), s, rep));
    CHECK(s.edit->tracks.size() == 1);
    CHECK(s.edit->tracks[0]->name == "Teclado" && s.edit->tracks[0]->channels == 2);
}

// Cause 2: a 12-sample filler leads the right side only, so the component
// counts differ although the clips line up within the tolerance.
void test_leading_filler_on_one_side() {
    AafSlot l = slot("Over L", kL), r = slot("Over R", kR);
    r.clips.insert(r.clips.begin(), AafFiller{12});
    std::get<AafFiller>(r.clips[2]).length -= 12;
    model::Snapshot s;
    ConversionReport rep;
    CHECK(run(doc_of({l, r}), s, rep));
    CHECK(s.edit->tracks.size() == 1 && s.edit->tracks[0]->channels == 2);
    CHECK(s.edit->tracks[0]->playlists[0]->regions.size() == 2);
}

// Cause 3: the tolerance is in samples. At a 96000 edit rate on a 44100 session
// 70 units are 32.2 samples; the old integer division gave a 69-unit tolerance.
void test_tolerance_converts_in_samples() {
    auto at96k = [](const std::string& name, const std::string& id, std::int64_t extra) {
        AafSlot s = slot(name, id);
        s.edit_rate = {96000, 1};
        s.clips = {clip(0, 96000 + extra, id), AafFiller{9600 - extra}, clip(96000, 48000, id)};
        return s;
    };
    AafSlot l = at96k("Over L", kL, 0), r = at96k("Over R", kR, 70);
    model::Snapshot s;
    ConversionReport rep;
    std::string e;
    CHECK(map_aaf(doc_of({l, r}), 44100, s, rep, e));
    CHECK(s.edit->tracks.size() == 1 && s.edit->tracks[0]->channels == 2);
}

}  // namespace

int main() {
    test_marker_forms_and_edge_tolerance();
    test_same_name_pair_becomes_one_stereo_track();
    test_dot_l_dot_r_pair_takes_the_stem();
    test_not_a_pair_stays_two_tracks();
    test_pairs_and_mono_tracks_mix_in_order();
    test_partner_not_adjacent();
    test_right_first();
    test_leading_filler_on_one_side();
    test_tolerance_converts_in_samples();
    if (fails == 0) std::printf("aaf_stereo_pairs: ok\n");
    return fails == 0 ? 0 : 1;
}
