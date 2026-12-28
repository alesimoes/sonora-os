// SPDX-License-Identifier: GPL-3.0-or-later
//
// Loads one of our bundle binaries the way a host does and drives it where
// the RT audit of PR #40 found DPF's wrappers exposed:
//
//   --scenario lazy      (VST3 and LV2) a host that processes an instance
//                        it never activated. DPF then activates it from
//                        inside process()/run(), on the audio thread;
//                        nothing may allocate there.
//   --scenario oversize  (VST3) a block longer than the max_block_size the
//                        host promised in setupProcessing(): refused with
//                        silence, never a write past DPF's dummy buffer
//                        (the ASan job sees one).
//   --scenario threads   (VST3) setParamNormalized() and
//                        getParamNormalized() from a second thread while
//                        process() runs, as Steinberg's validator and a UI
//                        thread do: no data race (the TSan job), and the
//                        last value set is what the plugin holds.
//   --scenario nokey     (VST3, a bundle with a key input) the external
//                        key switched on and the key bus left inactive, or
//                        not handed over at all: no key, so the processor
//                        keys from its own input and sounds as with the
//                        external key off. An active key bus carrying
//                        silence is a silent key, and sounds different.
//   --scenario wide      (VST3) a host that hands over one channel more
//                        than the bundle declares, on the key bus if it has
//                        one, else on the main bus: DPF's channel check
//                        fires inside process() and must print nothing
//                        (SONORA_DPF_QUIET, third_party/dpf/SONORA.md
//                        patch 6), since that is the audio thread.
//   --scenario late      (VST3) when a parameter change at a nonzero
//                        sample offset is heard: with DPF, at the start of
//                        the next block (ADR-0011 Amendment 2). Held as a
//                        test so that a DPF update that changes it, for
//                        better or worse, is seen and the ADR follows.
//   --scenario options   (LV2) options:set with a new block length and
//                        rate between two run() calls: prepared inside
//                        set(), nothing allocated in run(), and the sound of
//                        an instance instantiated with those options. Then
//                        deactivate() and activate() with nothing changed:
//                        no signal state carried over.
//   --scenario state     (LV2, a bundle with a file slot; --state 1 --uri U)
//                        the file the plugin state names: restore() with a
//                        mapped path loads it off the audio thread, save()
//                        writes the abstract path back, patch:Set goes
//                        through the Worker and loads nothing in run(), a
//                        missing file keeps the response, and nothing
//                        allocates in run() after a load. With --slot-kind
//                        json (--slot-id ID) the file is a JSON shape and the
//                        proof is in the audio: a loaded shape changes the
//                        sound, a bad file (not JSON) keeps the previous one.
//                        With --slot-kind nam (--slot-file A --slot-file B)
//                        the file is a network named by its sha256, proven
//                        the same way; --slot-kind files likewise, with two
//                        files under their own names.
//   --scenario setup     (VST3) setupProcessing() with a new rate and block
//                        size between two process() calls, on an active
//                        component and on one the host deactivated first,
//                        and again with the same values: the sound of a
//                        fresh instance, nothing allocated in process().
//
// The options and setup scenarios drive a loud burst before the change and
// compare what follows with a fresh instance, and show that the burst leaves
// state at the bundle's defaults (an instance that is not reset sounds
// different), so a missing reset() fails them.
//
// Every scenario reads the bundle's layout (stereo or mono, with or without
// a key input) from the bundle itself: VST3 from its main bus, LV2 from
// --inputs and --outputs, the audio port counts CMake built it with.
//
// Linux only (dlopen); the bundles are built on Linux only. The VST3 ABI
// comes from DPF's own travesty headers and LV2 from the vendored LV2
// headers, so this needs nothing the sanitizer jobs do not have.
#include "driver_block.h"

// Counts every operator new while armed. The executable exports it
// (ENABLE_EXPORTS), so the bundle, loaded later, binds to this one. It sees
// operator new only: a direct malloc, calloc or realloc in the bundle goes
// past it. "Allocates nothing" here is a claim about operator new; the RTSan
// job, which runs these tests, is the guard for the rest.
namespace bundle_driver {
std::atomic<bool> g_counting{false};
std::atomic<long> g_allocations{0};
}  // namespace bundle_driver

void* operator new(std::size_t n) {
    if (bundle_driver::g_counting.load(std::memory_order_relaxed))
        bundle_driver::g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace bundle_driver {

// --state 1: the bundle has plugin state (a file slot), which adds an event
// output port beside the event input (DISTRHO_LV2_USE_EVENTS_OUT).
bool g_state_ports = false;
bool g_memoryless = false;  // --memoryless 1, see carries_state()
// --passthrough 1: this layout copies its input whatever the parameters say
// (AS Bass Mono's mono bundle: no side signal, nothing to fold), so the
// "late" scenario finds no audible parameter and that is its result.
bool g_passthrough = false;
// --burst-tone HZ: the burst and the signal after it are a continuous sine
// of that frequency (phase carried from block to block, 48 kHz) instead of
// the default sin(0.01 i) restarted in every block. Opt-in per plugin: AS
// Sub's tracker never locks to a tone cut up every 256 frames, so its
// bursts left no state for the reset proofs to see. 0 = the default burst,
// bit for bit (the "burst" scenario holds that).
double g_burst_tone_hz = 0.0;
// --slot-id ID --slot-kind json: the file slot is a JSON shape (the Tonal
// Trim target) rather than the cabinet's WAV; --scenario state then proves
// it through the audio (lv2_state_json) instead of an impulse response.
std::string g_slot_id = "ir";
bool g_slot_json = false;
// --slot-kind nam --slot-file PATH (twice): the file slot is a Tone Match
// model, a .nam named by its sha256; the two files are the build's.
bool g_slot_nam = false;
// --slot-kind files --slot-file PATH (twice): two files that sound different,
// by their own names (AS Mastering's profile).
bool g_slot_plain = false;
std::vector<std::string> g_slot_files;
// --state-param INDEX=VALUE (repeatable): a plain value for the processor's
// parameter INDEX (its Descriptor index, bypass = 0), applied to every
// instance the driver makes, so a processor whose defaults leave no signal
// memory (a flat EQ, a compressor below its threshold) still gives the
// "the burst left state that reset() cleared" check something to see.
std::vector<std::pair<uint32_t, double>> g_state_params;
// --proof-file PATH: a file loaded into the slot (--slot-id) of every instance
// of the reset proofs, for a processor that keeps no signal memory until its
// file is loaded (the amp with no capture is a gain; with a network it has
// the network's receptive field). See proof_file.h.
std::string g_proof_file;
// --uri: the plugin's URI, the prefix of an LV2 state key.
std::string g_uri;
// --telemetry 1: the processor publishes through native::Telemetry, so the
// host's hand-over (sonora_host_telemetry_take) must land in its block.
int g_key_param = -1;
double g_key_value = 1.0;
bool g_key_always = false;
bool g_reset_reference = false;
bool g_data = false;
bool g_telemetry = false;
void* g_telemetry_offer = nullptr;  // what the host side offers the next instance


}  // namespace bundle_driver

using namespace bundle_driver;

// The host's half of the telemetry hand-over (plugins/host loader_linux.cpp). The
// driver is linked with ENABLE_EXPORTS so the bundle's dlsym(RTLD_DEFAULT) finds it.
extern "C" __attribute__((visibility("default"))) void* sonora_host_telemetry_take() {
    void* block = g_telemetry_offer;
    g_telemetry_offer = nullptr;
    return block;
}

int main(int argc, char** argv) {
    const char* vst3 = nullptr;
    const char* lv2 = nullptr;
    const char* bundle = nullptr;
    const char* uri = nullptr;
    std::string scenario;
    uint32_t inputs = 2, outputs = 2;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (std::strcmp(argv[i], "--state") == 0) g_state_ports = std::atoi(argv[i + 1]) != 0;
        else if (std::strcmp(argv[i], "--memoryless") == 0) g_memoryless = std::atoi(argv[i + 1]) != 0;
        else if (std::strcmp(argv[i], "--passthrough") == 0) g_passthrough = std::atoi(argv[i + 1]) != 0;
        else if (std::strcmp(argv[i], "--burst-tone") == 0) g_burst_tone_hz = std::atof(argv[i + 1]);
        else if (std::strcmp(argv[i], "--state-param") == 0) {
            char* eq = nullptr;
            const unsigned long index = std::strtoul(argv[i + 1], &eq, 10);
            if (eq == nullptr || *eq != '=') {
                std::fprintf(stderr, "--state-param wants INDEX=VALUE, got %s\n", argv[i + 1]);
                return 2;
            }
            g_state_params.emplace_back(static_cast<uint32_t>(index), std::strtod(eq + 1, nullptr));
        }
        else if (std::strcmp(argv[i], "--reset-reference") == 0) g_reset_reference = std::atoi(argv[i + 1]) != 0;
        else if (std::strcmp(argv[i], "--key-always") == 0) g_key_always = std::atoi(argv[i + 1]) != 0;
        else if (std::strcmp(argv[i], "--key-param") == 0) {
            if (std::sscanf(argv[i + 1], "%d=%lf", &g_key_param, &g_key_value) != 2) {
                std::fprintf(stderr, "--key-param wants INDEX=VALUE, got %s\n", argv[i + 1]);
                return 2;
            }
        }
        else if (std::strcmp(argv[i], "--slot-id") == 0) g_slot_id = argv[i + 1];
        else if (std::strcmp(argv[i], "--slot-kind") == 0) {
            g_slot_json = std::strcmp(argv[i + 1], "json") == 0;
            g_slot_nam = std::strcmp(argv[i + 1], "nam") == 0;
            g_slot_plain = std::strcmp(argv[i + 1], "files") == 0;
        }
        else if (std::strcmp(argv[i], "--slot-file") == 0) g_slot_files.emplace_back(argv[i + 1]);
        else if (std::strcmp(argv[i], "--data") == 0) g_data = std::atoi(argv[i + 1]) != 0;
        else if (std::strcmp(argv[i], "--telemetry") == 0) g_telemetry = std::atoi(argv[i + 1]) != 0;
        else if (std::strcmp(argv[i], "--proof-file") == 0) g_proof_file = argv[i + 1];
        else if (std::strcmp(argv[i], "--uri") == 0) g_uri = uri = argv[i + 1];
        else if (std::strcmp(argv[i], "--vst3") == 0) vst3 = argv[i + 1];
        else if (std::strcmp(argv[i], "--lv2") == 0) lv2 = argv[i + 1];
        else if (std::strcmp(argv[i], "--bundle") == 0) bundle = argv[i + 1];
        else if (std::strcmp(argv[i], "--scenario") == 0) scenario = argv[i + 1];
        else if (std::strcmp(argv[i], "--inputs") == 0) inputs = static_cast<uint32_t>(std::atoi(argv[i + 1]));
        else if (std::strcmp(argv[i], "--outputs") == 0) outputs = static_cast<uint32_t>(std::atoi(argv[i + 1]));
    }
    int r = 2;
    if (scenario == "burst") r = bundle_driver::burst_selftest();
    else if (vst3 != nullptr && scenario == "lazy") r = vst3_lazy(vst3);
    else if (vst3 != nullptr && scenario == "oversize") r = vst3_oversize(vst3);
    else if (vst3 != nullptr && scenario == "threads") r = vst3_threads(vst3);
    else if (vst3 != nullptr && scenario == "late") r = vst3_late(vst3);
    else if (vst3 != nullptr && scenario == "nokey") r = vst3_nokey(vst3);
    else if (vst3 != nullptr && scenario == "wide") r = vst3_wide(vst3);
    else if (vst3 != nullptr && scenario == "setup") r = vst3_setup(vst3);
    else if (lv2 != nullptr && bundle != nullptr && scenario == "lazy") r = lv2_lazy(lv2, bundle, inputs, outputs);
    else if (lv2 != nullptr && bundle != nullptr && scenario == "options")
        r = lv2_options(lv2, bundle, inputs, outputs);
    else if (lv2 != nullptr && bundle != nullptr && scenario == "state")
        r = lv2_state(lv2, bundle, inputs, outputs, uri);
    else
        std::fprintf(stderr, "usage: %s (--vst3 BINARY --scenario lazy|oversize|threads|late|nokey|wide|setup | --scenario burst (no bundle) |"
                             " --lv2 BINARY --bundle DIR [--inputs N --outputs N] --scenario lazy|options|state [--state 1 --uri URI --slot-id ID --slot-kind wav|json|nam|files --slot-file PATH])\n",
                     argv[0]);
    if (r == 0) std::printf("bundle_driver %s: pass\n", scenario.c_str());
    return r;
}