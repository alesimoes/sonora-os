// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <map>

#include "sonora/alsa_holder.h"

namespace {

using sonora::alsa::Holder;

int failed = 0;

void expect(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failed;
    }
}

// A System whose procfs is a map of canned files.
class ProcFake final : public sonora::alsa::System {
public:
    std::map<std::string, std::string> files;
    std::vector<sonora::alsa::CardInfo> cards() override { return {}; }
    std::unique_ptr<sonora::alsa::Duplex> make_duplex() override { return nullptr; }
    std::string read_text(const std::string& path) override {
        const auto it = files.find(path);
        return it == files.end() ? std::string() : it->second;
    }
};

const char* kRunning = "state: RUNNING\nowner_pid   : 2345\ntrigger_time: 1.0\n";

// Runs the open path's two steps the way AlsaDuplex does.
std::string hint_for(ProcFake& sys, const char* pcm, bool capture) {
    Holder h;
    if (!sonora::alsa::find_holder(sys, pcm, capture, h)) return {};
    return sonora::alsa::holder_hint(h);
}

void holder_case(const char* comm, const char* contains, const char* what) {
    ProcFake sys;
    sys.files["/proc/asound/UMC1820/pcm0c/sub0/status"] = kRunning;
    sys.files["/proc/asound/UMC1820/pcm0p/sub0/status"] = "closed\n";
    sys.files["/proc/2345/comm"] = std::string(comm) + "\n";
    const std::string hint = hint_for(sys, "hw:CARD=UMC1820,DEV=0", true);
    expect(hint.find("in use by " + std::string(comm) + " (pid 2345)") != std::string::npos, what);
    expect(hint.find(contains) != std::string::npos, what);
}

void test_holders() {
    holder_case("pipewire", "systemctl --user stop pipewire.socket pipewire-pulse.socket "
                            "pipewire.service pipewire-pulse.service wireplumber.service",
                "pipewire");
    holder_case("wireplumber", "wireplumber.service", "wireplumber");
    holder_case("pulseaudio", "pulseaudio.socket", "pulseaudio");
    holder_case("jackd", "jack_control stop", "jackd");
    // An unknown program: pid and name, no command to guess.
    ProcFake sys;
    sys.files["/proc/asound/UMC1820/pcm0c/sub0/status"] = kRunning;
    sys.files["/proc/2345/comm"] = "ardour\n";
    expect(hint_for(sys, "hw:CARD=UMC1820,DEV=0", true) == "; in use by ardour (pid 2345)",
           "unknown holder: pid and comm only");
}

void test_direction_and_index() {
    ProcFake sys;
    // Only playback is held; a capture open that failed still finds it.
    sys.files["/proc/asound/card1/pcm0p/sub0/status"] = kRunning;
    sys.files["/proc/2345/comm"] = "pipewire\n";
    expect(!hint_for(sys, "hw:1,0", true).empty(), "numeric card reads cardN, other direction");
    expect(hint_for(sys, "hw:CARD=Other,DEV=0", true).empty(), "another card is not blamed");
}

void test_no_holder() {
    ProcFake sys;
    expect(hint_for(sys, "hw:CARD=UMC1820,DEV=0", true).empty(), "no procfs: nothing");
    sys.files["/proc/asound/UMC1820/pcm0c/sub0/status"] = "closed\n";
    sys.files["/proc/asound/UMC1820/pcm0p/sub0/status"] = "closed\n";
    expect(hint_for(sys, "hw:CARD=UMC1820,DEV=0", true).empty(), "closed: nothing");
    sys.files["/proc/asound/UMC1820/pcm0c/sub0/status"] = kRunning;
    expect(hint_for(sys, "hw:CARD=UMC1820,DEV=0", true).empty(), "pid without comm: nothing");
}

// The default System reads nothing, so an error other than EBUSY, which never
// asks, and a System without procfs both leave the message as it was.
void test_default_reader() {
    class Bare final : public sonora::alsa::System {
    public:
        std::vector<sonora::alsa::CardInfo> cards() override { return {}; }
        std::unique_ptr<sonora::alsa::Duplex> make_duplex() override { return nullptr; }
    } bare;
    Holder h;
    expect(!sonora::alsa::find_holder(bare, "hw:CARD=X,DEV=0", true, h), "default reads nothing");
}

}  // namespace

int main() {
    test_holders();
    test_direction_and_index();
    test_no_holder();
    test_default_reader();
    if (failed == 0) std::printf("alsa_holder: all passed\n");
    return failed == 0 ? 0 : 1;
}
