// SPDX-License-Identifier: GPL-3.0-or-later
//
// The library picker of an amp or cabinet panel (slot_picker.h): only the
// amp and the cabinet get one, and only when the engine offers the slot; the
// rows are the library's items of the slot's kind, searched by name; the
// item the slot holds is marked, whether the slot names the library's file
// or the session's copy in Plugin Files; an empty list says where to import.
//
//   test_ui_tone_match_slot_picker
#include "slot_test_support.h"
#include "sonora/ui_tone_match/slot_picker.h"

namespace {

using namespace sonora::ui_tone_match;
using namespace slot_test;
namespace ac = sonora::ampcab;

const char* const kAmp = "urn:sonora:native:amp";
const char* const kCab = "urn:sonora:native:cab-mono";

int test_only_the_amp_and_the_cabinet_get_a_picker() {
    ac::LibraryKind kind = ac::LibraryKind::Ir;
    std::string slot;
    CHECK(picker_target(kAmp, kind, slot) && kind == ac::LibraryKind::Nam && slot == "model");
    CHECK(picker_target("urn:sonora:native:amp-mono", kind, slot) && slot == "model");
    CHECK(picker_target(kCab, kind, slot) && kind == ac::LibraryKind::Ir && slot == "ir");
    // Tone Match's model is a session asset and Tonal Trim's a JSON target.
    for (const char* other : {"urn:sonora:native:tonematch", "urn:sonora:native:tonaltrim",
                              "urn:sonora:native:ampere", "http://example.org/amp", ""})
        CHECK(!picker_target(other, kind, slot));

    // The amp's second picker is its cabinet's response; the cabinet has none.
    CHECK(picker_target(kAmp, kind, slot, true) && kind == ac::LibraryKind::Ir && slot == "ir");
    CHECK(!picker_target(kCab, kind, slot, true));

    Scratch s("target");
    const SharedShelf shelf(s.lib());
    const std::vector<PickerSlot> slots = {{"model", "Amp capture", {"nam"}, ""}};
    CHECK(build_picker(shelf, kAmp, slots, "").visible);
    CHECK(!build_picker(shelf, "urn:sonora:native:tonematch", slots, "").visible);
    // An engine that offers no such slot: no picker that cannot work.
    CHECK(!build_picker(shelf, kAmp, {}, "").visible);
    CHECK(!build_picker(shelf, kAmp, {{"ir", "Response", {"wav"}, ""}}, "").visible);
    return 0;
}

int test_rows_are_the_library_items_of_the_slot_kind_with_search() {
    Scratch s("rows");
    write_all(s.in("crunch.nam"), net("tiny"));
    write_all(s.in("lead.nam"), net("mixed"));
    write_all(s.in("room.wav"), wav(4800));
    const SharedShelf shelf(s.lib());
    ac::ImportInfo info;
    info.licence = ac::LibraryLicence::Own;
    CHECK(shelf.import_paths({s.in("crunch.nam"), s.in("lead.nam"), s.in("room.wav")}, info).imported == 3);

    const std::vector<PickerSlot> amp_slots = {{"model", "Amp capture", {"nam"}, ""}};
    PickerView v = build_picker(shelf, kAmp, amp_slots, "");
    CHECK(v.title == "AMP CAPTURE" && v.slot_id == "model" && v.current == "Built-in" && !v.current_in_library);
    CHECK(v.rows.size() == 2 && v.rows[0].name == "crunch" && v.rows[1].name == "lead");
    CHECK(v.rows[0].present && !v.rows[0].current && !v.rows[0].licence.empty() && v.empty_text.empty());
    v = build_picker(shelf, kAmp, amp_slots, "LEA");
    CHECK(v.rows.size() == 1 && v.rows[0].name == "lead");
    v = build_picker(shelf, kAmp, amp_slots, "nothing like it");
    CHECK(v.rows.empty() && v.empty_text.find("search") != std::string::npos);

    v = build_picker(shelf, kCab, {{"ir", "Response", {"wav"}, ""}}, "");
    CHECK(v.title == "CABINET RESPONSE" && v.rows.size() == 1 && v.rows[0].name == "room");
    return 0;
}

int test_the_held_item_is_marked_from_the_library_path_or_the_session_copy() {
    Scratch s("current");
    write_all(s.in("crunch.nam"), net("tiny"));
    write_all(s.in("lead.nam"), net("mixed"));
    const SharedShelf shelf(s.lib());
    CHECK(shelf.import_paths({s.in("crunch.nam"), s.in("lead.nam")}, {}).imported == 2);
    const std::string sha = sonora::sha256_hex(net("mixed"));
    std::string path, name, why;
    CHECK(shelf.file_of(sha, path, name, why) && name == "lead" && fs::exists(path));
    CHECK(sha_of_slot_path(path) == sha);
    const std::string in_session = s.session() + "/Plugin Files/" + sha + "/" + sha + ".nam";
    CHECK(sha_of_slot_path(in_session) == sha);
    // A file chosen by hand under its own name, saved by the session.
    CHECK(sha_of_slot_path(s.session() + "/Plugin Files/" + sha + "/my lead.nam") == sha);
    CHECK(sha_of_slot_path("/home/me/my lead.nam").empty() && sha_of_slot_path("").empty());

    for (const std::string& held : {path, in_session}) {
        const PickerView v = build_picker(shelf, kAmp, {{"model", "Amp capture", {"nam"}, held}}, "");
        CHECK(v.current == "lead" && v.current_in_library);
        CHECK(v.rows.size() == 2 && !v.rows[0].current && v.rows[1].current);
        // The name stays the library's when the search hides the row.
        const PickerView hidden = build_picker(shelf, kAmp, {{"model", "Amp capture", {"nam"}, held}}, "crunch");
        CHECK(hidden.rows.size() == 1 && hidden.current == "lead");
    }
    // A file from outside the library shows under its own name.
    const PickerView v = build_picker(shelf, kAmp, {{"model", "Amp capture", {"nam"}, "/home/me/other.nam"}}, "");
    CHECK(v.current == "other.nam" && !v.current_in_library && !v.rows[0].current && !v.rows[1].current);
    return 0;
}

int test_an_empty_library_says_where_to_import_and_a_lost_file_is_not_offered() {
    Scratch s("empty");
    const SharedShelf shelf(s.lib());
    PickerView v = build_picker(shelf, kAmp, {{"model", "Amp capture", {"nam"}, ""}}, "");
    CHECK(v.visible && v.rows.empty() && v.empty_text.find("Library tab") != std::string::npos);
    write_all(s.in("crunch.nam"), net("tiny"));
    CHECK(shelf.import_paths({s.in("crunch.nam")}, {}).imported == 1);
    const std::string sha = sonora::sha256_hex(net("tiny"));
    std::string path, name, why;
    CHECK(shelf.file_of(sha, path, name, why));
    fs::remove(path);
    v = build_picker(shelf, kAmp, {{"model", "Amp capture", {"nam"}, ""}}, "");
    CHECK(v.rows.size() == 1 && !v.rows[0].present);
    CHECK(!shelf.file_of(sha, path, name, why) && why.find("Re-link") != std::string::npos);
    return 0;
}

}  // namespace

int main() {
    int fails = 0;
    fails += test_only_the_amp_and_the_cabinet_get_a_picker();
    fails += test_rows_are_the_library_items_of_the_slot_kind_with_search();
    fails += test_the_held_item_is_marked_from_the_library_path_or_the_session_copy();
    fails += test_an_empty_library_says_where_to_import_and_a_lost_file_is_not_offered();
    if (fails == 0) std::printf("ui_tone_match_slot_picker: ok\n");
    return fails == 0 ? 0 : 1;
}
