// SPDX-License-Identifier: GPL-3.0-or-later
//
// LV2 scenarios lazy and options (bundle_driver.cpp).
#include "driver_lv2.h"
#include "proof_file.h"

namespace bundle_driver {

int lv2_lazy(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs) {
    void* lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (lib == nullptr) {
        std::fprintf(stderr, "dlopen %s: %s\n", path, dlerror());
        return 1;
    }
    using Get = const LV2_Descriptor* (*)(uint32_t);
    const auto get = reinterpret_cast<Get>(dlsym(lib, "lv2_descriptor"));
    CHECK(get != nullptr);
    const LV2_Descriptor* desc = get(0);
    CHECK(desc != nullptr);

    UridMap urids;
    LV2_URID_Map map{&urids, UridMap::map};
    const int32_t max_block = 256;
    const LV2_URID atom_int = UridMap::map(&urids, LV2_ATOM__Int);
    const LV2_Options_Option options[] = {
        {LV2_OPTIONS_INSTANCE, 0, UridMap::map(&urids, LV2_BUF_SIZE__maxBlockLength), sizeof(int32_t),
         atom_int, &max_block},
        {LV2_OPTIONS_INSTANCE, 0, UridMap::map(&urids, LV2_BUF_SIZE__nominalBlockLength), sizeof(int32_t),
         atom_int, &max_block},
        {LV2_OPTIONS_INSTANCE, 0, 0, 0, 0, nullptr},
    };
    const LV2_Feature map_feature{LV2_URID__map, &map};
    const LV2_Feature options_feature{LV2_OPTIONS__options, const_cast<LV2_Options_Option*>(options)};
    // A bundle with plugin state requires the worker feature (DPF
    // instantiates nothing without it); nothing is ever scheduled here.
    const LV2_Worker_Schedule schedule{nullptr, [](LV2_Worker_Schedule_Handle, uint32_t, const void*) {
                                           return LV2_WORKER_SUCCESS;
                                       }};
    const LV2_Feature worker_feature{LV2_WORKER__schedule, const_cast<LV2_Worker_Schedule*>(&schedule)};
    std::vector<const LV2_Feature*> features{&map_feature, &options_feature};
    if (g_state_ports) features.push_back(&worker_feature);
    features.push_back(nullptr);

    // What sonora-plugin-host does around instantiating a plugin (plugins/host
    // loader_linux.cpp): offer the insert's block, which the plugin pulls
    // through sonora_host_telemetry_take() (defined below, exported).
    sonora::plugin::TelemetryBlock tel{};
    g_telemetry_offer = &tel;
    LV2_Handle h = desc->instantiate(desc, 48000.0, bundle, features.data());
    g_telemetry_offer = nullptr;
    // The bundle exports nothing but lv2_descriptor (lv2lint): no side door.
    CHECK(dlsym(lib, "sonora_native_telemetry_bind") == nullptr);
    CHECK(h != nullptr);
    Block b(max_block, static_cast<int32_t>(inputs), static_cast<int32_t>(outputs));
    // DPF's LV2 port order: the audio inputs (the key input's last), the
    // audio outputs, then one port that is the transport input in a bundle
    // that follows the host tempo and the latency output otherwise: an
    // empty atom sequence serves as either. Control ports stay
    // unconnected, which DPF reads as "unchanged".
    alignas(8) std::uint8_t extra[64] = {};
    LV2_Atom_Sequence* seq = reinterpret_cast<LV2_Atom_Sequence*>(extra);
    seq->atom.size = sizeof(LV2_Atom_Sequence_Body);
    seq->atom.type = UridMap::map(&urids, LV2_ATOM__Sequence);
    uint32_t port = 0;
    for (float* in : b.ins) desc->connect_port(h, port++, in);
    for (float* out : b.outs) desc->connect_port(h, port++, out);
    desc->connect_port(h, port, extra);
    // A bundle with plugin state (--state 1) has an event output and then
    // the latency after the event input; DPF reads the input in every run().
    alignas(8) std::uint8_t events_out[1024] = {};
    float latency_out = 0.0f;
    if (g_state_ports) {
        desc->connect_port(h, port + 1, events_out);
        desc->connect_port(h, port + 2, &latency_out);
    }

    g_allocations.store(0);
    g_counting.store(true);
    for (int k = 0; k < kBlocks; ++k) desc->run(h, static_cast<uint32_t>(max_block));
    g_counting.store(false);
    const long allocations = g_allocations.load();
    desc->cleanup(h);
    dlclose(lib);
    if (allocations != 0) std::fprintf(stderr, "%ld allocations inside run()\n", allocations);
    CHECK(allocations == 0);
    CHECK(b.finite());
    sonora::plugin::TelemetrySnapshot snap;
    const bool read = tel.read(snap);
    if (g_telemetry) {
        // Frames reached the engine's side of the block, with at least one
        // meter published, and no value that was not finite.
        CHECK(read && snap.sequence > 0 && snap.meter_mask != 0);
        CHECK(tel.rejected.load() == 0);
    } else {
        CHECK(!read);
    }
    return 0;
}

// The host side of LV2 state with files (ADR-0029 §6): state:mapPath and
// freePath over a made-up session folder, and a worker queue that the test
// runs by hand, on "another thread" (the test's own).

// --scenario options (LV2): the host changes the block length and the rate
// through the options interface (options:set) while the instance is
// active, between two run() calls. The LV2 options interface puts set() in
// the "instantiation" threading class (lv2/options.h): never concurrent
// with run(). Ardour calls it from Session::set_block_size, which its
// engine guarantees is never inside process(); Carla from its engine's
// buffer-size and rate callbacks (JACK delivers those on its non-RT
// notification thread); our host never calls it. So DPF re-preparing
// there, at once (DistrhoPluginLV2.cpp lv2_set_options, setBufferSize(n,
// true)), is on a thread that may allocate, and deferring the change to the
// next activate() would be worse: DPF reaches activate() lazily from inside
// run() (--scenario lazy). This holds what that leaves to check:
// - options that repeat the current ones cost nothing (no allocation);
// - run() after a real change allocates nothing: the change was prepared
//   inside set();
// - the instance then sounds exactly like one instantiated with the new
//   options, even with a nominal length under the blocks the host runs
//   (nominal is only "typical", buf-size.ttl; the max still holds), the
//   loud burst before set() forgotten;
// - deactivate() and activate() with nothing changed forget it too.
int lv2_options(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs) {
    constexpr int32_t kMax = 256;
    constexpr int32_t kNominalAfter = 64;
    constexpr float kRateAfter = 44100.0f;
    constexpr int kAfter = 16;

    Lv2Instance moved(path, bundle, inputs, outputs, 48000.0, kMax, kMax);
    CHECK(moved.ok());
    drive(moved.b, kLoud);
    moved.run(kBurst, nullptr);

    g_allocations.store(0);
    g_counting.store(true);
    const uint32_t same = moved.set(kMax, 48000.0f);
    g_counting.store(false);
    CHECK(same == LV2_OPTIONS_SUCCESS);
    if (g_allocations.load() != 0)
        std::fprintf(stderr, "%ld allocations in a set() that changes nothing\n", g_allocations.load());
    CHECK(g_allocations.load() == 0);

    CHECK(moved.set(kNominalAfter, kRateAfter) == LV2_OPTIONS_SUCCESS);
    drive(moved.b, kQuiet);
    std::vector<float> after;
    after.reserve(static_cast<std::size_t>(kAfter) * outputs * kMax);
    g_allocations.store(0);
    g_counting.store(true);
    moved.run(kAfter, &after);
    g_counting.store(false);
    if (g_allocations.load() != 0)
        std::fprintf(stderr, "%ld allocations inside run() after set()\n", g_allocations.load());
    CHECK(g_allocations.load() == 0);

    Lv2Instance fresh(path, bundle, inputs, outputs, kRateAfter, kMax, kNominalAfter);
    CHECK(fresh.ok());
    std::vector<float> want;
    fresh.run(kAfter, &want);

    CHECK(same_render(after, want, "options:set"));
    // The port after the audio: the latency output in a bundle that does not
    // follow the host tempo, which must then match too.
    CHECK(std::memcmp(moved.extra, fresh.extra, sizeof(float)) == 0);

    // deactivate() and activate() with the options unchanged: DPF calls
    // neither callback, so Bridge::activate takes its no-prepare path and
    // its reset() is all that clears the burst. `kept`, the burst without
    // the re-activation, shows the burst leaves state to clear.
    Lv2Instance again(path, bundle, inputs, outputs, 48000.0, kMax, kMax);
    Lv2Instance kept(path, bundle, inputs, outputs, 48000.0, kMax, kMax);
    Lv2Instance fresh48(path, bundle, inputs, outputs, 48000.0, kMax, kMax);
    CHECK(again.ok() && kept.ok() && fresh48.ok());
    if (proof_file_wanted()) {
        // proof_file.h: the file, then silence until it is handed over.
        for (Lv2Instance* in : {&again, &kept, &fresh48}) {
            CHECK(lv2_load_proof_file(*in));
            drive(in->b, 0.0f);
            in->run(kProofWarmUp, nullptr);
        }
        fresh48.reactivate();
        drive(fresh48.b, kQuiet);  // the warm-up left its input at silence
    }
    drive(again.b, kLoud);
    drive(kept.b, kLoud);
    again.run(kBurst, nullptr);
    kept.run(kBurst, nullptr);
    g_allocations.store(0);
    g_counting.store(true);
    again.reactivate();
    g_counting.store(false);
    if (g_allocations.load() != 0)
        std::fprintf(stderr, "%ld allocations in an unchanged re-activation\n", g_allocations.load());
    CHECK(g_allocations.load() == 0);
    drive(again.b, kQuiet);
    drive(kept.b, kQuiet);
    std::vector<float> reactivated, carried, want48;
    again.run(kAfter, &reactivated);
    kept.run(kAfter, &carried);
    fresh48.run(kAfter, &want48);
    CHECK(same_render(reactivated, want48, "deactivate(), activate()"));
    CHECK(carries_state(carried, want48, "the burst, not reset"));
    return 0;
}

}  // namespace bundle_driver
