// SPDX-License-Identifier: GPL-3.0-or-later
//
// plugin.file.set and plugin.file.get (ADR-0345, protocol 113): the two
// texts' round trips and refusals, the extension rule, and FakeEngine under
// its conformance check, opted in and not, with a load that succeeds, one
// the plug-in refuses and one of the wrong kind (both leave the slot).
#include <cstdio>
#include <memory>
#include <string>

#include "sonora/api/conformance.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/plugin_files.h"

using namespace sonora::api;
using sonora::DispatchResult;
using sonora::api::testing::FakeEngine;
using sonora::api::testing::fake_trim_insert_files;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

bool mentions(const std::string& text, const char* what) {
    if (text.find(what) != std::string::npos) return true;
    std::fprintf(stderr, "  expected \"%s\" in: %s\n", what, text.c_str());
    return false;
}

InsertInfo sample_info() {
    InsertInfo info;
    info.insert = 42;
    info.files = {{"target", "Target curve", {"json"}, "/home/op/curves/warm=1.json"},
                  {"ir", "Impulse", {"wav", "flac"}, ""},
                  {"any", "Anything", {}, "C:\\x\\y.bin"}};
    return info;
}

void version() { CHECK(kProtocolVersion == 119); }

void round_trips() {
    const PluginFileSet set{42, "target", "/home/op/curves/warm=1.json"};
    CHECK(validate_plugin_file_set(set).empty());
    const std::string text = encode_plugin_file_set(set);
    CHECK(text == "plugin.file.set=1\ninsert=42\nslot=target\npath=/home/op/curves/warm=1.json\n");
    PluginFileSet back;
    std::string why;
    CHECK(decode_plugin_file_set(text, back, why) && back == set);
    const PluginFileSet reset{42, "target", ""};
    CHECK(decode_plugin_file_set(encode_plugin_file_set(reset), back, why) && back == reset);

    const InsertInfo info = sample_info();
    CHECK(validate_insert_info(info).empty());
    const std::string t = encode_insert_info(info);
    CHECK(mentions(t, "file=ir\tImpulse\twav,flac\t\n"));
    InsertInfo got;
    CHECK(decode_insert_info(t, got, why) && got == info);
    InsertInfo none;
    none.insert = 7;
    CHECK(decode_insert_info(encode_insert_info(none), got, why) && got == none);
    // A later text format adds keys this decoder skips.
    std::string later = t;
    later.replace(0, std::string("insert.info=1").size(), "insert.info=2");
    CHECK(decode_insert_info(later + "preview=1\n", got, why) && got == info);
}

std::string set_refusal(const std::string& text) {
    PluginFileSet out;
    std::string why;
    return decode_plugin_file_set(text, out, why) ? std::string() : why;
}

std::string info_refusal(const std::string& text) {
    InsertInfo out;
    std::string why;
    return decode_insert_info(text, out, why) ? std::string() : why;
}

void refusals() {
    CHECK(mentions(set_refusal(""), "is empty"));
    CHECK(mentions(set_refusal("about.info=1\n"), "does not start with"));
    CHECK(mentions(set_refusal("plugin.file.set=1\ninsert=1\nslot=a\n"), "has no path"));
    CHECK(mentions(set_refusal("plugin.file.set=1\ninsert=1\ninsert=2\nslot=a\npath=\n"), "twice"));
    CHECK(mentions(set_refusal("plugin.file.set=1\ninsert=x\nslot=a\npath=\n"), "not a number"));
    CHECK(mentions(set_refusal("plugin.file.set=1\ninsert=0\nslot=a\npath=\n"), "insert is 0"));
    CHECK(mentions(set_refusal(encode_plugin_file_set({1, "a", "rel/x.json"})), "not absolute"));
    CHECK(mentions(set_refusal(encode_plugin_file_set({1, "", "/x"})), "slot is empty"));
    CHECK(mentions(set_refusal(encode_plugin_file_set({1, "a,b", "/x"})), "'=' or ','"));
    CHECK(mentions(set_refusal(encode_plugin_file_set({1, "a", "/x\ty"})), "byte 9"));
    CHECK(mentions(set_refusal(encode_plugin_file_set({1, "a", "/" + std::string(kMaxFilePathBytes, 'x')})),
                   "over the cap"));
    CHECK(mentions(set_refusal("plugin.file.set=1\nnoequals\n"), "has no '='"));

    InsertInfo two = sample_info();
    two.files[1].id = "target";
    CHECK(mentions(validate_insert_info(two), "twice"));
    InsertInfo ext = sample_info();
    ext.files[0].extensions = {".JSON"};
    CHECK(mentions(validate_insert_info(ext), "lower-case"));
    InsertInfo many;
    many.insert = 1;
    for (std::size_t i = 0; i <= kMaxFileSlots; ++i)
        many.files.push_back({"s" + std::to_string(i), "S", {}, ""});
    CHECK(mentions(validate_insert_info(many), "over the cap"));
    CHECK(mentions(info_refusal(encode_insert_info(many)), "more than"));
    CHECK(mentions(info_refusal("insert.info=1\ninsert=1\nfile=a\tb\n"), "four tab-separated"));
    CHECK(mentions(info_refusal("insert.info=1\nfile=a\tA\t\t\n"), "has no insert"));
}

void extensions() {
    const PluginFileSlotInfo json{"target", "Target", {"json"}, ""};
    CHECK(file_fits_slot(json, "/a/b.json"));
    CHECK(file_fits_slot(json, "/a/b.JSON"));
    CHECK(!file_fits_slot(json, "/a/b.wav"));
    CHECK(!file_fits_slot(json, "/a.json/b"));
    CHECK(!file_fits_slot(json, "/a/json"));
    CHECK(file_fits_slot({"any", "Any", {}, ""}, "/a/b"));
    CHECK(is_absolute_file_path("/x") && is_absolute_file_path("d:/x") &&
          is_absolute_file_path("D:\\x"));
    CHECK(!is_absolute_file_path("x") && !is_absolute_file_path("D:x") &&
          !is_absolute_file_path(""));
}

class FilesRig final : public conformance::Rig {
public:
    explicit FilesRig(bool opt_in) : opt_in_(opt_in) {}
    const char* name() const override { return opt_in_ ? "FakeEngine+plugin.files" : "FakeEngine"; }
    std::unique_ptr<EngineControl> make(uint32_t protocol, uint32_t layout) override {
        FakeEngine::Config cfg;
        cfg.tracks = 2;
        cfg.protocol_version = protocol;
        cfg.state_layout_version = layout;
        cfg.clock = [this]() { return now_; };
        if (opt_in_) {
            cfg.capabilities.push_back(kCapabilityPluginFiles);
            cfg.insert_files = {fake_trim_insert_files(5)};
        }
        return std::make_unique<FakeEngine>(cfg);
    }
    uint64_t now_ns() override { return now_; }
    void wait_ns(uint64_t ns) override { now_ += ns; }
    void kill(EngineControl& e) override { static_cast<FakeEngine&>(e).die(); }
    bool has_signal() const override { return true; }

private:
    bool opt_in_;
    uint64_t now_ = 1;
};

CommandReply ask(FakeEngine& e, const char* command, const std::string& argument) {
    CommandRequest r;
    r.command = command;
    r.target = -1;
    r.argument = argument;
    const uint64_t seq = e.send(r);
    Inbox in;
    e.poll(in);
    if (in.replies.size() != 1 || in.replies[0].seq != seq) return {};
    return in.replies[0];
}

std::string target_path(FakeEngine& e) {
    const CommandReply r = ask(e, kCommandPluginFileGet, "5");
    InsertInfo info;
    std::string why;
    if (r.result != DispatchResult::Ok || !decode_insert_info(r.message, info, why)) return "?";
    return info.files.empty() ? "?" : info.files[0].path;
}

void fake_engine() {
    FilesRig with(true);
    CHECK(conformance::check_plugin_files(with) == 0);
    FilesRig without(false);
    CHECK(conformance::check_plugin_files(without) == 0);

    FakeEngine::Config cfg;
    cfg.tracks = 2;
    FakeEngine plain(cfg);
    std::string error;
    CHECK(plain.connect(error));
    CHECK(ask(plain, kCommandPluginFileGet, "5").result != DispatchResult::Ok);

    cfg.capabilities.push_back(kCapabilityPluginFiles);
    cfg.insert_files = {fake_trim_insert_files(5)};
    FakeEngine e(cfg);
    CHECK(e.connect(error));
    CHECK(target_path(e).empty());
    // A load answers with the insert's slots as they now are.
    CommandReply r = ask(e, kCommandPluginFileSet, encode_plugin_file_set({5, "target", "/c/warm.json"}));
    InsertInfo info;
    CHECK(r.result == DispatchResult::Ok && decode_insert_info(r.message, info, error) &&
          info.insert == 5 && info.files.size() == 1 && info.files[0].path == "/c/warm.json");
    // The wrong kind of file, and a slot it does not have, leave the slot.
    r = ask(e, kCommandPluginFileSet, encode_plugin_file_set({5, "target", "/c/warm.wav"}));
    CHECK(r.result == DispatchResult::Failed && mentions(r.message, "kind of file"));
    r = ask(e, kCommandPluginFileSet, encode_plugin_file_set({5, "ir", "/c/x.wav"}));
    CHECK(r.result == DispatchResult::Failed && mentions(r.message, "no file slot ir"));
    CHECK(target_path(e) == "/c/warm.json");
    // An empty path is the default again.
    r = ask(e, kCommandPluginFileSet, encode_plugin_file_set({5, "target", ""}));
    CHECK(r.result == DispatchResult::Ok && target_path(e).empty());

    // A plug-in refusing the file: its words, the slot as it was.
    cfg.file_load_refusal = "warm.json: not a target curve";
    FakeEngine refusing(cfg);
    CHECK(refusing.connect(error));
    r = ask(refusing, kCommandPluginFileSet, encode_plugin_file_set({5, "target", "/c/warm.json"}));
    CHECK(r.result == DispatchResult::Failed && r.message == "warm.json: not a target curve");
    CHECK(target_path(refusing).empty());
}

}  // namespace

int main() {
    version();
    round_trips();
    refusals();
    extensions();
    fake_engine();
    if (failures == 0) std::printf("plugin files wire: ok\n");
    return failures == 0 ? 0 : 1;
}
