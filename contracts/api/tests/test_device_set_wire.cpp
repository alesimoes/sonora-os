// SPDX-License-Identifier: GPL-3.0-or-later
//
// Two or more audio interfaces on the wire (ADR-0289, protocol 101): the
// three commands, the DeviceSet event round-tripping through the codec with
// a unit key's own control byte intact, what this version cannot show
// refused by the decoder, and state layout 11's interface slots.
#include <cstdio>
#include <string>

#include "sonora/api/device_set.h"
#include "sonora/api/state_block.h"
#include "sonora/api/wire.h"
#include "sonora/command.h"

using namespace sonora::api;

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
    return text.find(what) != std::string::npos;
}

// Two units of one model: the keys differ only by their bus path.
DeviceSetReport two_units() {
    DeviceSetReport r;
    r.interfaces = {{std::string("SER1\x01" "1-3:1.0"), 1, 18, 20, true, 112, 98, true},
                    {std::string("SER1\x01" "1-4:1.0"), 2, 18, 20, false, 121, 97, false}};
    return r;
}

bool through_wire(const DeviceSetReport& r, DeviceSetReport& back, std::string& why) {
    std::string bytes;
    wire::encode(to_event(r), bytes);
    EngineEvent e;
    if (!wire::decode(bytes, e, why)) return false;
    if (e.kind != EventKind::DeviceSet) return false;
    return decode_device_set(e.text, back, why);
}

void commands() {
    CHECK(kProtocolVersion == 120);
    CHECK(static_cast<uint32_t>(EventKind::DeviceSet) == 15);
    const sonora::CommandSpec* list = sonora::find_command(kCommandListDevices);
    CHECK(list != nullptr && !list->takes_argument && sonora::is_engine_command(list->id));
    for (const char* id : {kCommandSetMasterDevice, kCommandMeasureDeviceLatency}) {
        const sonora::CommandSpec* c = sonora::find_command(id);
        CHECK(c != nullptr && c->takes_argument && sonora::is_engine_command(c->id));
    }
    std::string bytes, error;
    const std::string key = std::string("SER1\x01" "1-4:1.0");
    wire::encode(set_master_device_request(key), bytes);
    CommandRequest back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.command == kCommandSetMasterDevice && back.argument == key && back.target < 0);
    CHECK(measure_device_latency_request(key).command == kCommandMeasureDeviceLatency);
    CHECK(list_devices_request().argument.empty());
}

void report_round_trip() {
    DeviceSetReport back;
    std::string why;
    CHECK(through_wire(two_units(), back, why));
    CHECK(back == two_units());
    CHECK(back.interfaces[0].unit_key != back.interfaces[1].unit_key);

    DeviceSetReport none;
    none.refused = "a take is recording";
    CHECK(through_wire(none, back, why));
    CHECK(back == none);
}

void fields_cannot_split() {
    DeviceSetReport r = two_units();
    r.refused = "line one\nline\ttwo";
    DeviceSetReport back;
    std::string why;
    CHECK(through_wire(r, back, why));
    CHECK(back.refused == "line one line two" && back.interfaces.size() == 2);
}

void refused_by_the_decoder() {
    const auto refused = [](const std::string& text, uint32_t flags, const char* what) {
        EngineEvent e;
        e.kind = EventKind::DeviceSet;
        e.flags = flags;
        e.text = text;
        std::string bytes, why;
        wire::encode(e, bytes);
        EngineEvent back;
        const bool no = !wire::decode(bytes, back, why);
        if (!no || !mentions(why, what)) std::fprintf(stderr, "  said: %s\n", why.c_str());
        return no && mentions(why, what);
    };
    CHECK(refused("", 1, "flags"));
    CHECK(refused("a\tb", 0, "first line"));
    CHECK(refused("\nK\t1\t18\t20\t1\t0\t0", 0, "line 1"));
    CHECK(refused("\nK\t1\t18\t20\tyes\t0\t0\t0", 0, "line 1"));
    CHECK(refused("\n\t1\t18\t20\t1\t0\t0\t0", 0, "line 1"));
    CHECK(refused("\nK\t2\t18\t20\t1\t0\t0\t0", 0, "Interface 2, not 1"));
    CHECK(refused("\nK\t1\t18\t20\t1\t0\t0\t0\nL\t2\t2\t2\t1\t0\t0\t0", 0, "2 clock masters"));
    std::string many;
    for (uint32_t i = 1; i <= kMaxInterfaces + 1; ++i) {
        many += "\nK" + std::to_string(i) + "\t" + std::to_string(i) + "\t2\t2\t0\t0\t0\t0";
    }
    CHECK(refused(many, 0, "cap"));
}

void encode_cuts_at_the_cap() {
    DeviceSetReport r;
    for (uint32_t i = 1; i <= kMaxInterfaces + 3; ++i) {
        r.interfaces.push_back({"K" + std::to_string(i), i, 2, 2, i == 1, 0, 0, false});
    }
    DeviceSetReport back;
    std::string why;
    CHECK(decode_device_set(encode_device_set(r), back, why));
    CHECK(back.interfaces.size() == kMaxInterfaces);
}

void state_block_interfaces() {
    CHECK(kStateLayoutVersion >= 11);
    constexpr uint32_t kTracks = 4, kBuses = 2;
    CHECK(state_block_bytes(kTracks, kBuses) ==
          state_block_bytes(kTracks, kBuses - 1) + sizeof(BusState));
    StateBlockMemory memory(kTracks, kBuses);
    StateWriter w;
    CHECK(w.init(memory.data(), memory.bytes(), kTracks, 2, 10000000, kBuses));
    const InterfaceState* slots = state_interfaces(memory.data(), kTracks, kBuses);
    const auto* end = reinterpret_cast<const unsigned char*>(slots + kMaxInterfaces);
    // Layout 14 (ADR-0354): the monitor tap and the scope ring follow the interfaces.
    CHECK(end + sizeof(MonitorTapState) + sizeof(ScopeRing) ==
          static_cast<const unsigned char*>(memory.data()) + memory.bytes());
    for (uint32_t i = 0; i < kMaxInterfaces; ++i) CHECK(load_interface(slots[i]).display_index == 0);

    InterfaceFields f[2];
    f[0].display_index = 1;
    f[0].lock = InterfaceLock::Locked;
    f[0].master = true;
    f[0].in_latency = 112;
    f[1].display_index = 2;
    f[1].lock = InterfaceLock::Locking;
    f[1].ratio_ppb = -80000;
    f[1].ring_fill = 256;
    f[1].xruns = 3;
    f[1].domain_latency = 288;
    f[1].latency_measured = true;
    w.publish_interfaces(f, 2);
    const InterfaceFields a = load_interface(slots[0]);
    const InterfaceFields b = load_interface(slots[1]);
    CHECK(a.display_index == 1 && a.master && a.lock == InterfaceLock::Locked && a.in_latency == 112);
    CHECK(b.ratio_ppb == -80000 && b.ring_fill == 256 && b.xruns == 3 && b.domain_latency == 288);
    CHECK(b.lock == InterfaceLock::Locking && b.latency_measured && !b.master);
    // A follower unplugged leaves one interface; its slot is cleared.
    w.publish_interfaces(f, 1);
    CHECK(load_interface(slots[1]).display_index == 0);
    CHECK(load_interface(slots[0]).display_index == 1);
}

}  // namespace

int main() {
    commands();
    report_round_trip();
    fields_cannot_split();
    refused_by_the_decoder();
    encode_cuts_at_the_cap();
    state_block_interfaces();
    if (failures == 0) std::printf("device_set_wire: all passed\n");
    return failures == 0 ? 0 : 1;
}
