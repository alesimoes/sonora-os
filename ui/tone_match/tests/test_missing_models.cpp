// SPDX-License-Identifier: GPL-3.0-or-later
//
// A session that names a capture or a response it does not hold
// (missing_models.h): the session is listed, not refused; each missing file
// is named with its insert; the shared library answers by sha256; a file the
// operator points at is taken only when it is the same file, and can be
// imported on the way; the slot it goes back into is the one that named it.
//
//   test_ui_tone_match_missing_models
#include "slot_test_support.h"
#include "sonora/ui_tone_match/missing_models.h"

namespace {

using namespace sonora::ui_tone_match;
using namespace slot_test;

int test_what_is_there_is_not_listed_and_what_is_not_is_named() {
    Scratch s("list");
    const SharedShelf shelf(s.lib());
    const std::string held = net("tiny"), gone = net("mixed"), ir = wav(4800);
    const auto changed = plugin_file(s.session(), "room.wav", ir, true);
    const sonora::model::Snapshot doc = document_with({
        {plugin_file(s.session(), "crunch.nam", held, true)},
        {plugin_file(s.session(), "lead.nam", gone, false),
         // A card is not a model: its loss is Tone Match's own notice.
         plugin_file(s.session(), std::string(64, 'c') + ".card.json", "{}", false)},
        {changed},
    });
    write_all(s.session() + "/" + changed.path, wav(2400));

    const std::vector<MissingModel> missing = find_missing_models(s.session(), doc, shelf);
    CHECK(missing.size() == 2);
    CHECK(missing[0].insert == 11 && missing[0].file == "lead.nam" && missing[0].kind == "nam" &&
          missing[0].problem == "missing" && missing[0].sha256 == sonora::sha256_hex(gone));
    CHECK(missing[0].track == "Guitar" && missing[0].plugin == "Sonora Amp" && !missing[0].in_library);
    CHECK(missing[1].insert == 12 && missing[1].kind == "ir" && missing[1].problem == "changed on disk");
    // No session folder (an untitled session), nothing to check.
    CHECK(find_missing_models("", doc, shelf).empty());
    // A path that leaves the folder is never followed: it reads as missing.
    sonora::model::Snapshot bad = doc;
    bad.mix.inserts[0].state->files[0].path = "../outside.nam";
    CHECK(find_missing_models(s.session(), bad, shelf).size() == 3);
    return 0;
}

int test_the_library_answers_by_sha256() {
    Scratch s("library");
    const SharedShelf shelf(s.lib());
    write_all(s.in("renamed by me.nam"), net("mixed"));
    CHECK(shelf.import_paths({s.in("renamed by me.nam")}, {}).imported == 1);
    const sonora::model::Snapshot doc = document_with({{plugin_file(s.session(), "lead.nam", net("mixed"), false)}});
    const std::vector<MissingModel> missing = find_missing_models(s.session(), doc, shelf);
    CHECK(missing.size() == 1 && missing[0].in_library && missing[0].library_name == "renamed by me");
    const RelinkAnswer a = relink_from_library(missing[0], shelf);
    CHECK(a.ok && sonora::sha256_hex(read_all(a.path)) == missing[0].sha256);
    CHECK(a.text.find("renamed by me") != std::string::npos);

    // Not in the library: the refusal says so, and nothing is sent.
    MissingModel other = missing[0];
    other.sha256 = std::string(64, 'e');
    const RelinkAnswer no = relink_from_library(other, shelf);
    CHECK(!no.ok && no.path.empty() && !no.text.empty());
    return 0;
}

int test_a_pointed_file_must_be_the_same_file() {
    Scratch s("locate");
    const SharedShelf shelf(s.lib());
    const sonora::model::Snapshot doc = document_with({{plugin_file(s.session(), "lead.nam", net("mixed"), false)}});
    const MissingModel m = find_missing_models(s.session(), doc, shelf).front();
    write_all(s.in("found.nam"), net("mixed"));
    write_all(s.in("another.nam"), net("tiny"));

    RelinkAnswer a = relink_from_file(m, s.in("another.nam"), shelf, false);
    CHECK(!a.ok && a.path.empty() && a.text.find("not the file this session used") != std::string::npos);
    a = relink_from_file(m, s.in("nowhere.nam"), shelf, false);
    CHECK(!a.ok && a.text.find("cannot be read") != std::string::npos);

    a = relink_from_file(m, s.in("found.nam"), shelf, false);
    CHECK(a.ok && a.path == s.in("found.nam"));
    std::string path, name, why;
    CHECK(!shelf.file_of(m.sha256, path, name, why));  // not imported unless asked

    // Imported on the way: the slot gets the library's copy.
    a = relink_from_file(m, s.in("found.nam"), shelf, true);
    CHECK(a.ok && shelf.file_of(m.sha256, path, name, why) && a.path == path && name == "found");
    CHECK(a.text.find("tone library") != std::string::npos);
    // A wrong file is not imported either.
    CHECK(!relink_from_file(m, s.in("another.nam"), shelf, true).ok);
    CHECK(!shelf.file_of(sonora::sha256_hex(net("tiny")), path, name, why));
    return 0;
}

int test_the_file_goes_back_into_the_slot_that_named_it() {
    MissingModel m;
    m.file = std::string(64, 'b') + ".nam";
    m.kind = "nam";
    // Tone Match has two .nam slots: the one whose path names the file.
    const std::vector<PickerSlot> two = {{"model", "Model", {"nam"}, "/s/Plugin Files/x/" + std::string(64, 'a') + ".nam"},
                                         {"eco", "Eco", {"nam"}, "/s/Plugin Files/y/" + m.file},
                                         {"card", "Card", {"json"}, ""}};
    CHECK(slot_for(m, two) == "eco");
    // No slot names it (the plug-in loaded nothing): the first that takes the kind.
    CHECK(slot_for(m, {{"card", "Card", {"json"}, ""}, {"model", "Model", {"nam"}, ""}}) == "model");
    MissingModel ir;
    ir.file = "room.wav";
    ir.kind = "ir";
    CHECK(slot_for(ir, {{"ir", "Response", {"wav"}, ""}}) == "ir");
    CHECK(slot_for(ir, {{"model", "Model", {"nam"}, ""}}).empty());
    return 0;
}

}  // namespace

int main() {
    int fails = 0;
    fails += test_what_is_there_is_not_listed_and_what_is_not_is_named();
    fails += test_the_library_answers_by_sha256();
    fails += test_a_pointed_file_must_be_the_same_file();
    fails += test_the_file_goes_back_into_the_slot_that_named_it();
    if (fails == 0) std::printf("ui_tone_match_missing_models: ok\n");
    return fails == 0 ? 0 : 1;
}
