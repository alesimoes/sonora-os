// SPDX-License-Identifier: GPL-3.0-or-later
//
// The phone page's routes against FakeEngine (ADR-0361 sections 3 and 5): a
// wrong token, Host or Origin, a missing X-Sonora and a GET on /play are
// bare 404s; play and stop send only transport.playback_start and
// transport.playback_stop; back-to-start sends transport.return_to_zero only
// when no take runs or is ready; during a take the transport is left
// recording.
// The PCM fan-out drops a slow phone's oldest audio without touching
// another's, and refuses a fifth listener.
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "sonora/api/fake_engine.h"
#include "sonora/phone/pcm_fanout.h"
#include "sonora/phone/phone_service.h"

using namespace sonora;
using phone::HttpRequest;
using phone::HttpResponse;
using phone::PhoneService;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

const std::string kToken = "00112233445566778899aabbccddeeff";
const std::string kAuthority = "192.168.1.20:8737";

// What the helper sends, forwarded to the test's FakeEngine.
class Recorder final : public api::EngineControl {
public:
    Recorder(api::testing::FakeEngine& fake, std::vector<std::string>& sent) : fake_(fake), sent_(sent) {}
    bool connect(std::string& error) override { return fake_.connect(error); }
    const api::Hello& hello() const override { return fake_.hello(); }
    uint64_t send(const api::CommandRequest& r) override {
        sent_.push_back(r.command);
        return fake_.send(r);
    }
    uint64_t send(const api::ParameterChange& c) override {
        sent_.push_back("parameter");
        return fake_.send(c);
    }
    uint64_t send(const api::PluginParameterChange& c) override {
        sent_.push_back("plugin parameter");
        return fake_.send(c);
    }
    uint64_t submit(const api::ModelRequest& m) override {
        sent_.push_back("model");
        return fake_.submit(m);
    }
    void poll(api::Inbox& inbox) override { fake_.poll(inbox); }
    api::StateView& state() override { return fake_.state(); }

private:
    api::testing::FakeEngine& fake_;
    std::vector<std::string>& sent_;
};

struct Rig {
    uint64_t now = 1'000'000'000;
    api::testing::FakeEngine fake;
    std::vector<std::string> sent;
    uint32_t rate = 48000;
    PhoneService service;

    Rig()
        : fake(config(&now)),
          service(PhoneService::Config{kToken, kAuthority},
                  [this]() { return std::make_unique<Recorder>(fake, sent); },
                  [this]() { return rate; }) {
        settle();
    }
    static api::testing::FakeEngine::Config config(const uint64_t* now) {
        api::testing::FakeEngine::Config c;
        c.clock = [now]() { return *now; };
        return c;
    }
    // A few turns of the helper's loop, each with a publish, so the state
    // block shows what the last command did.
    void settle() {
        for (int i = 0; i < 4; ++i) {
            now += 20'000'000;
            service.tick(now);
            fake.publish();
        }
    }
    HttpResponse ask(const std::string& method, const std::string& path, const std::string& host = kAuthority,
                     bool with_header = true) {
        HttpRequest r;
        r.method = method;
        r.target = path;
        r.host = host;
        if (method == "POST" && with_header) r.x_sonora = "1";
        const HttpResponse out = service.handle(r, now);
        settle();
        return out;
    }
    std::string word() {
        const std::string line = service.state_line(now);
        return line.substr(0, line.find(' '));
    }
    api::CommandReply command(const char* id, int32_t target = -1) {
        api::CommandRequest q;
        q.command = id;
        q.target = target;
        const uint64_t seq = fake.send(q);
        api::Inbox in;
        fake.poll(in);
        fake.publish();
        for (const api::CommandReply& c : in.replies) {
            if (c.seq == seq) return c;
        }
        return api::CommandReply{seq, DispatchResult::UnknownCommand, "no reply"};
    }
};

bool bare_404(const HttpResponse& r) { return r.status == 404 && r.body.empty() && !r.stream; }

void the_routes_answer() {
    Rig rig;
    const std::string base = "/" + kToken;
    HttpResponse r = rig.ask("GET", base);
    CHECK(r.status == 200 && r.content_type.find("text/html") == 0 && r.body.find("SONORA") != std::string::npos);
    CHECK(rig.ask("GET", base + "/").status == 200);
    r = rig.ask("GET", base + "/manifest.webmanifest");
    CHECK(r.status == 200 && r.content_type == "application/manifest+json" && r.body.find("fullscreen") != std::string::npos);
    r = rig.ask("GET", base + "/icon.png");
    CHECK(r.status == 200 && r.content_type == "image/png" && r.body.compare(0, 4, "\x89PNG") == 0);
    // The assembled page carries its script.
    CHECK(rig.ask("GET", base).body.find("const SonoraBuffer") != std::string::npos);
    rig.service.set_token("ffffffffffffffffffffffffffffffff");
    CHECK(rig.ask("GET", base + "/state").status == 404);
    CHECK(rig.ask("GET", "/ffffffffffffffffffffffffffffffff/state").status == 200);
    rig.service.set_token(kToken);
    r = rig.ask("GET", base + "/state");
    CHECK(r.status == 200 && r.body.find("stopped ") == 0 && r.body.find(" 48000") != std::string::npos);
    r = rig.ask("GET", base + "/pcm");
    CHECK(r.status == 200 && r.stream && r.stream_rate == 48000);
    const std::string head = phone::response_head(r);
    CHECK(head.find("X-Sample-Rate: 48000\r\n") != std::string::npos);
    CHECK(head.find("Content-Length") == std::string::npos);
    CHECK(head.find("Cache-Control: no-store\r\n") != std::string::npos);
    CHECK(head.find("Referrer-Policy: no-referrer\r\n") != std::string::npos);
    CHECK(head.find("Access-Control") == std::string::npos);
    CHECK(rig.service.state_line(rig.now).rfind(" 48000 1") != std::string::npos);
    rig.rate = 0;
    CHECK(rig.ask("GET", base + "/pcm").status == 503);
    // The page learns it before anyone taps listen.
    CHECK(rig.service.state_line(rig.now).rfind(" 48000 0") != std::string::npos);
}

void what_is_not_ours_is_a_bare_404() {
    Rig rig;
    const std::string base = "/" + kToken;
    CHECK(bare_404(rig.ask("GET", "/00112233445566778899aabbccddeefe/state")));
    CHECK(bare_404(rig.ask("GET", "/" + kToken.substr(0, 31))));
    CHECK(bare_404(rig.ask("GET", "/")));
    CHECK(bare_404(rig.ask("GET", base + "/state", "evil.example:8737")));
    CHECK(bare_404(rig.ask("GET", base + "/state", "192.168.1.20")));
    CHECK(bare_404(rig.ask("POST", base + "/play", kAuthority, false)));
    CHECK(bare_404(rig.ask("GET", base + "/play")));
    CHECK(bare_404(rig.ask("GET", base + "/stop")));
    CHECK(bare_404(rig.ask("GET", base + "/start")));
    CHECK(bare_404(rig.ask("POST", base + "/start", kAuthority, false)));
    CHECK(bare_404(rig.ask("POST", base + "/start", "evil.example:8737")));
    CHECK(bare_404(rig.ask("POST", "/00112233445566778899aabbccddeefe/start")));
    CHECK(bare_404(rig.ask("POST", base + "/state")));
    CHECK(bare_404(rig.ask("GET", base + "/state?x=1")));
    CHECK(bare_404(rig.ask("GET", base + "/other")));

    HttpRequest foreign;
    foreign.method = "POST";
    foreign.target = base + "/play";
    foreign.host = kAuthority;
    foreign.x_sonora = "1";
    foreign.has_origin = true;
    foreign.origin = "http://evil.example";
    CHECK(bare_404(rig.service.handle(foreign, rig.now)));
    foreign.target = base + "/start";
    CHECK(bare_404(rig.service.handle(foreign, rig.now)));
    foreign.target = base + "/play";
    foreign.origin = "http://" + kAuthority;
    CHECK(rig.service.handle(foreign, rig.now).status == 200);
    rig.settle();
    rig.ask("POST", base + "/stop");
    // Only the two accepted presses reached the engine.
    CHECK(rig.sent == (std::vector<std::string>{"transport.playback_start", "transport.playback_stop"}));
}

void play_and_stop_never_touch_a_take() {
    Rig rig;
    const std::string base = "/" + kToken;
    CHECK(rig.ask("POST", base + "/play").status == 200);
    CHECK(rig.word() == "rolling");
    CHECK(rig.ask("POST", base + "/stop").status == 200);
    CHECK(rig.word() == "stopped");

    CHECK(rig.command("track.toggle_arm", 0).result == DispatchResult::Ok);
    CHECK(rig.command("transport.record_ready").result == DispatchResult::Ok);
    rig.settle();
    CHECK(rig.word() == "ready");
    rig.ask("POST", base + "/play");
    CHECK(rig.word() == "ready");
    rig.ask("POST", base + "/stop");
    CHECK(rig.word() == "ready");
    CHECK(rig.command("transport.record_ready").result == DispatchResult::Ok);

    CHECK(rig.command("transport.record").result == DispatchResult::Ok);
    rig.settle();
    CHECK(rig.word() == "recording");
    const int32_t take = rig.fake.state().transport().take;
    rig.ask("POST", base + "/play");
    rig.ask("POST", base + "/stop");
    CHECK(rig.word() == "recording");
    CHECK(rig.fake.state().transport().take == take);
    for (const std::string& id : rig.sent) {
        CHECK(id == "transport.playback_start" || id == "transport.playback_stop");
    }
}

uint64_t playhead(Rig& rig) {
    const std::string line = rig.service.state_line(rig.now);
    return std::stoull(line.substr(line.find(' ') + 1));
}

void back_to_start_moves_the_playhead_and_never_around_a_take() {
    Rig rig;
    const std::string base = "/" + kToken;
    const auto a_second_passes = [&rig]() {
        rig.now += 1'000'000'000;
        rig.settle();
    };
    rig.ask("POST", base + "/play");
    a_second_passes();
    rig.ask("POST", base + "/stop");
    CHECK(playhead(rig) > 24000);
    CHECK(rig.ask("POST", base + "/start").status == 200);
    CHECK(rig.word() == "stopped" && playhead(rig) == 0);

    // Rolling, it keeps rolling from the start.
    rig.ask("POST", base + "/play");
    a_second_passes();
    rig.ask("POST", base + "/start");
    CHECK(rig.word() == "rolling" && playhead(rig) < 24000);
    a_second_passes();
    rig.ask("POST", base + "/stop");

    CHECK(rig.command("track.toggle_arm", 0).result == DispatchResult::Ok);
    CHECK(rig.command("transport.record_ready").result == DispatchResult::Ok);
    rig.settle();
    const uint64_t ready_at = playhead(rig);
    CHECK(ready_at > 0);
    std::size_t sent = rig.sent.size();
    CHECK(rig.ask("POST", base + "/start").status == 200);
    CHECK(rig.sent.size() == sent && rig.word() == "ready" && playhead(rig) == ready_at);
    CHECK(rig.command("transport.record_ready").result == DispatchResult::Ok);

    CHECK(rig.command("transport.record").result == DispatchResult::Ok);
    a_second_passes();
    sent = rig.sent.size();
    rig.ask("POST", base + "/start");
    CHECK(rig.sent.size() == sent && rig.word() == "recording");
}

void a_dead_engine_reads_offline() {
    Rig rig;
    CHECK(rig.word() == "stopped");
    rig.fake.die();
    rig.now += 20'000'000'000;
    rig.service.tick(rig.now);
    CHECK(rig.word() == "offline");
}

void a_slow_listener_loses_its_oldest_audio_only() {
    phone::PcmFanout fan(4 * 4096);
    const int slow = fan.add();
    const int fast = fan.add();
    CHECK(slow >= 0 && fast >= 0 && slow != fast);
    std::string block;
    int received = 0;
    for (int i = 0; i < 40; ++i) {
        fan.push(std::string(4096, static_cast<char>(i)));
        while (fan.next(fast, block)) {
            CHECK(block.size() == 4096 && block[0] == static_cast<char>(received));
            ++received;
        }
    }
    CHECK(received == 40 && fan.dropped_blocks(fast) == 0);
    CHECK(fan.queued_bytes(slow) <= 4 * 4096 && fan.dropped_blocks(slow) == 36);
    // What is left is the newest: the phone hears now, not a backlog.
    CHECK(fan.next(slow, block) && block[0] == static_cast<char>(36));
}

// A Wi-Fi retransmission holds TCP for up to about half a second: the helper
// must keep that audio for the phone, at 48 and at 96 kHz.
void a_wifi_stall_loses_no_audio() {
    for (const uint32_t rate : {48000u, 96000u}) {
        phone::PcmFanout fan(phone::listener_queue_bytes(96000));
        const int id = fan.add();
        const std::string block(256 * 4, 'x');
        const std::size_t stalled = rate * 3 / 256;   // three seconds unread
        for (std::size_t i = 0; i < stalled; ++i) fan.push(block);
        CHECK(fan.dropped_blocks(id) == 0);
        std::string out;
        std::size_t got = 0;
        while (fan.next(id, out)) ++got;
        CHECK(got == stalled);
    }
}

// The page's stats line reaches the sink as one printable line, only with
// the token and X-Sonora, and never by GET.
void the_stats_line_is_kept() {
    Rig rig;
    std::vector<std::string> lines;
    rig.service.set_stats_sink([&lines](const std::string& l) { lines.push_back(l); });
    const std::string base = "/" + kToken;
    HttpRequest r;
    r.method = "POST";
    r.target = base + "/stats";
    r.host = kAuthority;
    r.x_sonora = "1";
    r.body = std::string("underruns=2 ua=a\nb\x01");
    CHECK(rig.service.handle(r, rig.now).status == 200);
    CHECK(lines.size() == 1 && lines[0] == "underruns=2 ua=a?b?");
    r.x_sonora.clear();
    CHECK(rig.service.handle(r, rig.now).status == 404);
    r.x_sonora = "1";
    r.target = "/ffeeddccbbaa99887766554433221100/stats";
    CHECK(rig.service.handle(r, rig.now).status == 404);
    CHECK(rig.ask("GET", base + "/stats").status == 404);
    CHECK(lines.size() == 1);
}

void a_fifth_listener_is_refused() {
    phone::PcmFanout fan(4096);
    for (int i = 0; i < phone::kMaxListeners; ++i) CHECK(fan.add() >= 0);
    CHECK(fan.add() == -1 && fan.listeners() == 4);
    fan.remove(2);
    CHECK(fan.add() == 2);
}

void samples_convert_and_clamp() {
    const float in[] = {0.0f, 1.0f, -1.0f, 2.0f, -2.0f, 0.5f};
    std::string out;
    phone::append_s16le(in, 6, out);
    CHECK(out.size() == 12);
    const auto at = [&out](int i) {
        return static_cast<int16_t>(static_cast<uint8_t>(out[2 * i]) | (static_cast<uint8_t>(out[2 * i + 1]) << 8));
    };
    CHECK(at(0) == 0 && at(1) == 32767 && at(2) == -32767 && at(3) == 32767 && at(4) == -32767);
    CHECK(at(5) == 16384 || at(5) == 16383);
}

}  // namespace

int main() {
    the_routes_answer();
    what_is_not_ours_is_a_bare_404();
    play_and_stop_never_touch_a_take();
    back_to_start_moves_the_playhead_and_never_around_a_take();
    a_dead_engine_reads_offline();
    a_slow_listener_loses_its_oldest_audio_only();
    a_fifth_listener_is_refused();
    a_wifi_stall_loses_no_audio();
    the_stats_line_is_kept();
    samples_convert_and_clamp();
    if (failures != 0) return 1;
    std::printf("phone_service: ok\n");
    return 0;
}
