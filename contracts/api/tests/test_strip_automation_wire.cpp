// SPDX-License-Identifier: GPL-3.0-or-later
//
// Aux return and Master automation modes on the control API (ADR-0027
// §10): protocol 126, SetMonitorBus and SetBusMix carrying the mode
// through the operation codec, and the fake engine storing a mode and
// refusing a trim mode, as the engine's document does.
#include <cstdio>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/api/messages.h"
#include "sonora/model/op_codec.h"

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

using sonora::model::AutomationMode;

void version() { CHECK(kProtocolVersion == 126); }

void codec_carries_the_mode() {
    sonora::model::BusMix m;
    m.bus = 7;
    m.automation = AutomationMode::Write;
    std::string bytes;
    std::string error;
    CHECK(sonora::model::encode_operation(sonora::model::SetBusMix{m}, bytes, error));
    sonora::model::Operation back;
    CHECK(sonora::model::decode_operation(bytes, back, error));
    const auto* got = back.get_if<sonora::model::SetBusMix>();
    CHECK(got != nullptr && got->mix == m);
    // A protocol 124 peer's bytes, with no key, read as Read.
    m.automation = AutomationMode::Read;
    CHECK(sonora::model::encode_operation(sonora::model::SetBusMix{m}, bytes, error));
    CHECK(bytes.find("\"automation\"") == std::string::npos);
    CHECK(sonora::model::decode_operation(bytes, back, error));
    got = back.get_if<sonora::model::SetBusMix>();
    CHECK(got != nullptr && got->mix.automation == AutomationMode::Read);
}

struct Rig {
    FakeEngine engine;
    Inbox in;

    explicit Rig(FakeEngine::Config cfg) : engine(std::move(cfg)) {
        std::string error;
        CHECK(engine.connect(error));
    }

    DispatchResult apply(const sonora::model::MonitorBus& b) {
        ModelRequest r;
        r.action = ModelAction::Apply;
        std::string error;
        if (!sonora::model::encode_operation(sonora::model::SetMonitorBus{b}, r.op, error)) {
            return DispatchResult::Failed;
        }
        const uint64_t seq = engine.submit(r);
        engine.poll(in);
        for (const CommandReply& c : in.replies) {
            if (c.seq == seq) return c.result;
        }
        return DispatchResult::UnknownCommand;
    }
};

void fake_engine_stores_and_refuses() {
    FakeEngine::Config cfg;
    cfg.tracks = 1;
    Rig rig(cfg);
    sonora::model::MonitorBus b = rig.engine.document().mix.bus;
    CHECK(b.automation == AutomationMode::Read);
    b.automation = AutomationMode::Latch;
    CHECK(rig.apply(b) == DispatchResult::Ok);
    CHECK(rig.engine.document().mix.bus.automation == AutomationMode::Latch);
    b.automation = AutomationMode::Trim;
    CHECK(rig.apply(b) != DispatchResult::Ok);
    CHECK(rig.engine.document().mix.bus.automation == AutomationMode::Latch);
}

}  // namespace

int main() {
    version();
    codec_carries_the_mode();
    fake_engine_stores_and_refuses();
    if (failures != 0) {
        std::fprintf(stderr, "api_strip_automation_wire: %d failed\n", failures);
        return 1;
    }
    std::printf("api_strip_automation_wire: passed\n");
    return 0;
}
