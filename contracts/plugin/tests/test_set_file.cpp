// SPDX-License-Identifier: GPL-3.0-or-later
// SetFile and FileSet, HostControl wire 7 (ADR-0345): the codec and its
// golden bytes, the refusals, the type ranges, a wire 6 host refusing the
// wire 7 hello, and the fake host: a load, a wrong kind of file, a plug-in
// refusal and an unknown slot (each refusal leaves the slot), and a SetFile
// before Load as a protocol error.
#include "fake_file_host.h"

#include <cstdio>
#include <string>

using namespace sonora::plugin;
using namespace sonora::plugin::control;
using sonora::plugin::testing::FakeFileHost;

static_assert(kHostWireVersion == 7, "SetFile is wire 7");

namespace {

int failures = 0;
#define CHECK(cond)                                                           \
    do {                                                                      \
        if (!(cond)) {                                                        \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

std::string bytes(const SetFile& m) {
    std::string b;
    encode(m, b);
    return b;
}

std::string bytes(const FileSet& m) {
    std::string b;
    encode(m, b);
    return b;
}

std::string msg_hello(uint32_t wire = kHostWireVersion) {
    EngineHello h;
    h.wire_version = wire;
    std::string b;
    encode(h, b);
    return b;
}

std::string msg_load() {
    std::string b;
    encode(Load{}, b);
    return b;
}

void codec_is_pinned() {
    const std::string b = bytes(SetFile{3, 0, "ir", "/a"});
    CHECK(b == std::string("\x0a\x03\x00\x00\x00\x00\x00\x00\x00\x02\x00\x00\x00ir\x02\x00\x00\x00/a", 21));
    SetFile m;
    std::string e;
    CHECK(decode(b, m, e) && m.request == 3 && m.instance == 0 && m.slot == "ir" && m.path == "/a");
    CHECK(decode(bytes(SetFile{1, 2, "target", ""}), m, e) && m.path.empty());
    CHECK(decode(bytes(SetFile{1, 2, "t", "C:\\x.json"}), m, e));
    const std::string a = bytes(FileSet{3, 0, false, "no"});
    CHECK(a == std::string("\x4e\x03\x00\x00\x00\x00\x00\x00\x00\x00\x02\x00\x00\x00no", 16));
    FileSet f;
    CHECK(decode(a, f, e) && f.request == 3 && !f.ok && f.text == "no");
    CHECK(decode(bytes(FileSet{4, 1, true, ""}), f, e) && f.ok && f.instance == 1);
    Type t;
    CHECK(peek_type(b, t) && t == Type::SetFile && engine_to_host(t) && !host_to_engine(t));
    CHECK(peek_type(a, t) && t == Type::FileSet && host_to_engine(t) && !engine_to_host(t));
}

void refusals() {
    SetFile m;
    FileSet f;
    std::string e;
    CHECK(!decode(bytes(SetFile{1, 0, "", "/a"}), m, e) && e == "slot is empty");
    CHECK(!decode(bytes(SetFile{1, 0, "t", "a.json"}), m, e) && e == "path is not absolute");
    CHECK(!decode(bytes(SetFile{1, 0, "t", std::string("/a\0b", 4)}), m, e) &&
          e == "slot or path holds a NUL");
    CHECK(!decode(bytes(SetFile{1, 0, "t", "/" + std::string(kMaxPathBytes, 'x')}), m, e) &&
          e.find("over the cap") != std::string::npos);
    CHECK(!decode(bytes(SetFile{1, 0, std::string(kMaxKeyBytes + 1, 's'), "/a"}), m, e));
    CHECK(!decode(bytes(SetFile{1, 0, "t", "/a"}) + "x", m, e) && e.find("trailing") != std::string::npos);
    CHECK(!decode(bytes(SetFile{1, 0, "t", "/a"}).substr(0, 12), m, e) &&
          e.find("short buffer") != std::string::npos);
    CHECK(!decode(bytes(FileSet{1, 0, true, "x"}), f, e) && e == "ok with a reason");
    CHECK(!decode(bytes(FileSet{1, 0, false, ""}), f, e) && e == "a refusal without a reason");
    std::string bad = bytes(FileSet{1, 0, true, ""});
    bad[9] = 2;
    CHECK(!decode(bad, f, e) && e == "ok is not a bool");
    CHECK(!decode(bytes(FileSet{1, 0, true, ""}), m, e));  // a FileSet is not a SetFile
}

void old_wire_host_refuses_cleanly() {
    std::string reply;
    FakeFileHost old({{"target", "json", ""}}, 6);
    CHECK(old.receive(msg_hello(), reply) == FakeFileHost::Exit::Incompatible && reply.empty());
    // Past a hello it accepted, the verb is still not its own.
    FakeFileHost old2({{"target", "json", ""}}, 6);
    CHECK(old2.receive(msg_hello(6), reply) == FakeFileHost::Exit::Running);
    CHECK(old2.receive(msg_load(), reply) == FakeFileHost::Exit::Running);
    CHECK(old2.receive(bytes(SetFile{1, 0, "target", "/a.json"}), reply) == FakeFileHost::Exit::Usage);
    CHECK(old2.path("target").empty());
}

FileSet answer(FakeFileHost& h, const SetFile& m) {
    std::string reply, e;
    FileSet f;
    f.text = "no answer";
    if (h.receive(bytes(m), reply) == FakeFileHost::Exit::Running) decode(reply, f, e);
    return f;
}

void fake_host() {
    std::string reply;
    FakeFileHost early({{"target", "json", ""}});
    CHECK(early.receive(msg_hello(), reply) == FakeFileHost::Exit::Running);
    CHECK(early.receive(bytes(SetFile{1, 0, "target", "/a.json"}), reply) == FakeFileHost::Exit::Usage);

    FakeFileHost h({{"target", "json", ""}});
    CHECK(h.receive(msg_hello(), reply) == FakeFileHost::Exit::Running);
    CHECK(h.receive(msg_load(), reply) == FakeFileHost::Exit::Running);
    FileSet f = answer(h, {7, 0, "target", "/c/warm.json"});
    CHECK(f.ok && f.request == 7 && f.instance == 0 && h.path("target") == "/c/warm.json");
    f = answer(h, {8, 0, "target", "/c/warm.wav"});
    CHECK(!f.ok && f.request == 8 && f.text == "not a .json file" && h.path("target") == "/c/warm.json");
    h.refuse_next("warm2.json: not a target curve");
    f = answer(h, {9, 0, "target", "/c/warm2.json"});
    CHECK(!f.ok && f.text == "warm2.json: not a target curve" && h.path("target") == "/c/warm.json");
    f = answer(h, {10, 0, "ir", "/c/x.wav"});
    CHECK(!f.ok && f.text == "no file slot ir");
    f = answer(h, {11, 0, "target", ""});
    CHECK(f.ok && h.path("target").empty());
}

}  // namespace

int main() {
    codec_is_pinned();
    refusals();
    old_wire_host_refuses_cleanly();
    fake_host();
    if (failures == 0) std::printf("set file: ok\n");
    return failures == 0 ? 0 : 1;
}
