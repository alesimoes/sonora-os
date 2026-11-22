// SPDX-License-Identifier: GPL-3.0-or-later
//
// about.get (ADR-0343, protocol 112): the about.info text's round trip and
// refusals, and the fake engine under the conformance check, opted in and
// not.
#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>

#include "sonora/api/about.h"
#include "sonora/api/conformance.h"
#include "sonora/api/fake_engine.h"

using namespace sonora::api;
using sonora::DispatchResult;
using sonora::api::testing::FakeEngine;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

AboutInfo sample() {
    AboutInfo a;
    a.version = "1.2.3+4.gabcdef1";
    a.build_id = "20261122.abcdef123-dirty";
    a.commit_date = "2026-11-22";
    a.channel = kChannelDeb;
    a.protocol = kProtocolVersion;
    a.license = "GPL-3.0-or-later";
    return a;
}

bool refused(const std::string& text, const char* needle) {
    AboutInfo out;
    std::string why;
    const bool ok = decode_about_info(text, out, why);
    if (ok || why.find(needle) == std::string::npos) {
        std::fprintf(stderr, "  decoding \"%s\": ok=%d why=\"%s\"\n", text.c_str(), ok,
                     why.c_str());
        return false;
    }
    return true;
}

void version() { CHECK(kProtocolVersion == 113); }

void round_trip() {
    AboutInfo a = sample();
    CHECK(validate_about_info(a).empty());
    AboutInfo back;
    std::string why;
    CHECK(decode_about_info(encode_about_info(a), back, why) && back == a);
    CHECK(encode_about_info(a).rfind("about.info=1\nversion=1.2.3+4.gabcdef1\n", 0) == 0);
    a.image_build_id = "20261120.123456789";
    a.channel = kChannelImage;
    CHECK(decode_about_info(encode_about_info(a), back, why) && back == a);
}

void validation() {
    AboutInfo a = sample();
    a.channel = "snap";
    CHECK(validate_about_info(a).find("channel") != std::string::npos);
    a = sample();
    a.version.clear();
    CHECK(validate_about_info(a).find("version is empty") != std::string::npos);
    a = sample();
    a.protocol = 0;
    CHECK(validate_about_info(a).find("protocol") != std::string::npos);
    a = sample();
    a.build_id = "a\nb";
    CHECK(validate_about_info(a).find("build_id holds byte 10") != std::string::npos);
    a = sample();
    a.license = "a=b";
    CHECK(!validate_about_info(a).empty());
    a = sample();
    a.commit_date = std::string(kMaxAboutFieldBytes + 1, '1');
    CHECK(validate_about_info(a).find("over the cap") != std::string::npos);
    // An empty image build id is the usual case, not a refusal.
    CHECK(validate_about_info(sample()).empty());
}

void decode_refusals() {
    const std::string good = encode_about_info(sample());
    CHECK(refused("", "empty"));
    CHECK(refused("version=1\n", "does not start"));
    CHECK(refused("about.info=0\n", "does not start"));
    CHECK(refused("about.info=1\nversion\n", "no '='"));
    CHECK(refused(good + "version=2\n", "twice"));
    std::string no_license = good;
    no_license.erase(no_license.find("license="), std::string("license=GPL-3.0-or-later\n").size());
    CHECK(refused(no_license, "no license"));
    std::string bad_protocol = good;
    bad_protocol.replace(bad_protocol.find("protocol=") + 9, 3, "1x2");
    CHECK(refused(bad_protocol, "not a number"));
    CHECK(refused(good + std::string(kMaxAboutInfoBytes, 'x'), "over the cap"));
    // A later text format adds keys this decoder skips.
    AboutInfo out;
    std::string why;
    std::string later = good;
    later.replace(0, std::string("about.info=1").size(), "about.info=2");
    CHECK(decode_about_info(later + "os=Linux\n", out, why) && out == sample());
}

// The fake announces "about" by default, as the engine does; an engine
// before about.get is the fake without it.
void drop_about(FakeEngine::Config& cfg) {
    auto& caps = cfg.capabilities;
    caps.erase(std::remove(caps.begin(), caps.end(), std::string(kCapabilityAbout)), caps.end());
}

class AboutRig final : public conformance::Rig {
public:
    explicit AboutRig(bool opt_in) : opt_in_(opt_in) {}
    const char* name() const override { return opt_in_ ? "FakeEngine+about" : "FakeEngine"; }
    std::unique_ptr<EngineControl> make(uint32_t protocol, uint32_t layout) override {
        FakeEngine::Config cfg;
        cfg.tracks = 2;
        cfg.protocol_version = protocol;
        cfg.state_layout_version = layout;
        cfg.clock = [this]() { return now_; };
        if (!opt_in_) drop_about(cfg);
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

void fake_engine() {
    AboutRig with(true);
    CHECK(conformance::check_about(with) == 0);
    AboutRig without(false);
    CHECK(conformance::check_about(without) == 0);

    // Without the capability the command is not the engine's: refused as unknown.
    FakeEngine::Config cfg;
    cfg.tracks = 2;
    drop_about(cfg);
    FakeEngine plain(cfg);
    std::string error;
    CHECK(plain.connect(error));
    CommandRequest r;
    r.command = kCommandAboutGet;
    const uint64_t seq = plain.send(r);
    Inbox in;
    plain.poll(in);
    CHECK(in.replies.size() == 1 && in.replies[0].seq == seq &&
          in.replies[0].result != DispatchResult::Ok);

    // The scripted info, with Hello's protocol whatever the script said.
    cfg.capabilities.push_back(kCapabilityAbout);
    cfg.about = sample();
    cfg.about.protocol = 7;
    FakeEngine scripted(cfg);
    CHECK(scripted.connect(error));
    const uint64_t s2 = scripted.send(r);
    Inbox in2;
    scripted.poll(in2);
    AboutInfo got;
    CHECK(in2.replies.size() == 1 && in2.replies[0].seq == s2 &&
          in2.replies[0].result == DispatchResult::Ok &&
          decode_about_info(in2.replies[0].message, got, error) && got == sample());

    // A script that could not go on the wire is a Failed reply, not bad text.
    cfg.about.channel = "nightly";
    FakeEngine broken(cfg);
    CHECK(broken.connect(error));
    broken.send(r);
    Inbox in3;
    broken.poll(in3);
    CHECK(in3.replies.size() == 1 && in3.replies[0].result == DispatchResult::Failed &&
          in3.replies[0].message.find("channel") != std::string::npos);
}

}  // namespace

int main() {
    version();
    round_trip();
    validation();
    decode_refusals();
    fake_engine();
    if (failures == 0) std::printf("about wire: ok\n");
    return failures == 0 ? 0 : 1;
}
