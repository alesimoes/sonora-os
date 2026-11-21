// SPDX-License-Identifier: GPL-3.0-or-later
//
// How a plan step reads (claude.assistant, slices U2 and U3): one diff row per
// changed value in the window's words, the values as the spec formats them,
// the mixer's order for steps, a member that cannot be read said so instead
// of drawn blank, and the body of "What is sent" re-indented without
// changing a token.
#include <cstdio>
#include <string>

#include "assistant_rig.h"
#include "claude_job.h"
#include "step_diff.h"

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

void values_read_as_the_spec_says() {
    CHECK(format_db(-1.5) == "-1.5 dB");
    CHECK(format_db(0.0) == "0.0 dB");
    CHECK(format_db(-0.04) == "0.0 dB");   // never "-0.0"
    CHECK(format_db(-144.0) == "-inf");
    CHECK(format_db(24.0) == "24.0 dB");
    CHECK(format_pan(0.0) == "C");
    CHECK(format_pan(-0.3) == "L 30");
    CHECK(format_pan(0.3) == "R 30");
    CHECK(format_pan(1.0) == "R 100");
}

void a_gain_step_is_one_row() {
    const model::Snapshot at = session();
    const StepPreview p = preview_step(at, {track_gain_member(at, 3, -6.0f)});
    CHECK(p.note.empty() && p.rows.size() == 1);
    CHECK(p.rows[0].subject == "Track Gtr" && p.rows[0].field == "gain");
    CHECK(p.rows[0].before == "-3.0 dB" && p.rows[0].after == "-6.0 dB");
}

void a_send_and_a_bus_and_a_pan_are_said_in_words() {
    const model::Snapshot at = session();
    StepPreview p = preview_step(at, {send_member(at, 6, -9.0f)});
    CHECK(p.rows.size() == 1 && p.rows[0].subject == "Track Vox send A" && p.rows[0].field == "send");
    CHECK(p.rows[0].before == "-6.0 dB" && p.rows[0].after == "-9.0 dB");

    model::BusMix bus = *at.mix.find_bus(5);
    bus.gain_db = -4.0f;
    p = preview_step(at, {encode(model::Operation(model::SetBusMix{bus}))});
    CHECK(p.rows.size() == 1 && p.rows[0].subject == "Bus Verb" && p.rows[0].field == "bus gain");
    CHECK(p.rows[0].before == "0.0 dB" && p.rows[0].after == "-4.0 dB");

    model::TrackMix pan = *at.mix.find(1);
    pan.pan = -0.3f;
    p = preview_step(at, {encode(model::Operation(model::SetMix{pan}))});
    CHECK(p.rows.size() == 1 && p.rows[0].field == "pan");
    CHECK(p.rows[0].before == "C" && p.rows[0].after == "L 30");
}

void two_members_are_two_rows_in_order() {
    const model::Snapshot at = session();
    const StepPreview p =
        preview_step(at, {track_gain_member(at, 3, -6.0f), send_member(at, 6, -9.0f)});
    CHECK(p.rows.size() == 2 && p.rows[0].field == "gain" && p.rows[1].field == "send");
}

void what_cannot_be_read_is_said_not_drawn_blank() {
    const model::Snapshot at = session();
    StepPreview p = preview_step(at, {"not a member"});
    CHECK(p.rows.empty() && p.note.find("preview unavailable") == 0);
    p = preview_step(model::Snapshot{}, {track_gain_member(at, 3, -6.0f)});
    CHECK(p.rows.empty() && !p.note.empty());
    // A member for a track the session does not have.
    model::TrackMix ghost;
    ghost.track = 99;
    ghost.gain_db = -1.0f;
    p = preview_step(at, {encode(model::Operation(model::SetMix{ghost}))});
    CHECK(p.rows.empty() && !p.note.empty());
    // A member that changes nothing is said so too.
    p = preview_step(at, {track_gain_member(at, 3, -3.0f)});
    CHECK(p.rows.empty() && p.note == "no change in this session");
}

void steps_follow_the_mixers_order() {
    const model::Snapshot at = session();
    CHECK(step_order(at, {send_member(at, 6, -9.0f)}) == 0);           // on Vox
    CHECK(step_order(at, {track_gain_member(at, 3, -6.0f)}) == 1);    // Gtr
    model::BusMix bus = *at.mix.find_bus(5);
    bus.gain_db = -4.0f;
    CHECK(step_order(at, {encode(model::Operation(model::SetBusMix{bus}))}) == 2);   // after the tracks
    CHECK(step_order(at, {"junk"}) == static_cast<std::size_t>(-1));
    CHECK(step_order(at, {}) == static_cast<std::size_t>(-1));
}

// The same JSON with its layout taken out: spaces and line breaks outside strings.
std::string without_layout(const std::string& text) {
    std::string out;
    bool in_string = false;
    bool escaped = false;
    for (const char c : text) {
        if (in_string) {
            out += c;
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') in_string = false;
            continue;
        }
        if (c == '"') in_string = true;
        if (c != ' ' && c != '\n') out += c;
    }
    return out;
}

void the_body_is_the_same_json_re_indented() {
    const std::string body = R"({"a":"x, {y} \"q\"","b":[1,2,{"c":[]}],"d":{},"e":null})";
    const std::string pretty = pretty_json(body);
    CHECK(pretty.find('\n') != std::string::npos);
    CHECK(without_layout(pretty) == body);
    CHECK(pretty.find("\"a\": \"x, {y} \\\"q\\\"\"") != std::string::npos);
    CHECK(pretty_json("") == "");
}

void the_preview_of_a_request_has_no_key_and_respects_the_cap() {
    const model::Snapshot at = session();
    std::string body;
    std::string err;
    CHECK(preview_request(features(at), "vocal forward", 64 * 1024, body, err) == PreviewStatus::Ok);
    CHECK(body.find("vocal forward") != std::string::npos);
    CHECK(body.find("Vox") != std::string::npos);
    // The body is measurements and names: no path and no sample data.
    CHECK(body.find("path") == std::string::npos && body.find("samples") == std::string::npos);
    CHECK(preview_request(features(at), "", 100, body, err) == PreviewStatus::TooLarge);
    CHECK(preview_request("{nope", "", 64 * 1024, body, err) == PreviewStatus::Unreadable);
    CHECK(!err.empty());
}

}  // namespace

int main() {
    values_read_as_the_spec_says();
    a_gain_step_is_one_row();
    a_send_and_a_bus_and_a_pan_are_said_in_words();
    two_members_are_two_rows_in_order();
    what_cannot_be_read_is_said_not_drawn_blank();
    steps_follow_the_mixers_order();
    the_body_is_the_same_json_re_indented();
    the_preview_of_a_request_has_no_key_and_respects_the_cap();
    if (failures == 0) std::printf("test_ui_assistant_diff: all passed\n");
    return failures == 0 ? 0 : 1;
}
