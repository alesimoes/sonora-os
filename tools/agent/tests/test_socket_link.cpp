// SPDX-License-Identifier: GPL-3.0-or-later
//
// SocketEngineLink against a listener played by this test on a private
// endpoint: the Hello with its state block, the version gate, the
// capability list, and a request answered by its own sequence number past
// an event and a stale reply. Every wait is a blocking receive with a
// bound, never a sleep.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>

#include "../bridge/socket_engine_link.h"
#include "fakes.h"
#include "sonora/api/state_block.h"
#include "sonora/api/wire.h"
#include "sonora/command.h"
#include "sonora/platform/ipc.h"

using namespace sonora;
using agent::bridge::EngineLink;
using agent::bridge::SocketEngineLink;

namespace {

constexpr int kWaitMs = 5000;

bool send_message(platform::ControlChannel& ch, const std::string& bytes,
                  const platform::SharedRegion* region) {
    std::vector<std::string> frames;
    std::string error;
    if (!api::wire::split_frames(bytes, frames, error)) return false;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const platform::IoStatus s = (i == 0 && region)
                                         ? ch.send_with_region(frames[i], *region, kWaitMs, error)
                                         : ch.send(frames[i], kWaitMs, error);
        if (s != platform::IoStatus::Ok) return false;
    }
    return true;
}

bool receive_message(platform::ControlChannel& ch, std::string& message) {
    api::wire::Reassembler r;
    std::string frame, error;
    for (;;) {
        if (ch.receive(frame, api::wire::kMaxFrameBytes, nullptr, kWaitMs, error) !=
            platform::IoStatus::Ok)
            return false;
        const auto res = r.add(frame, message, error);
        if (res == api::wire::Reassembler::Result::Complete) return true;
        if (res == api::wire::Reassembler::Result::Error) return false;
    }
}

std::string hello_bytes(uint32_t protocol) {
    api::Hello h;
    h.protocol_version = protocol;
    h.state_layout_version = api::kStateLayoutVersion;
    h.capabilities = {"agent.control"};
    std::string out;
    api::wire::encode(h, out);
    return out;
}

// A session file is what agent.read answers with; this stands for a big one.
const std::string kBigSession(std::size_t{2} << 20, 's');

enum class Answer { Nothing, Refusal, BigSession, Garbled };

struct FakeEngineProcess {
    std::string endpoint;
    std::unique_ptr<platform::ControlListener> listener;
    api::CommandRequest got;
    bool served = false;

    explicit FakeEngineProcess(const std::string& ep) : endpoint(ep) {
        std::string error;
        listener = platform::ControlListener::listen(endpoint, error);
        if (!listener) std::fprintf(stderr, "listen: %s\n", error.c_str());
    }
    ~FakeEngineProcess() {
        listener.reset();   // removes the socket file
        const std::size_t slash = endpoint.rfind('/');
        if (slash != std::string::npos) rmdir(endpoint.substr(0, slash).c_str());
    }

    // Says hello, then answers one request: an event and a reply to an
    // older sequence first, which the client must skip.
    void serve(uint32_t protocol, Answer answer) {
        std::string error, message;
        std::unique_ptr<platform::ControlChannel> ch = listener->accept(kWaitMs, error);
        if (!ch) return;
        std::string err;
        auto region = platform::SharedRegion::create("agent-test-state", 4096, err);
        if (!region || !send_message(*ch, hello_bytes(protocol), region.get())) return;
        if (answer == Answer::Nothing) {
            // Hold the connection until the client hangs up.
            ch->receive(message, api::wire::kMaxFrameBytes, nullptr, kWaitMs, error);
            return;
        }
        if (!receive_message(*ch, message) || !api::wire::decode(message, got, error)) return;
        api::EngineEvent event;
        event.text = "unrelated";
        std::string bytes;
        api::wire::encode(event, bytes);
        send_message(*ch, bytes, nullptr);
        api::CommandReply stale;
        stale.seq = got.seq + 100;
        stale.message = "not yours";
        bytes.clear();
        api::wire::encode(stale, bytes);
        send_message(*ch, bytes, nullptr);
        api::CommandReply reply;
        reply.seq = got.seq;
        reply.result = DispatchResult::Failed;
        reply.message = api::kAgentBusy;
        if (answer == Answer::BigSession) {
            reply.result = DispatchResult::Ok;
            reply.message = kBigSession;
        }
        bytes.clear();
        api::wire::encode(reply, bytes);
        if (answer == Answer::Garbled) bytes.pop_back();
        served = send_message(*ch, bytes, nullptr);
        ch->receive(message, api::wire::kMaxFrameBytes, nullptr, kWaitMs, error);
    }
};

std::string private_endpoint() {
    char dir[] = "/tmp/sonora-agent-link-XXXXXX";
    if (!mkdtemp(dir)) return {};
    return std::string(dir) + "/engine.sock";
}

int test_hello_and_request() {
    FakeEngineProcess engine(private_endpoint());
    CHECK(engine.listener);
    std::thread t([&] { engine.serve(api::kProtocolVersion, Answer::Refusal); });
    SocketEngineLink::Options o;
    o.endpoint = engine.endpoint;
    o.hello_timeout_ms = kWaitMs;
    o.reply_timeout_ms = kWaitMs;
    {
        SocketEngineLink link(o);
        const bool up = link.ensure_connected();
        std::string text;
        const EngineLink::Reply r = up ? link.request(api::kCommandAgentBegin, "arg", text)
                                       : EngineLink::Reply::Lost;
        if (!up) std::fprintf(stderr, "connect: %s\n", link.last_error().c_str());
        t.join();
        CHECK(up);
        CHECK(link.has_capability("agent.control"));
        CHECK(!link.has_capability("agent.other"));
        CHECK(r == EngineLink::Reply::Refused);
        CHECK(text == api::kAgentBusy);
        CHECK(engine.served && engine.got.command == "agent.begin" && engine.got.argument == "arg");
    }
    return 0;
}

// One agent.read against an engine that answers `answer`.
struct Read {
    EngineLink::Reply reply = EngineLink::Reply::Lost;
    std::string text;
};

bool read_once(Answer answer, Read& out) {
    FakeEngineProcess engine(private_endpoint());
    if (!engine.listener) return false;
    std::thread t([&] { engine.serve(api::kProtocolVersion, answer); });
    SocketEngineLink::Options o;
    o.endpoint = engine.endpoint;
    o.hello_timeout_ms = kWaitMs;
    o.reply_timeout_ms = kWaitMs;
    {
        SocketEngineLink link(o);
        out.reply = link.request(api::kCommandAgentRead, "agent:1", out.text);
    }
    t.join();
    return true;
}

int test_a_large_session_is_read() {
    Read got;
    CHECK(read_once(Answer::BigSession, got));
    CHECK(got.reply == EngineLink::Reply::Ok);
    CHECK(got.text == kBigSession);
    return 0;
}

// Skipping it left the caller to wait out the deadline and blame the engine.
int test_a_reply_that_does_not_parse_says_why() {
    Read got;
    CHECK(read_once(Answer::Garbled, got));
    CHECK(got.reply == EngineLink::Reply::Lost);
    CHECK(got.text.find("does not parse") != std::string::npos);
    return 0;
}

// The engine gives a measure render 120 s (kAgentMeasureLimitMs, a module
// this one may not include) and then answers, keeping the job. Giving up
// first drops the link, and the engine ends the job with it.
int test_the_engine_answers_before_the_link_gives_up() {
    CHECK(SocketEngineLink::Options{}.reply_timeout_ms > 120000);
    return 0;
}

int test_version_mismatch_is_refused() {
    FakeEngineProcess engine(private_endpoint());
    CHECK(engine.listener);
    std::thread t([&] { engine.serve(api::kProtocolVersion - 1, Answer::Nothing); });
    SocketEngineLink::Options o;
    o.endpoint = engine.endpoint;
    o.hello_timeout_ms = kWaitMs;
    bool up = true;
    std::string why;
    {
        SocketEngineLink link(o);
        up = link.ensure_connected();
        why = link.last_error();
    }   // hangs up, which ends the engine's wait
    t.join();
    CHECK(!up);
    CHECK(!why.empty());
    return 0;
}

int test_no_engine() {
    SocketEngineLink::Options o;
    o.endpoint = private_endpoint();
    SocketEngineLink link(o);
    rmdir(o.endpoint.substr(0, o.endpoint.rfind('/')).c_str());
    CHECK(!link.ensure_connected());
    std::string text;
    CHECK(link.request(api::kCommandAgentBegin, "x", text) == EngineLink::Reply::Lost);
    CHECK(!text.empty());
    return 0;
}

}  // namespace

int main() {
    if (!platform::ipc_supported()) {
        std::puts("agent_socket_link: no IPC on this platform, skipped");
        return 0;
    }
    int failed = 0;
    failed += test_hello_and_request();
    failed += test_the_engine_answers_before_the_link_gives_up();
    failed += test_a_large_session_is_read();
    failed += test_a_reply_that_does_not_parse_says_why();
    failed += test_version_mismatch_is_refused();
    failed += test_no_engine();
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("agent_socket_link: ok");
    return 0;
}
