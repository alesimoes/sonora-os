// SPDX-License-Identifier: GPL-3.0-or-later
//
// The click strip (ADR-0355): settings.click through SetSettings, outside
// edit undo as a fader is; its checks; the operation codec and the undo
// window; the session file (format 33, written only when not the default; a
// version 32 file opens with the default and one that claims it is refused);
// and the click.* commands' parser.
#include "model_test.h"
#include "sonora/model/click_strip_edit.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/session_file.h"

using namespace model_test;

namespace {

ClickBus strip(float db, bool mute, std::uint16_t hw, std::uint8_t width) {
    ClickBus c;
    c.gain_db = db;
    c.mute = mute;
    c.hardware = hw;
    c.hardware_width = width;
    return c;
}

int test_settings() {
    History h{new_session(settings())};
    CHECK(h.current().settings.click.is_default());
    SetSettings set{h.current().settings};
    set.settings.click = strip(-12.0f, true, 4, 1);
    CHECK_APPLY(h, set);
    CHECK(h.current().settings.click == strip(-12.0f, true, 4, 1));
    CHECK(!h.can_undo());
    std::string error;
    SetSettings bad{h.current().settings};
    bad.settings.click.gain_db = 7.0f;
    CHECK(!h.apply(bad, error) && mentions(error, "click.gain_db"));
    bad.settings.click = strip(0.0f, false, kMaxOutputChannels - 1, 2);
    CHECK(!h.apply(bad, error) && mentions(error, "click.hardware"));
    bad.settings.click = strip(0.0f, false, kClickOnMaster, 1);
    CHECK(!h.apply(bad, error) && mentions(error, "click.hardware_width"));
    bad.settings.click = strip(0.0f, false, 2, 3);
    CHECK(!h.apply(bad, error) && mentions(error, "click.hardware_width"));
    return 0;
}

int test_codec_and_window() {
    SessionSettings s = settings();
    s.click = strip(-20.0f, true, 6, 2);
    std::string bytes, error;
    CHECK(encode_operation(SetSettings{s}, bytes, error));
    CHECK(mentions(bytes, "\"click\"") && mentions(bytes, "\"hardware\": 6"));
    CHECK(!mentions(bytes, "hardware_width"));   // 2 is never written
    Operation back;
    CHECK(decode_operation(bytes, back, error));
    const auto* got = back.get_if<SetSettings>();
    CHECK(got != nullptr && got->settings == s);
    std::string plain;
    CHECK(encode_operation(SetSettings{settings()}, plain, error) && !mentions(plain, "\"click\""));
    CHECK(decode_operation(plain, back, error) &&
          back.get_if<SetSettings>()->settings.click.is_default());
    std::string odd = bytes;
    odd.replace(odd.find("\"hardware\": 6"), 13, "\"hardwire\": 6");
    CHECK(!decode_operation(odd, back, error) && mentions(error, "settings.click"));

    History h{new_session(settings())};
    CHECK_APPLY(h, SetSettings{s});
    WindowParts parts;
    CHECK(encode_window(h, parts, error));
    std::optional<History> window;
    CHECK(decode_window(parts, window, error));
    CHECK(window && window->current().settings.click == s.click);
    return 0;
}

int test_session_file() {
    History h{new_session(settings())};
    std::string plain, error;
    CHECK(serialize(h.current(), WriteInfo{"test", 1}, plain, error));
    CHECK(plain.find("\"click\"") == std::string::npos);
    SetSettings set{h.current().settings};
    set.settings.click = strip(-3.0f, false, 2, 1);
    CHECK_APPLY(h, set);
    std::string file;
    CHECK(serialize(h.current(), WriteInfo{"test", 1}, file, error));
    CHECK(mentions(file, "\"click\"") && mentions(file, "\"hardware_width\": 1"));
    Loaded l;
    LoadError le;
    CHECK(deserialize(file, l, le));
    CHECK(l.file_version == kFormatVersion && kFormatVersion >= 33);
    CHECK(l.snapshot.settings.click == strip(-3.0f, false, 2, 1));
    std::string again;
    CHECK(serialize(l.snapshot, WriteInfo{"test", 1}, again, error) && again == file);

    Loaded nope;
    std::string unknown = file;
    unknown.replace(unknown.find("\"hardware_width\": 1"), 19, "\"hardware_width\": 2");
    CHECK(!deserialize(unknown, nope, le) && mentions(le.text(), "click"));

    // A version 32 file has no click strip and opens with the default; one
    // that claims it is not a version 32 file.
    std::string old = plain;
    old.replace(old.find("\"sonora_session\": 34"), 20, "\"sonora_session\": 32");
    Loaded v32;
    CHECK(deserialize(old, v32, le));
    CHECK(v32.file_version == 32 && v32.repairs.empty() && v32.snapshot.settings.click.is_default());
    std::string claims = file;
    claims.replace(claims.find("\"sonora_session\": 34"), 20, "\"sonora_session\": 32");
    CHECK(!deserialize(claims, nope, le));
    CHECK(mentions(le.text(), "version 32 does not define"));
    return 0;
}

int test_commands() {
    ClickBus c;
    std::string why;
    CHECK(edit_click_strip("click.set_level", "-6", 64, c, why) && c.gain_db == -6.0f);
    CHECK(edit_click_strip("click.set_level", "-inf", 64, c, why) && c.gain_db == kClickSilentDb);
    CHECK(!edit_click_strip("click.set_level", "6.5", 64, c, why) && mentions(why, "+6 dB"));
    CHECK(!edit_click_strip("click.set_level", "loud", 64, c, why));
    CHECK(c.gain_db == kClickSilentDb);   // a refusal leaves it alone
    CHECK(edit_click_strip("click.toggle_mute", "", 64, c, why) && c.mute);
    CHECK(edit_click_strip("click.toggle_mute", "", 64, c, why) && !c.mute);
    CHECK(edit_click_strip("click.set_output", "4", 64, c, why) && c.hardware == 4 &&
          c.hardware_width == 2);
    CHECK(edit_click_strip("click.set_output", "63 mono", 64, c, why) && c.hardware == 63 &&
          c.hardware_width == 1);
    CHECK(!edit_click_strip("click.set_output", "63", 64, c, why) && mentions(why, "master"));
    CHECK(!edit_click_strip("click.set_output", "-1", 64, c, why));
    CHECK(edit_click_strip("click.set_output", "master", 64, c, why) &&
          c.hardware == kClickOnMaster && c.hardware_width == 2);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    int run = 0;
    const auto t = [&](int (*f)()) {
        ++run;
        failed += f();
    };
    t(test_settings);
    t(test_codec_and_window);
    t(test_session_file);
    t(test_commands);
    if (failed != 0) {
        std::fprintf(stderr, "model_click_bus: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("model_click_bus: %d passed\n", run);
    return 0;
}
