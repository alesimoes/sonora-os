// SPDX-License-Identifier: GPL-3.0-or-later
//
// The host's side of the response-publish hook (ADR-0272 amendment
// 2026-11-17): the export a native bundle calls is accepted only while an
// instantiation is open, the first registration wins, and the control pass
// calls each hook with its band until the bundle says it has no graph.
#include <cstdio>

#include "loader.h"
#include "response_hooks.h"

extern "C" void sonora_host_response_register(void* context, sonora::plugin::ResponsePublishFn publish);
extern "C" std::int32_t sonora_host_printing();

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

using namespace sonora;
using namespace sonora::plugin_host;

// A fake bundle: counts its calls, remembers the band, answers `answer`.
struct FakeBundle {
    int calls = 0;
    int32_t band = -2;
    int32_t answer = plugin::kResponsePublished;
};
int32_t fake_publish(void* context, int32_t band) {
    auto* b = static_cast<FakeBundle*>(context);
    ++b->calls;
    b->band = band;
    return b->answer;
}

void window() {
    FakeBundle outside;
    sonora_host_response_register(&outside, &fake_publish);  // no instantiation open
    {
        ResponseOffer offer;
        CHECK(offer.take().empty());
    }
    FakeBundle first, replica;
    ResponseHook got;
    {
        ResponseOffer offer;
        sonora_host_response_register(&first, &fake_publish);
        sonora_host_response_register(&replica, &fake_publish);  // a mono plugin's second instance
        sonora_host_response_register(&replica, nullptr);
        got = offer.take();
        CHECK(offer.take().empty());
    }
    CHECK(!got.empty() && got.context == &first);
    {
        ResponseOffer offer;  // a third-party plugin registers nothing
        CHECK(offer.take().empty());
    }
}

void control_pass() {
    FakeBundle eq, gone;
    gone.answer = plugin::kResponseNone;
    ResponseHooks hooks;
    hooks.push(ResponseHook{&fake_publish, &eq});
    hooks.push(ResponseHook{});  // a third-party plugin in slot 1
    hooks.push(ResponseHook{&fake_publish, &gone});
    CHECK(hooks.publish() == 1);
    CHECK(eq.calls == 1 && eq.band == -1 && gone.calls == 1);
    CHECK(!hooks.has(2) && hooks.has(0) && !hooks.has(1));
    hooks.set_band(0, 3);
    eq.answer = plugin::kResponseUnchanged;
    CHECK(hooks.publish() == 0);
    CHECK(eq.calls == 2 && eq.band == 3 && gone.calls == 1);
    hooks.set_band(0, -7);
    hooks.publish();
    CHECK(eq.band == -1);
}

// What a native bundle asks before each block (printing_hook.h).
void printing() {
    CHECK(sonora_host_printing() == 0);  // live until told otherwise
    set_printing(true);
    CHECK(sonora_host_printing() == 1);
    set_printing(false);
    CHECK(sonora_host_printing() == 0);
}

}  // namespace

int main() {
    window();
    control_pass();
    printing();
    if (failures == 0) std::printf("plugin_host_response_hooks: ok\n");
    return failures == 0 ? 0 : 1;
}
