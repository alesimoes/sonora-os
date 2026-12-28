// SPDX-License-Identifier: GPL-3.0-or-later
//
// What every part of the bundle driver shares (bundle_driver.cpp says what
// the driver is for): the headers, the switches main() reads, CHECK and the
// scenarios main() chooses from.
#pragma once

#include <dlfcn.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "lv2/atom-forge.h"
#include "lv2/atom.h"
#include "lv2/buf-size.h"
#include "lv2/lv2.h"
#include "lv2/options.h"
#include "lv2/parameters.h"
#include "lv2/patch.h"
#include "lv2/state.h"
#include "lv2/urid.h"
#include "lv2/worker.h"
#include "travesty/audio_processor.h"
#include "travesty/component.h"
#include "travesty/edit_controller.h"
#include "travesty/factory.h"
#include "sonora/plugin/telemetry.h"

namespace bundle_driver {

// Armed while a scenario counts operator new (bundle_driver.cpp).
extern std::atomic<bool> g_counting;
extern std::atomic<long> g_allocations;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

constexpr int kBlocks = 64;
// The switches below are set once by main() and documented where they are
// defined (bundle_driver.cpp).
extern bool g_state_ports;
extern bool g_memoryless;
extern bool g_passthrough;
extern double g_burst_tone_hz;  // --burst-tone HZ, see drive() in driver_block.h
extern std::string g_slot_id;
extern bool g_slot_json;
extern bool g_slot_nam;
extern bool g_slot_plain;
extern std::vector<std::string> g_slot_files;
extern std::vector<std::pair<uint32_t, double>> g_state_params;
// --key-param INDEX=VALUE: what makes the processor act on its key, for one
// whose switch is not the "External key" parameter.
extern int g_key_param;
extern double g_key_value;
// --key-always 1: a processor with no such switch, that never keys from its
// own input. The nokey scenario then compares with a key that plays.
extern bool g_key_always;
// --reset-reference 1: in the setup scenario the fresh instance is reset too,
// after its values have settled, as with a proof file: for a processor that
// eases in from a reset (AS Root opens on its note over Glide).
extern bool g_reset_reference;
// --data 1: the bundle keeps what it learned (state_data.h).
extern bool g_data;
extern bool g_telemetry;
extern std::string g_proof_file;
extern std::string g_uri;
extern void* g_telemetry_offer;

int vst3_lazy(const char* path);
int vst3_oversize(const char* path);
int vst3_threads(const char* path);
int vst3_late(const char* path);
int vst3_nokey(const char* path);
int vst3_wide(const char* path);
int vst3_setup(const char* path);
int lv2_lazy(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs);
int lv2_options(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs);
int lv2_state(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs, const char* uri);
int lv2_state_files(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs, const char* uri);
int lv2_state_json(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs, const char* uri);
int lv2_state_nam(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs, const char* uri);

}  // namespace bundle_driver
