// SPDX-License-Identifier: GPL-3.0-or-later
//
// Session format 36 (ADR-0373): a Volume lane is an offset on the fader.
// An older file's absolute Volume lane, with its VolumeTrim lane summed in,
// becomes the offset lane that plays the same level at every frame (random
// lanes, faders and trims, within 1e-4 dB); a fader at -inf under a lane is
// raised to the lane's loudest point, the one change a held repair reports;
// a file at 35 loads migrated and re-saves at 36, which loads unchanged; a
// file at 36 with a volume_trim lane, and a new VolumeTrim EditAutomation,
// are refused.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>

#include "model_test.h"
#include "sonora/model/automation_migrate_36.h"
#include "sonora/model/session_file.h"

using namespace model_test;

namespace {

// The lane at t as the engine plays it: held at the ends, linear between,
// a step's second point from its frame.
double played(const std::vector<AutomationPoint>& p, Frames t, double none) {
    if (p.empty()) return none;
    if (t < p.front().at) return p.front().value;
    if (t >= p.back().at) return p.back().value;
    std::size_t i = 0;
    while (i + 1 < p.size() && p[i + 1].at <= t) ++i;
    const AutomationPoint& a = p[i];
    const AutomationPoint& b = p[i + 1];
    const double x = static_cast<double>(t - a.at) / static_cast<double>(b.at - a.at);
    return a.value + x * (static_cast<double>(b.value) - a.value);
}

struct Rand {
    std::uint64_t s;
    std::uint32_t next() {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<std::uint32_t>(s >> 33);
    }
    float in(float lo, float hi) {
        return lo + (hi - lo) * static_cast<float>(next() % 1000001) / 1000000.0f;
    }
};

std::vector<AutomationPoint> random_lane(Rand& r, float lo, float hi) {
    std::vector<AutomationPoint> out;
    const int n = 1 + static_cast<int>(r.next() % 12);
    Frames at = static_cast<Frames>(r.next() % 3000);
    for (int i = 0; i < n; ++i) {
        out.push_back({at, r.in(lo, hi)});
        // Now and then a step: two points at one frame.
        if (r.next() % 5 == 0) out.push_back({at, r.in(lo, hi)});
        at += 1 + static_cast<Frames>(r.next() % 4000);
    }
    return out;
}

int test_migration_is_exact() {
    Rand r{12345};
    double worst = 0.0;
    for (int trial = 0; trial < 400; ++trial) {
        const float fader = r.in(-60.0f, 12.0f);
        AutomationLane vol;
        AutomationLane trim;
        vol.param = AutomationParam::Volume;
        trim.param = AutomationParam::VolumeTrim;
        const int kind = trial % 3;   // volume only, trim only, both
        if (kind != 1) vol.points = random_lane(r, -80.0f, 12.0f);
        if (kind != 0) trim.points = random_lane(r, kMinTrimDb, kMaxTrimDb);
        const std::vector<AutomationPoint> off =
            volume_offset_points(kind != 1 ? &vol : nullptr, kind != 0 ? &trim : nullptr, fader);
        CHECK(!off.empty());
        for (std::size_t i = 1; i < off.size(); ++i) {
            CHECK(off[i].at >= off[i - 1].at);
            CHECK(i < 2 || off[i].at != off[i - 2].at);
        }
        const Frames end = std::max(vol.points.empty() ? 0 : vol.points.back().at,
                                    trim.points.empty() ? 0 : trim.points.back().at) + 200;
        for (Frames t = 0; t < end; t += 32) {
            const double old = played(vol.points, t, fader) + played(trim.points, t, 0.0);
            const double now = static_cast<double>(fader) + played(off, t, 0.0);
            worst = std::max(worst, std::fabs(old - now));
        }
    }
    if (worst >= 1e-4) std::fprintf(stderr, "  worst error %.7f dB\n", worst);
    CHECK(worst < 1e-4);
    return 0;
}

std::shared_ptr<const AutomationLane> lane_of(AutomationParam p, std::vector<AutomationPoint> pts) {
    auto l = std::make_shared<AutomationLane>();
    l->param = p;
    l->points = std::move(pts);
    return l;
}

int test_a_fader_at_minus_inf_is_raised() {
    AutomationLanes lanes{lane_of(AutomationParam::Volume, {{0, -12.0f}, {1000, -3.0f}}),
                          lane_of(AutomationParam::Pan, {{0, 0.5f}})};
    float fader = kMinGainDb;
    const VolumeOffsetMigration m = migrate_volume_lanes(lanes, fader, true);
    CHECK(m.base_raised && m.base_db == -3.0f && fader == -3.0f);
    CHECK(lanes.size() == 2 && lanes[0]->param == AutomationParam::Volume &&
          lanes[1]->param == AutomationParam::Pan);
    CHECK(lanes[0]->points.size() == 2);
    CHECK(lanes[0]->points[0].value == -9.0f && lanes[0]->points[1].value == 0.0f);
    // Not at -inf: nothing raised, the offsets hang on the fader.
    AutomationLanes plain{lane_of(AutomationParam::Volume, {{0, -12.0f}}),
                          lane_of(AutomationParam::VolumeTrim, {{0, 2.0f}})};
    float six = -6.0f;
    CHECK(!migrate_volume_lanes(plain, six, true).base_raised && six == -6.0f);
    CHECK(plain.size() == 1 && plain[0]->param == AutomationParam::Volume &&
          plain[0]->points.size() == 1 && plain[0]->points[0].value == -4.0f);
    // A lane never heard (an aux, the Master, Off): the -inf fader stays at
    // the floor, which is silence whatever the offset (ADR-0373 §5).
    AutomationLanes unheard{lane_of(AutomationParam::Volume, {{0, -12.0f}})};
    float floor = -std::numeric_limits<float>::infinity();
    CHECK(!migrate_volume_lanes(unheard, floor, false).base_raised && floor == kMinGainDb);
    CHECK(unheard.size() == 1 && unheard[0]->points[0].value == -12.0f - kMinGainDb);
    return 0;
}

// A session at format 35 with a -6 dB fader, a volume lane and a trim lane.
std::string old_file(std::string& error) {
    History h{new_session(settings())};
    Ids ids(h.current());
    const AddTrack add = add_track(ids, "Vox");
    if (!h.apply(add, error)) return {};
    TrackMix mix = *h.current().mix.find(add.track);
    mix.gain_db = -6.0f;
    if (!h.apply(SetMix{mix}, error)) return {};
    std::string text;
    if (!serialize(h.current(), WriteInfo{"test", 1}, text, error)) return {};
    const std::string version = "\"sonora_session\": 37";
    const std::string empty = "\"automation\": [],";
    // The track's, not the Master's (the Master's list ends its object).
    const std::size_t lanes = text.find(empty);
    if (text.find(version) == std::string::npos || lanes == std::string::npos) return {};
    text.replace(text.find(version), version.size(), "\"sonora_session\": 35");
    text.replace(lanes, empty.size(),
                 "\"automation\": [{\"param\": \"volume\", \"points\": [[0, -12.0], [48000, 0.0]]}, "
                 "{\"param\": \"volume_trim\", \"points\": [[24000, -3.0]]}],");
    return text;
}

int test_a_format_35_file_migrates_and_round_trips() {
    std::string error;
    const std::string text = old_file(error);
    CHECK(!text.empty());
    Loaded l;
    LoadError le;
    if (!deserialize(text, l, le)) std::fprintf(stderr, "  %s\n", le.text().c_str());
    CHECK(deserialize(text, l, le));
    CHECK(l.file_version == 35 && l.repairs.empty());
    const TrackEdit& t = *l.snapshot.edit->tracks.at(0);
    CHECK(t.automation.size() == 1 && t.lane(AutomationParam::VolumeTrim) == nullptr);
    const AutomationLane* v = t.lane(AutomationParam::Volume);
    CHECK(v != nullptr && v->points.size() == 3);
    // -12 - (-6) - 3 at 0; at 24000 the volume is -6 dB: 0 - 3; 6 - 3 at 48000.
    CHECK(v->points[0].at == 0 && v->points[0].value == -9.0f);
    CHECK(v->points[1].at == 24000 && v->points[1].value == -3.0f);
    CHECK(v->points[2].at == 48000 && v->points[2].value == 3.0f);
    CHECK(l.snapshot.mix.find(t.id)->gain_db == -6.0f);
    std::string saved;
    CHECK(serialize(l.snapshot, WriteInfo{"test", 1}, saved, error));
    CHECK(mentions(saved, "\"sonora_session\": 37") && saved.find("volume_trim") == std::string::npos);
    Loaded again;
    CHECK(deserialize(saved, again, le));
    CHECK(again.file_version == 37);
    const AutomationLane* w = again.snapshot.edit->tracks.at(0)->lane(AutomationParam::Volume);
    CHECK(w != nullptr && w->points == v->points);
    // At 36 a volume_trim lane is not a lane this format has.
    std::string bad = text;
    bad.replace(bad.find("\"sonora_session\": 35"), 20, "\"sonora_session\": 36");
    CHECK(!deserialize(bad, again, le) && mentions(le.text(), "ADR-0373"));
    return 0;
}

int test_a_raised_fader_is_a_held_repair() {
    std::string error;
    std::string text = old_file(error);
    CHECK(!text.empty());
    const std::string fader = "\"gain_db\": -6.0";
    CHECK(text.find(fader) != std::string::npos);
    text.replace(text.find(fader), fader.size(), "\"gain_db\": -144.0");
    Loaded l;
    LoadError le;
    if (!deserialize(text, l, le)) std::fprintf(stderr, "  %s\n", le.text().c_str());
    CHECK(deserialize(text, l, le));
    CHECK(l.repairs.size() == 1);
    CHECK(mentions(l.repairs[0].path, "gain_db") && l.repairs[0].was == "-inf");
    CHECK(mentions(l.repairs[0].why, "ADR-0373"));
    const TrackEdit& t = *l.snapshot.edit->tracks.at(0);
    // The loudest the lanes played: 0 dB at 48000 with -3 dB of trim.
    CHECK(l.snapshot.mix.find(t.id)->gain_db == -3.0f);
    return 0;
}

AddBus add_bus(Ids& ids, const std::string& name) {
    AddBus op;
    op.bus = ids();
    op.name = name;
    return op;
}

EditAutomation whole(Id track, AutomationParam param, std::vector<AutomationPoint> points) {
    return EditAutomation{track, param, 0, kMaxInteger, std::move(points)};
}

// B1: a strip whose lane never played keeps its -inf fader and no repair:
// a track in Off, and an aux return (the engine does not play aux lanes).
int test_an_unheard_lane_keeps_the_fader_at_the_floor() {
    std::string error;
    std::string text = old_file(error);
    CHECK(!text.empty());
    text.replace(text.find("\"gain_db\": -6.0"), 15, "\"gain_db\": -144.0");
    // The track's mode: since format 37 the monitor bus, written first, has one too.
    text.replace(text.rfind("\"automation_mode\": \"read\""), 25, "\"automation_mode\": \"off\"");
    Loaded l;
    LoadError le;
    if (!deserialize(text, l, le)) std::fprintf(stderr, "  %s\n", le.text().c_str());
    CHECK(deserialize(text, l, le));
    CHECK(l.repairs.empty());
    const TrackEdit& t = *l.snapshot.edit->tracks.at(0);
    CHECK(l.snapshot.mix.find(t.id)->gain_db == kMinGainDb);

    History h{new_session(settings())};
    Ids ids(h.current());
    const AddBus verb = add_bus(ids, "Verb");
    CHECK(h.apply(verb, error));
    CHECK(h.apply(whole(verb.bus, AutomationParam::Volume, {{0, -6.0f}, {48000, 0.0f}}), error));
    std::string bus_text;
    CHECK(serialize(h.current(), WriteInfo{"test", 1}, bus_text, error));
    const std::size_t named = bus_text.find("\"name\": \"Verb\"");
    CHECK(named != std::string::npos);
    const std::size_t gain = bus_text.find("\"gain_db\": 0.0", named);
    CHECK(gain != std::string::npos);
    bus_text.replace(gain, std::string("\"gain_db\": 0.0").size(), "\"gain_db\": -144.0");
    bus_text.replace(bus_text.find("\"sonora_session\": 37"), 20, "\"sonora_session\": 35");
    Loaded b;
    if (!deserialize(bus_text, b, le)) std::fprintf(stderr, "  %s\n", le.text().c_str());
    CHECK(deserialize(bus_text, b, le));
    CHECK(b.repairs.empty());
    const auto& buses = b.snapshot.edit->buses;
    CHECK(buses.size() == 1);
    CHECK(b.snapshot.mix.find_bus(buses[0].id)->gain_db == kMinGainDb);
    return 0;
}

int test_a_volume_trim_edit_is_refused() {
    History h{new_session(settings())};
    Ids ids(h.current());
    const AddTrack add = add_track(ids, "Vox");
    CHECK_APPLY(h, add);
    std::string error;
    CHECK(!h.apply(EditAutomation{add.track, AutomationParam::VolumeTrim, 0, kMaxInteger,
                                  {{0, 3.0f}}},
                   error));
    CHECK(mentions(error, "ADR-0373"));
    // A Volume lane takes offsets past the fader's range, as a migrated
    // lane over a low fader holds.
    CHECK_APPLY(h, (EditAutomation{add.track, AutomationParam::Volume, 0, kMaxInteger,
                                   {{0, 100.0f}, {10, kMinOffsetDb}}}));
    CHECK(!h.apply(EditAutomation{add.track, AutomationParam::Volume, 0, kMaxInteger,
                                  {{0, kMaxOffsetDb + 1.0f}}},
                   error));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_migration_is_exact();
    failed += test_a_fader_at_minus_inf_is_raised();
    failed += test_a_format_35_file_migrates_and_round_trips();
    failed += test_a_raised_fader_is_a_held_repair();
    failed += test_an_unheard_lane_keeps_the_fader_at_the_floor();
    failed += test_a_volume_trim_edit_is_refused();
    if (failed != 0) {
        std::fprintf(stderr, "automation_migrate_36: %d failed\n", failed);
        return 1;
    }
    std::printf("automation_migrate_36: passed\n");
    return 0;
}
