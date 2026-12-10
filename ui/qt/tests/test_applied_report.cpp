// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "Applied" report of the Mix Assistant window: each operation Apply sends
// is said by place (strip, slot, bus, before/after values), in the order it
// was sent, and a member that cannot be read is said, not dropped. Synthetic
// session from the rig; no engine, no Qt event loop.
#include <cstdio>
#include <string>
#include <vector>

#include "applied_report.h"
#include "assistant_rig.h"

using namespace sonora;
using namespace sonora::ui;
using namespace assistant_rig;

namespace {

int failures = 0;

std::string encode(const model::Operation& op) {
    std::string bytes;
    std::string err;
    if (!model::encode_operation(op, bytes, err)) std::fprintf(stderr, "encode: %s\n", err.c_str());
    return bytes;
}

std::string insert_member(model::Id track, model::Id id, std::uint8_t slot, const char* name) {
    model::AddInsert ai;
    ai.track = track;
    ai.insert = id;
    ai.slot = slot;
    ai.plugin.format = model::PluginFormat::Lv2;
    ai.plugin.id = std::string("urn:sonora:native:") + name;
    ai.plugin.name = name;
    return encode(ai);
}

void a_fader_and_a_pan_name_the_strip_and_the_old_value() {
    const model::Snapshot at = session();
    model::TrackMix m = *at.mix.find(3);
    m.gain_db = -6.0f;
    m.pan = -0.3f;
    const auto lines = build_applied_report(at, {encode(model::SetMix{m})});
    CHECK(lines.size() == 2);
    if (lines.size() != 2) return;
    CHECK(lines[0].text == "Track Gtr: fader -6.0 dB (from -3.0 dB)");
    CHECK(lines[1].text == "Track Gtr: pan L 30 (from C)");
    CHECK(lines[0].track == 1);   // Gtr is the second row of the mixer
}

// A volume lane plays in every mode but Off: a fader move under it is said
// as not adjusted, never as a new fader value.
void a_fader_under_a_volume_lane_is_not_reported_as_applied() {
    model::Snapshot at = session();
    model::Snapshot next;
    std::string why;
    const model::EditAutomation lane{3, model::AutomationParam::Volume, 0, model::kMaxInteger,
                                     {{0, -6.0f}}};
    CHECK(model::apply(at, lane, next, why));
    at = next;
    model::TrackMix m = *at.mix.find(3);
    CHECK(m.automation == model::AutomationMode::Read);
    m.gain_db = -6.0f;
    auto lines = build_applied_report(at, {encode(model::SetMix{m})});
    CHECK(lines.size() == 1);
    if (lines.size() != 1) return;
    CHECK(lines[0].text ==
          "Track Gtr: not adjusted (volume automated; adjust the automation or set the track "
          "to Off)");
    CHECK(lines[0].track == 1);
    m.automation = model::AutomationMode::Off;   // Off plays the fader over the lane
    lines = build_applied_report(at, {encode(model::SetMix{m})});
    CHECK(lines.size() == 1 && lines[0].text == "Track Gtr: fader -6.0 dB (from -3.0 dB)");
}

void a_bus_fader_and_a_send_level_are_by_bus_and_slot() {
    const model::Snapshot at = session();
    model::BusMix bus = *at.mix.find_bus(5);
    bus.gain_db = -4.0f;
    const auto lines =
        build_applied_report(at, {encode(model::SetBusMix{bus}), send_member(at, 6, -9.0f)});
    CHECK(lines.size() == 2);
    if (lines.size() != 2) return;
    CHECK(lines[0].text == "Bus Verb: fader -4.0 dB (from 0.0 dB)" && lines[0].track == kNoTrack);
    CHECK(lines[1].text == "Track Vox: send A to Bus Verb -9.0 dB (from -6.0 dB)");
    CHECK(lines[1].track == 0);
}

void a_new_bus_with_sends_inserts_and_routes_reads_in_full() {
    const model::Snapshot at = session();
    model::AddSend send;
    send.strip = 3;
    send.send = 11;
    send.slot = 0;
    send.bus = 10;
    send.mix.level_db = -12.0f;
    const auto lines = build_applied_report(
        at, {encode(model::AddBus{10, "Guitars", model::BusMix{}}), encode(send),
             insert_member(10, 12, 0, "compressor"), encode(model::SetOutput{1, 10}),
             encode(model::SetOutput{3, 10})});
    CHECK(lines.size() == 4);   // the two routes are one line
    if (lines.size() != 4) return;
    CHECK(lines[0].text == "Bus Guitars created");
    CHECK(lines[1].text == "Track Gtr: send A to Bus Guitars at -12.0 dB");
    CHECK(lines[2].text == "Bus Guitars: insert slot A = compressor (first in the chain)");
    CHECK(lines[3].text == "Routed to Bus Guitars: Vox, Gtr");
    CHECK(lines[3].track == 0);
    const std::string text = applied_report_text(lines);
    CHECK(text.rfind("- Bus Guitars created\n", 0) == 0);
}

void an_insert_says_which_neighbour_it_sits_beside() {
    const model::Snapshot at = session();
    const auto lines = build_applied_report(
        at, {insert_member(1, 20, 2, "eq"), insert_member(1, 21, 1, "compressor"),
             insert_member(1, 22, 4, "limiter")});
    CHECK(lines.size() == 3);
    if (lines.size() != 3) return;
    CHECK(lines[0].text == "Track Vox: insert slot C = eq (first in the chain)");
    CHECK(lines[1].text == "Track Vox: insert slot B = compressor (before eq)");
    CHECK(lines[2].text == "Track Vox: insert slot E = limiter (after eq)");
}

void names_are_data_not_markup_and_an_empty_one_is_numbered() {
    const model::Snapshot at = session();
    model::AddTrack odd;
    odd.track = 30;
    odd.name = "<Vox>";
    odd.playlist = 31;
    odd.playlist_name = "p";
    odd.mix.input = {2};
    model::AddTrack blank = odd;
    blank.track = 32;
    blank.name = "";
    blank.playlist = 33;
    blank.mix.input = {3};
    model::Snapshot state = at;
    for (const model::Operation& op : {model::Operation(odd), model::Operation(blank)}) {
        model::Snapshot next;
        std::string why;
        CHECK(model::apply(state, op, next, why));
        state = next;
    }
    model::TrackMix a = *state.mix.find(30);
    a.gain_db = -2.0f;
    model::TrackMix b = *state.mix.find(32);
    b.gain_db = -2.0f;
    const auto lines = build_applied_report(state, {encode(model::SetMix{a}), encode(model::SetMix{b})});
    CHECK(lines.size() == 2);
    if (lines.size() != 2) return;
    CHECK(lines[0].text == "Track <Vox>: fader -2.0 dB (from 0.0 dB)");   // verbatim
    CHECK(lines[1].text == "Track 4: fader -2.0 dB (from 0.0 dB)");
}

void routes_list_only_tracks_that_move_once() {
    const model::Snapshot at = session();
    // Vox already feeds bus 5; routing it there again is no change.
    model::Snapshot state = at;
    model::Snapshot next;
    std::string why;
    CHECK(model::apply(state, model::Operation(model::SetOutput{1, 5}), next, why));
    state = next;
    const auto lines = build_applied_report(
        state, {encode(model::SetOutput{1, 5}), encode(model::SetOutput{3, 5}),
                encode(model::SetOutput{3, 5})});
    CHECK(lines.size() == 1);
    if (lines.size() == 1) CHECK(lines[0].text == "Routed to Bus Verb: Gtr");
}

void what_cannot_be_read_is_said() {
    const model::Snapshot at = session();
    model::TrackMix ghost = *at.mix.find(1);
    ghost.track = 999;   // no such track: Apply would refuse it
    const auto lines = build_applied_report(at, {encode(model::SetMix{ghost}), "not an operation"});
    CHECK(lines.size() == 1);
    if (lines.size() == 1) CHECK(lines[0].text.find("2 changes could not be read") == 0);
    CHECK(build_applied_report(model::Snapshot{}, {"x"}).empty());
}

}  // namespace

int main() {
    a_fader_and_a_pan_name_the_strip_and_the_old_value();
    a_fader_under_a_volume_lane_is_not_reported_as_applied();
    a_bus_fader_and_a_send_level_are_by_bus_and_slot();
    a_new_bus_with_sends_inserts_and_routes_reads_in_full();
    an_insert_says_which_neighbour_it_sits_beside();
    names_are_data_not_markup_and_an_empty_one_is_numbered();
    routes_list_only_tracks_that_move_once();
    what_cannot_be_read_is_said();
    if (failures == 0) std::printf("test_ui_applied_report: all passed\n");
    return failures == 0 ? 0 : 1;
}
