// SPDX-License-Identifier: GPL-3.0-or-later
//
// Direct hardware outputs on the wire (ADR-0265, protocol 95): Hello's
// output names, one per output and refused when they do not match the count;
// the AudioDevices report re-announcing them on a device change; the fake
// engine's names at 10, 12 and 20 outputs; and RouteToHardware applied
// through the fake as one ModelRequest.
#include <cstdio>
#include <string>

#include "sonora/api/audio_device.h"
#include "sonora/api/fake_engine.h"
#include "sonora/api/wire.h"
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

void hello_names() {
    CHECK(kProtocolVersion >= 95);
    Hello h;
    h.protocol_version = kProtocolVersion;
    h.state_layout_version = kStateLayoutVersion;
    h.output_count = 3;
    h.output_names = {"Main L", "", "Line \xC3\xA9 3"};
    std::string bytes, error;
    wire::encode(h, bytes);
    Hello back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.output_count == 3 && back.output_names == h.output_names);

    // A protocol 90 engine sends no names: refused by its version, by name.
    Hello old = h;
    old.protocol_version = 90;
    old.output_count = 0;
    old.output_names.clear();
    wire::encode(old, bytes);
    bytes.resize(bytes.size() - 4);   // its Hello ends at output_count
    CHECK(!wire::decode(bytes, back, error));
    CHECK(error.find("protocol version 90") != std::string::npos);

    h.output_names.pop_back();
    wire::encode(h, bytes);
    CHECK(!wire::decode(bytes, back, error));
    CHECK(error.find("names 2 outputs but counts 3") != std::string::npos);
}

void report_names() {
    AudioDeviceReport r;
    r.state = AudioDeviceState::Running;
    r.current = "rack";
    r.sample_rate = 48000;
    r.buffer_frames = 128;
    r.devices.push_back(AudioDeviceInfo{"rack", 18, 20, true});
    r.output_names = {"Line Out 1", "", "ADAT\t1"};
    AudioDeviceReport back;
    std::string why;
    CHECK(decode_audio_devices(encode_audio_devices(r), back, why));
    CHECK(back.output_names.size() == 3 && back.output_names[1].empty());
    CHECK(back.output_names[2] == "ADAT 1");
    // None: no names, the same text as protocol 78's.
    r.output_names.clear();
    CHECK(decode_audio_devices(encode_audio_devices(r), back, why) && back == r);
}

void fake_device_names() {
    const auto names = sonora::api::testing::fake_output_names(20);
    CHECK(names.size() == 20 && names[7] == "Line Out 8" && names[10] == "Phones L");
    CHECK(names[19] == "ADAT 8");
    for (const uint32_t outputs : {10u, 12u, 20u}) {
        FakeEngine::Config cfg;
        cfg.outputs = outputs;
        FakeEngine engine(cfg);
        std::string error;
        CHECK(engine.connect(error));
        CHECK(engine.hello().output_count == outputs);
        CHECK(engine.hello().output_names == sonora::api::testing::fake_output_names(outputs));
    }
    FakeEngine::Config cfg;
    cfg.outputs = 12;
    cfg.output_names = {"Desk L", "Desk R"};
    FakeEngine engine(cfg);
    std::string error;
    CHECK(engine.connect(error));
    CHECK(engine.hello().output_names.size() == 12 && engine.hello().output_names[1] == "Desk R");
    CHECK(engine.hello().output_names[11].empty());
}

void route_through_the_fake() {
    FakeEngine engine(FakeEngine::Config{});
    std::string error;
    CHECK(engine.connect(error));
    const sonora::model::Snapshot& doc = engine.document();
    CHECK(!doc.edit->tracks.empty());
    if (doc.edit->tracks.empty()) return;
    const sonora::model::Id track = doc.edit->tracks[0]->id;
    ModelRequest m;
    m.action = ModelAction::Apply;
    CHECK(sonora::model::encode_operation(sonora::model::RouteToHardware{track, 7, 1}, m.op,
                                          error));
    const uint64_t seq = engine.submit(m);
    Inbox in;
    engine.poll(in);
    bool ok = false;
    for (const CommandReply& c : in.replies) ok = ok || (c.seq == seq && c.result == DispatchResult::Ok);
    CHECK(ok);
    const sonora::model::Snapshot& after = engine.document();
    CHECK(after.edit->buses.size() == 1 && after.edit->buses[0].implicit);
    CHECK(after.edit->tracks[0]->output == after.edit->buses[0].id);
}

}  // namespace

int main() {
    hello_names();
    report_names();
    fake_device_names();
    route_through_the_fake();
    if (failures != 0) {
        std::fprintf(stderr, "api_direct_hw_wire: %d failed\n", failures);
        return 1;
    }
    std::printf("api_direct_hw_wire: passed\n");
    return 0;
}
