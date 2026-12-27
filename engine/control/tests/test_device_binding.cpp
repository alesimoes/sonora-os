// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tracks bound to interfaces (ADR-0289 §4, plan drivers.multi_interface S4),
// on the control thread: interfaces numbered by unit key whatever the probe
// order, I/O numbered globally with Interface 1's channels first, a session
// reopened with an interface missing opens with those tracks on input none
// and a notice, binds them again when the unit returns, and refuses to arm
// them meanwhile; a version 32 file opens and binds unchanged.
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "sonora/device_binding.h"
#include "sonora/model/history.h"
#include "sonora/model/operations.h"
#include "sonora/model/session_file.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using namespace sonora::model;
using sonora::InterfaceMap;
using sonora::kUnboundInput;

const char* const kA = "SER-A\x01" "1-1:1.0";
const char* const kB = "SER-B\x01" "1-2:1.0";
const char* const kC = "SER-C\x01" "1-3:1.0";

sonora::backend::DeviceInfo unit(const char* key, uint32_t ins, uint32_t outs) {
    sonora::backend::DeviceInfo d;
    d.id.unit_key = key;
    d.in_channels = ins;
    d.out_channels = outs;
    d.sample_rate = 48000;
    return d;
}

// Vox on the master's input 2, Gtr on interface B's input 4, Keys on C's 1.
struct Doc {
    History h{new_session(SessionSettings{})};
};

bool add(Doc& d, Id track, const std::string& name, uint16_t input, const std::string& unit_key) {
    AddTrack op;
    op.track = track;
    op.playlist = track + 1;
    op.name = name;
    op.playlist_name = name + ".01";
    op.mix.input.push_back(input);
    op.mix.input_unit = unit_key;
    std::string error;
    if (d.h.apply(op, error)) return true;
    std::fprintf(stderr, "  apply: %s\n", error.c_str());
    return false;
}

bool build(Doc& d) {
    return add(d, 100, "Vox", 1, "") && add(d, 102, "Gtr", 3, kB) && add(d, 104, "Keys", 0, kC);
}

int test_numbered_by_unit_key() {
    // Probe order C, A, B: the names follow the keys, never the probe.
    const InterfaceMap map({unit(kC, 2, 2), unit(kA, 8, 4), unit(kB, 18, 20)});
    CHECK(map.interfaces().size() == 3);
    CHECK(map.interfaces()[0].unit_key == kA && map.interfaces()[0].number == 1);
    CHECK(map.interfaces()[1].unit_key == kB && map.interfaces()[1].number == 2);
    CHECK(map.interfaces()[2].unit_key == kC && map.interfaces()[2].number == 3);
    CHECK(map.interfaces()[1].first_input == 8 && map.interfaces()[2].first_input == 26);
    CHECK(map.interfaces()[1].first_output == 4 && map.interfaces()[2].first_output == 24);
    CHECK(map.total_inputs() == 28 && map.total_outputs() == 26);
    // Interface 1 is the master by default; empty input_unit means it.
    CHECK(map.master() == 0);
    CHECK(map.global_input("", 1) == 1);
    CHECK(map.global_input(kB, 3) == 11);
    CHECK(map.global_input(kC, 1) == 27);
    CHECK(map.global_input(kC, 2) == kUnboundInput);
    CHECK(sonora::interface_name(2) == "Interface 2");
    CHECK(sonora::input_name(11) == "Input 12");
    CHECK(sonora::output_name(0) == "Output 1");
    // Another master: an empty input_unit follows it.
    const InterfaceMap other({unit(kC, 2, 2), unit(kA, 8, 4), unit(kB, 18, 20)}, kB);
    CHECK(other.master() == 1 && other.global_input("", 0) == 8);
    // No device set: a track's channel is the session input, as before.
    CHECK(InterfaceMap().global_input(kB, 5) == 5);
    return 0;
}

int test_missing_on_reopen_then_rebinds() {
    Doc d;
    CHECK(build(d));
    const Snapshot& s = d.h.current();
    const InterfaceMap without_b({unit(kA, 8, 4), unit(kC, 2, 2)});
    const sonora::BindingReport r = sonora::bind_tracks(s, without_b);
    CHECK(r.unbound.size() == 1 && r.unbound[0].track == 102 && r.unbound[0].unit_key == kB);
    CHECK(r.missing_units.size() == 1 && r.missing_units[0] == kB);
    const std::string notice = sonora::missing_interface_notice(r);
    CHECK(notice.find("1 interface this session records from is not connected") != std::string::npos);
    CHECK(notice.find("\"Gtr\"") != std::string::npos);
    CHECK(notice.find("SER-B") == std::string::npos);
    CHECK(sonora::unbound_arm_refusal(s, without_b, 1).find("cannot arm \"Gtr\"") == 0);
    CHECK(sonora::unbound_arm_refusal(s, without_b, 0).empty());
    // The track keeps its unit: the document is not touched.
    CHECK(s.mix.find(102)->input_unit == kB);

    const InterfaceMap with_b({unit(kA, 8, 4), unit(kB, 18, 20), unit(kC, 2, 2)});
    CHECK(sonora::bind_tracks(s, with_b).complete());
    CHECK(sonora::missing_interface_notice(sonora::bind_tracks(s, with_b)).empty());
    CHECK(sonora::unbound_arm_refusal(s, with_b, 1).empty());
    return 0;
}

// Both sides of a pair are bound: one starting on its interface's last input
// is refused by the side that is not there.
int test_a_pair_binds_both_sides() {
    Doc d;
    AddTrack op;
    op.track = 100;
    op.playlist = 101;
    op.name = "Keys";
    op.playlist_name = "Keys.01";
    op.channels = 2;
    op.mix.input = {1, 2};
    op.mix.input_unit = kB;
    std::string error;
    CHECK(d.h.apply(op, error));
    const InterfaceMap two({unit(kA, 8, 4), unit(kB, 2, 2)});
    CHECK(sonora::bind_tracks(d.h.current(), two).unbound.size() == 1);
    const std::string why = sonora::unbound_arm_refusal(d.h.current(), two, 0);
    CHECK(why.find("not input 3") != std::string::npos);
    const InterfaceMap four({unit(kA, 8, 4), unit(kB, 4, 2)});
    CHECK(sonora::bind_tracks(d.h.current(), four).complete());
    CHECK(sonora::unbound_arm_refusal(d.h.current(), four, 0).empty());
    return 0;
}

std::unique_ptr<sonora::Session> make_session() {
    sonora::SessionConfig cfg;
    cfg.dir = "test_device_binding_session";
    cfg.track_count = 3;
    cfg.ring_seconds = 0.1;
    cfg.playback.chunk_frames = 256;
    cfg.playback.window_seconds = 0.02;
    cfg.playback.pool_chunks = 64;
    cfg.playback.max_block_frames = 256;
    cfg.playback.max_segments = 16;
    return std::make_unique<sonora::Session>(cfg);
}

// The engine tracks' inputs follow the map the controller holds: a track on
// a missing unit reads no input, and the same track binds when it returns.
int test_controller_rebinds() {
    Doc d;
    CHECK(build(d));
    auto session = make_session();
    sonora::PlaybackController ctl(*session);
    const auto& t = session->tracks();
    ctl.apply_mix(d.h.current());
    CHECK(t[0]->input() == 1 && t[1]->input() == 3 && t[2]->input() == 0);

    ctl.set_interfaces(InterfaceMap({unit(kA, 8, 4), unit(kC, 2, 2)}));
    ctl.apply_mix(d.h.current());
    CHECK(t[0]->input() == 1 && t[1]->input() == kUnboundInput && t[2]->input() == 8);

    ctl.set_interfaces(InterfaceMap({unit(kC, 2, 2), unit(kB, 18, 20), unit(kA, 8, 4)}));
    ctl.apply_mix(d.h.current());
    CHECK(t[0]->input() == 1 && t[1]->input() == 11 && t[2]->input() == 26);
    return 0;
}

// A file this build wrote (the current format) opens with every unit as saved and
// binds the same way the document did.
int test_v32_file_binds_unchanged() {
    Doc d;
    CHECK(build(d));
    std::string file, error;
    CHECK(serialize(d.h.current(), WriteInfo{"test", 1}, file, error));
    std::int64_t version = 0;
    CHECK(file_format_version(file, version) && version == kFormatVersion);
    Loaded l;
    LoadError le;
    CHECK(deserialize(file, l, le));
    CHECK(l.repairs.empty());
    CHECK(l.snapshot.mix.find(100)->input_unit.empty());
    CHECK(l.snapshot.mix.find(102)->input_unit == kB);
    const InterfaceMap map({unit(kA, 8, 4), unit(kB, 18, 20), unit(kC, 2, 2)});
    CHECK(sonora::bind_tracks(l.snapshot, map).complete());
    CHECK(map.global_input(l.snapshot.mix.find(102)->input_unit, 3) == 11);
    return 0;
}

}  // namespace

int main() {
    std::filesystem::remove_all("test_device_binding_session");
    int failed = 0;
    failed += test_numbered_by_unit_key();
    failed += test_missing_on_reopen_then_rebinds();
    failed += test_a_pair_binds_both_sides();
    failed += test_controller_rebinds();
    failed += test_v32_file_binds_unchanged();
    std::filesystem::remove_all("test_device_binding_session");
    if (failed == 0) std::printf("device binding: all passed\n");
    return failed == 0 ? 0 : 1;
}
