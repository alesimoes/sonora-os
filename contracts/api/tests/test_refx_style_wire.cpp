// SPDX-License-Identifier: GPL-3.0-or-later
//
// mix.refx.register (ADR-0349, protocol 116): the argument round-trips to the
// same doubles under any locale, every malformed text is refused with a
// reason and nothing is clamped or defaulted, the command is an Engine
// command taking an argument, and the fake announces it only beside
// mix.assist and keeps what it was sent.
#include <algorithm>
#include <clocale>
#include <cstdio>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/api/mix_assist.h"
#include "sonora/api/refx_style.h"
#include "sonora/command.h"

using namespace sonora::api;
using sonora::DispatchResult;
using sonora::api::testing::FakeEngine;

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

RefStyleRegistration plate() {
    RefStyleRegistration s;
    s.tag = "r0123456789ab";
    s.decay_s = 1.6180339887498949;
    s.predelay_ms = 12.5;
    s.size = 0.7;
    s.low_cut_hz = 150.0;
    s.high_cut_hz = 9000.0;
    s.width = 1.0;
    s.wet_db = -13.979400086720377;
    return s;
}

void command_and_version() {
    CHECK(kProtocolVersion == 119);
    const sonora::CommandSpec* c = sonora::find_command(kCommandRegisterRefStyle);
    CHECK(c != nullptr && c->takes_argument && sonora::is_engine_command(c->id));
    // Capability-gated beside mix.plan.propose: not in the always-on list.
    for (const std::string& id : FakeEngine::engine_commands()) CHECK(id != kCommandRegisterRefStyle);
    const CommandRequest r = register_ref_style_request(plate());
    CHECK(r.command == std::string("mix.refx.register"));
}

void round_trips() {
    RefStyleRegistration back;
    std::string why;
    CHECK(decode_ref_style(encode_ref_style(plate()), back, why) && back == plate());
    // Out of Sonora Reverb's range is still a number: the engine refuses it,
    // the wire carries it unchanged.
    RefStyleRegistration odd = plate();
    odd.decay_s = 1e-300;
    odd.wet_db = -400.0;
    odd.width = 7.0;
    CHECK(decode_ref_style(encode_ref_style(odd), back, why) && back == odd);
    // The keys may come in any order.
    CHECK(decode_ref_style("wet_db=-18;width=1;high_cut_hz=8000;low_cut_hz=200;size=0.5;"
                           "predelay_ms=20;decay_s=1.2;tag=abc_1",
                           back, why) &&
          back.tag == "abc_1" && back.decay_s == 1.2 && back.wet_db == -18.0);
}

// A comma-decimal locale, as the interface may run under: the text stays
// '.', and the same doubles come back.
void locale_does_not_leak() {
    const char* names[] = {"de_DE.UTF-8", "pt_BR.UTF-8", "fr_FR.UTF-8"};
    const char* set = nullptr;
    for (const char* n : names)
        if ((set = std::setlocale(LC_NUMERIC, n)) != nullptr) break;
    if (set == nullptr) {
        std::fprintf(stderr, "  no comma locale installed; locale case not run\n");
        return;
    }
    const std::string text = encode_ref_style(plate());
    CHECK(text.find(',') == std::string::npos && mentions(text, "decay_s=1.6180339887498949"));
    RefStyleRegistration back;
    std::string why;
    CHECK(decode_ref_style(text, back, why) && back == plate());
    std::setlocale(LC_NUMERIC, "C");
}

void refuses(const std::string& text, const char* word) {
    RefStyleRegistration back = plate();
    std::string why;
    CHECK(!decode_ref_style(text, back, why) && mentions(why, word));
    CHECK(back == plate());   // untouched on a refusal
}

void malformed_is_refused() {
    const std::string ok = encode_ref_style(plate());
    const std::string rest = ok.substr(ok.find(';'));
    refuses("", "is not key=value");
    refuses("tag=../etc" + rest, "tag");
    refuses("tag=R1" + rest, "tag");
    refuses("tag=" + std::string(28, 'a') + rest, "tag");
    refuses("tag=" + rest, "tag");
    refuses(rest.substr(1), "no tag");
    refuses(ok + ";tag=x", "tag given twice");
    refuses(ok + ";size=0.5", "size given twice");
    refuses(ok + ";path=/home/x.wav", "unknown key \"path\"");
    refuses("tag=abc;decay_s=1.2", "no predelay_ms");
    for (const char* bad : {"nan", "inf", "-inf", "1e999", "1,5", "0x10", " 1", "", "1.2.3"}) {
        std::string t = ok;
        const std::size_t at = t.find("size=") + 5;
        t.replace(at, t.find(';', at) - at, bad);
        refuses(t, "size is a finite number");
    }
}

struct Rig {
    FakeEngine e;
    Inbox in;
    std::string error;

    explicit Rig(bool capable) : e(config(capable)) { CHECK(e.connect(error)); }

    static FakeEngine::Config config(bool capable) {
        FakeEngine::Config c;
        c.tracks = 2;
        if (capable) c.capabilities.push_back(kCapabilityMixAssist);
        return c;
    }

    bool announces(const char* id) const {
        const auto& impl = e.hello().implemented_commands;
        return std::find(impl.begin(), impl.end(), id) != impl.end();
    }

    CommandReply send(const CommandRequest& r) {
        const uint64_t seq = e.send(r);
        in.clear();
        e.poll(in);
        for (const CommandReply& c : in.replies)
            if (c.seq == seq) return c;
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply", 0};
    }
};

void fake_engine() {
    {
        Rig rig(false);
        CHECK(!rig.announces(kCommandRegisterRefStyle));
        CHECK(rig.send(register_ref_style_request(plate())).result == DispatchResult::NotImplemented);
    }
    Rig rig(true);
    CHECK(rig.announces(kCommandRegisterRefStyle));
    CommandReply c = rig.send(register_ref_style_request(plate()));
    CHECK(c.result == DispatchResult::Ok && c.message == "refx:r0123456789ab");
    CHECK(rig.e.ref_styles().size() == 1 && rig.e.ref_styles()[0] == plate());
    CommandRequest bad = register_ref_style_request(plate());
    bad.argument += ";audio=x";
    c = rig.send(bad);
    CHECK(c.result == DispatchResult::Failed && mentions(c.message, "unknown key"));
    CHECK(rig.e.ref_styles().size() == 1);
}

}  // namespace

int main() {
    command_and_version();
    round_trips();
    locale_does_not_leak();
    malformed_is_refused();
    fake_engine();
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("refx style wire: ok");
    return 0;
}
