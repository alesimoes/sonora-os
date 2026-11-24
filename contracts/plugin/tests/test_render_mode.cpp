// SPDX-License-Identifier: GPL-3.0-or-later
// SetRenderMode, HostControl wire 6 (ADR-0305): the codec and its golden
// bytes, the ordering rule, a wire 5 host refusing the wire 6 hello, and the
// fake host's two modes driven by a render loop that waits (no block ever
// missed, a hang aborts on a pass budget standing in for the wall timeout)
// and by a live loop that does not wait.
#include "fake_render_host.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace sonora::plugin;
using namespace sonora::plugin::control;
using sonora::plugin::testing::FakeRenderHost;

static_assert(kHostWireVersion == 7, "SetRenderMode is wire 6; wire 7 (SetFile) keeps it");

namespace {

int failures = 0;
#define CHECK(cond)                                                           \
    do {                                                                      \
        if (!(cond)) {                                                        \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

struct Region {
    std::vector<unsigned char> storage;
    void* base;
    explicit Region(std::size_t size) : storage(size + kCacheLine, 0) {
        const std::size_t pad =
            (kCacheLine - reinterpret_cast<std::uintptr_t>(storage.data()) % kCacheLine) % kCacheLine;
        base = storage.data() + pad;
    }
};

constexpr uint32_t kFrames = 64;

struct Channel {
    Layout layout = make_layout(1, kFrames, 1);
    Region region{layout.region_size};
    ChannelHeader* h;
    EngineChannel e = make_engine_channel(kFrames);
    Channel() {
        const uint32_t counts[1] = {1};
        h = init_header(region.base, layout, 48000, kFrames, 1, counts, 0);
    }
    void write_input(float v) {
        float* in = input_plane(region.base, layout, 0);
        for (uint32_t i = 0; i < kFrames; ++i) in[i] = v;
    }
    float output() { return output_plane(region.base, layout, 0)[kFrames - 1]; }
};

std::string msg_hello(uint32_t wire = kHostWireVersion) {
    EngineHello h;
    h.wire_version = wire;
    std::string b;
    encode(h, b);
    return b;
}

std::string msg_render(bool on = true) {
    std::string b;
    encode(SetRenderMode{on}, b);
    return b;
}

std::string msg_load() {
    Load l;
    std::string b;
    encode(l, b);
    return b;
}

void codec_is_pinned() {
    std::string b = msg_render(true);
    CHECK(b == std::string("\x09\x01", 2));
    CHECK(msg_render(false) == std::string("\x09\x00", 2));
    SetRenderMode m{false};
    std::string e;
    CHECK(decode(b, m, e) && m.render);
    CHECK(!decode(std::string("\x09", 1), m, e));
    CHECK(!decode(std::string("\x09\x02", 2), m, e) && e == "render is not a bool");
    CHECK(!decode(std::string("\x09\x01\x00", 3), m, e) && e.find("trailing") != std::string::npos);
    CHECK(!decode(std::string("\x08\x01", 2), m, e));
    Type t;
    CHECK(peek_type(b, t) && t == Type::SetRenderMode);
    CHECK(engine_to_host(Type::SetRenderMode) && !host_to_engine(Type::SetRenderMode));
}

void ordering_is_enforced() {
    {
        RenderModeGate g;
        CHECK(!g.accept(Type::SetRenderMode));  // before EngineHello
    }
    {
        RenderModeGate g;
        CHECK(g.accept(Type::EngineHello) && g.accept(Type::SetRenderMode));
        CHECK(!g.accept(Type::SetRenderMode));  // a second one
        CHECK(g.accept(Type::Load));
    }
    {
        RenderModeGate g;
        CHECK(g.accept(Type::EngineHello) && g.accept(Type::Load));
        CHECK(!g.accept(Type::SetRenderMode));  // after Load
    }
    FakeRenderHost late;
    CHECK(late.receive(msg_hello()) == FakeRenderHost::Exit::Running);
    CHECK(late.receive(msg_load()) == FakeRenderHost::Exit::Running);
    CHECK(late.receive(msg_render()) == FakeRenderHost::Exit::Usage);
}

void old_wire_host_refuses_cleanly() {
    FakeRenderHost old(5);
    CHECK(old.receive(msg_hello()) == FakeRenderHost::Exit::Incompatible);
    CHECK(!old.sent_hello() && !old.render());
    // Even past the hello (an engine that ignored the version), the type is
    // unknown to it: a protocol error, never a silently live render.
    FakeRenderHost old2(5);
    CHECK(old2.receive(msg_hello(5)) == FakeRenderHost::Exit::Running);
    CHECK(old2.receive(msg_render()) == FakeRenderHost::Exit::Usage);
    CHECK(!old2.render());
}

FakeRenderHost render_host(uint32_t passes_per_block) {
    FakeRenderHost h(kHostWireVersion, passes_per_block, 1);
    CHECK(h.receive(msg_hello()) == FakeRenderHost::Exit::Running);
    CHECK(h.receive(msg_render()) == FakeRenderHost::Exit::Running);
    CHECK(h.receive(msg_load()) == FakeRenderHost::Exit::Running);
    CHECK(h.render() && h.loaded());
    return h;
}

// The render loop's wait: pump until completed_block == block or the budget
// (the 10 s wall timeout, here counted in passes) runs out.
bool wait_block(FakeRenderHost& host, Channel& c, uint32_t budget) {
    for (uint32_t i = 0; i < budget; ++i) {
        if (channel_idle(*c.h, c.e)) return true;
        host.pass();
    }
    return channel_idle(*c.h, c.e);
}

void render_mode_never_misses_a_slow_block() {
    Channel c;
    FakeRenderHost host = render_host(3);
    host.attach(c.region.base, c.layout);
    uint32_t kept = 0;
    for (uint32_t n = 1; n <= 50; ++n) {
        c.write_input(float(n));
        CHECK(submit_block(*c.h, c.e, kFrames));
        CHECK(wait_block(host, c, 100));
        if (c.output() == float(n) * 0.5f) ++kept;
    }
    CHECK(kept == 50);
    CHECK(static_cast<HostState>(c.h->state.load()) == HostState::Ready);
}

void live_mode_misses_the_same_block() {
    Channel c;
    FakeRenderHost host(kHostWireVersion, 3, 1);
    CHECK(host.receive(msg_hello()) == FakeRenderHost::Exit::Running);
    CHECK(host.receive(msg_load()) == FakeRenderHost::Exit::Running);
    CHECK(!host.render());
    host.attach(c.region.base, c.layout);
    // One pass per callback, no wait: the slow block is past its deadline.
    uint32_t misses = 0;
    for (uint32_t n = 1; n <= 5; ++n) {
        if (channel_idle(*c.h, c.e)) {
            c.write_input(float(n));
            submit_block(*c.h, c.e, kFrames);
        } else {
            ++misses;
        }
        host.pass();
    }
    CHECK(misses > 0);
    CHECK(static_cast<HostState>(c.h->state.load()) == HostState::Faulted);
}

void render_mode_hang_aborts_naming_the_instance() {
    Channel c;
    FakeRenderHost host = render_host(0);
    host.attach(c.region.base, c.layout);
    c.write_input(1.0f);
    CHECK(submit_block(*c.h, c.e, kFrames));
    CHECK(!wait_block(host, c, 1000));
    // The abort names the plug-in from current_instance, and the host has
    // not faulted itself: in render mode only the engine gives up.
    CHECK(c.h->current_instance.load() == 0);
    CHECK(static_cast<HostState>(c.h->state.load()) == HostState::Ready);
}

}  // namespace

int main() {
    codec_is_pinned();
    ordering_is_enforced();
    old_wire_host_refuses_cleanly();
    render_mode_never_misses_a_slow_block();
    live_mode_misses_the_same_block();
    render_mode_hang_aborts_naming_the_instance();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("render_mode: all passed\n");
    return 0;
}
