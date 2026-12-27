// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The OS seam for loading plugin binaries (ADR-0008: platform code at the
// edges, behind a neutral header). Only src/linux/ implements it today.

#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "sonora/plugin/response_hook.h"
#include "sonora/rt.h"

namespace sonora::plugin_host {

// A shared library opened with local symbol binding, so two plugins that
// carry the same symbol names do not resolve into each other.
void* open_library(const std::string& path, std::string& error);
void* library_symbol(void* library, const char* name);
void close_library(void* library);
// Offers the insert's telemetry block (ADR-0057, amendment 2026-11-07) to the
// Sonora native plugin the host instantiates while this object lives. The
// plugin pulls it with sonora_host_telemetry_take(), which this executable
// exports (a bundle exports nothing but its format's entry points, and
// lv2lint holds it to that). The first take clears the offer, so a second
// instance in the same window, or a third-party plugin, gets nothing.
// Main thread only, one at a time.
class TelemetryOffer {
public:
    explicit TelemetryOffer(void* block);
    ~TelemetryOffer();
    TelemetryOffer(const TelemetryOffer&) = delete;
    TelemetryOffer& operator=(const TelemetryOffer&) = delete;
};

// The response-publish hook a Sonora native instance registers while it is
// created (contracts/plugin response_hook.h, ADR-0272 amendment
// 2026-11-17). Empty: none (a third-party plugin, a native with no graph).
struct ResponseHook {
    plugin::ResponsePublishFn publish = nullptr;
    void* context = nullptr;
    bool empty() const noexcept { return publish == nullptr; }
};
// Opens the window in which sonora_host_response_register() is accepted:
// the first registration while this object lives is kept, later ones (the
// other replicas of a mono plugin) are refused. Main thread only, one at a
// time, around one instantiation.
class ResponseOffer {
public:
    ResponseOffer();
    ~ResponseOffer();
    ResponseOffer(const ResponseOffer&) = delete;
    ResponseOffer& operator=(const ResponseOffer&) = delete;
    // What was registered so far; clears it.
    ResponseHook take();
};

// A Sonora native plugin's own reason for refusing a file (ADR-0345): its
// FileSlots::load error, which the LV2 state interface cannot carry (DPF's
// restore answers success whatever setState did). The plugin hands it to
// sonora_host_file_refused(), which this executable exports, while this
// object lives; any other host does not export it and the reason stays on
// the plugin's stderr. Main thread only, one at a time, around one restore.
class FileRefusalWindow {
public:
    FileRefusalWindow();
    ~FileRefusalWindow();
    FileRefusalWindow(const FileRefusalWindow&) = delete;
    FileRefusalWindow& operator=(const FileRefusalWindow&) = delete;
    // The first reason given so far, empty when none; clears it.
    std::string take();
};

// Whether the block about to run is written to a file: this is the offline
// bounce's own host, or a real-time bounce records the live ones. A Sonora
// native plugin reads it with sonora_host_printing(), which this executable
// exports (contracts/plugin printing_hook.h). The processing thread, before
// each block.
void set_printing(bool on) noexcept SONORA_RT;

// The directory part of the platform's per-user and system VST3 locations
// (Linux: ~/.vst3, /usr/lib/vst3, /usr/local/lib/vst3), in search order.
std::vector<std::string> vst3_default_roots();
// The bundle subdirectory holding this build's binary ("x86_64-linux").
const char* vst3_architecture();

// Run `body` in a child process and return what it wrote to `out`. A scan
// runs plugin code (a VST3 module's static constructors, its factory), so it
// runs where a crash or a hang costs one entry of the list, not the list.
// The child's stdout goes to stderr: whatever a plugin prints there cannot
// end up inside the list. `body` flushes `out` after each record (a line, or
// a block of lines); `output` keeps only whole lines, so a child killed in
// the middle of one leaves no fragment for the caller to append to. The
// timeout covers the wait for the child's exit as well as its output.
struct IsolatedResult {
    std::string output;
    bool exited = false;   // false: killed by a signal or by the timeout
    int exit_code = 0;
    int signal = 0;        // the signal that ended it, when !exited
    bool timed_out = false;
};
IsolatedResult run_isolated(const std::function<int(std::FILE* out)>& body, uint64_t timeout_ns);

}  // namespace sonora::plugin_host
