// SPDX-License-Identifier: GPL-3.0-or-later
#include "loader.h"

#include "ipc.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

namespace sonora::plugin_host {

void* open_library(const std::string& path, std::string& error) {
    void* h = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        const char* why = dlerror();
        error = why ? why : ("cannot load " + path);
    }
    return h;
}

void* library_symbol(void* library, const char* name) { return dlsym(library, name); }

void close_library(void* library) {
    if (library) dlclose(library);
}

std::vector<std::string> vst3_default_roots() {
    std::vector<std::string> roots;
    const char* home = std::getenv("HOME");
    if (!home || !*home) {
        if (const passwd* pw = getpwuid(getuid())) home = pw->pw_dir;
    }
    if (home && *home) roots.push_back(std::string(home) + "/.vst3");
    roots.push_back("/usr/lib/vst3");
    roots.push_back("/usr/local/lib/vst3");
    return roots;
}

const char* vst3_architecture() {
#if defined(__x86_64__)
    return "x86_64-linux";
#elif defined(__aarch64__)
    return "aarch64-linux";
#elif defined(__i386__)
    return "i386-linux";
#elif defined(__arm__)
    return "armv7l-linux";
#else
    return "unknown-linux";
#endif
}

IsolatedResult run_isolated(const std::function<int(std::FILE* out)>& body, uint64_t timeout_ns) {
    IsolatedResult r;
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) != 0) {
        r.output = "";
        r.exit_code = 127;
        r.exited = true;
        return r;
    }
    std::fflush(stdout);
    std::fflush(stderr);
    const pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        r.exited = true;
        r.exit_code = 127;
        return r;
    }
    if (pid == 0) {
        close(fds[0]);
        dup2(STDERR_FILENO, STDOUT_FILENO);
        std::FILE* out = fdopen(fds[1], "w");
        if (!out) _exit(127);
        // Fully buffered and large, so a record reaches the pipe in one
        // piece when the body flushes after it, not in BUFSIZ fragments.
        setvbuf(out, nullptr, _IOFBF, 1u << 20);
        const int code = body(out);
        std::fflush(out);
        std::fflush(stdout);
        // Not exit(): the child must not run the parent's atexit handlers or
        // a plugin's static destructors a second time.
        _exit(code);
    }
    close(fds[1]);
    const uint64_t end = monotonic_ns() + timeout_ns;
    char buf[4096];
    for (;;) {
        const uint64_t now = monotonic_ns();
        if (now >= end) {
            r.timed_out = true;
            kill(pid, SIGKILL);
            break;
        }
        pollfd p{fds[0], POLLIN, 0};
        const int ms = static_cast<int>(std::min<uint64_t>((end - now) / 1000000 + 1, 1000));
        const int n = poll(&p, 1, ms);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) continue;
        const ssize_t got = read(fds[0], buf, sizeof buf);
        if (got > 0) {
            r.output.append(buf, static_cast<std::size_t>(got));
            continue;
        }
        if (got < 0 && errno == EINTR) continue;
        break;  // EOF: the child closed stdout, normally by exiting
    }
    close(fds[0]);
    // EOF is not exit: a child that closed the pipe (or handed it to a
    // grandchild and stopped writing) can still hang, so the wait has the
    // same deadline as the reads.
    int status = 0;
    for (;;) {
        const pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) break;
        if (w < 0 && errno != EINTR) break;
        if (monotonic_ns() >= end) {
            r.timed_out = true;
            kill(pid, SIGKILL);
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
            }
            break;
        }
        usleep(2000);
    }
    // A child killed in the middle of a record leaves part of a line behind;
    // the caller appends its own record after this, so only whole lines stay.
    if (const std::size_t nl = r.output.rfind('\n'); nl == std::string::npos)
        r.output.clear();
    else
        r.output.resize(nl + 1);
    if (WIFEXITED(status)) {
        r.exited = !r.timed_out;
        r.exit_code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        r.signal = WTERMSIG(status);
    }
    return r;
}

namespace {
std::atomic<void*> g_telemetry_offer{nullptr};
std::atomic<std::int32_t> g_printing{0};
}

void set_printing(bool on) noexcept { g_printing.store(on ? 1 : 0, std::memory_order_relaxed); }

TelemetryOffer::TelemetryOffer(void* block) { g_telemetry_offer.store(block); }
TelemetryOffer::~TelemetryOffer() { g_telemetry_offer.store(nullptr); }

namespace {
// Main thread only, like the instantiation that registers into it.
bool g_response_window = false;
ResponseHook g_response_hook;
}  // namespace

ResponseOffer::ResponseOffer() {
    g_response_window = true;
    g_response_hook = ResponseHook{};
}
ResponseOffer::~ResponseOffer() {
    g_response_window = false;
    g_response_hook = ResponseHook{};
}
ResponseHook ResponseOffer::take() {
    const ResponseHook h = g_response_hook;
    g_response_hook = ResponseHook{};
    return h;
}

namespace {
void accept_response_hook(void* context, plugin::ResponsePublishFn publish) {
    if (!g_response_window || publish == nullptr || !g_response_hook.empty()) return;
    g_response_hook = ResponseHook{publish, context};
}
}  // namespace

namespace {
bool g_file_window = false;
std::string g_file_refusal;
}  // namespace

FileRefusalWindow::FileRefusalWindow() {
    g_file_window = true;
    g_file_refusal.clear();
}

FileRefusalWindow::~FileRefusalWindow() {
    g_file_window = false;
    g_file_refusal.clear();
}

std::string FileRefusalWindow::take() {
    std::string out;
    out.swap(g_file_refusal);
    return out;
}

namespace {
void accept_file_refusal(const char* reason) {
    // The first reason wins: a mono plugin's replicas refuse the same file
    // for the same reason.
    if (!g_file_window || reason == nullptr || !g_file_refusal.empty()) return;
    g_file_refusal = reason;
    if (g_file_refusal.empty()) g_file_refusal = "the plug-in refused the file";
}
}  // namespace

}  // namespace sonora::plugin_host

// Called by a Sonora native plugin from its constructor, on the thread that
// instantiates it. extern "C" and default visibility so dlsym(RTLD_DEFAULT)
// from the plugin's library finds it (the target links with ENABLE_EXPORTS).
extern "C" __attribute__((visibility("default"))) void* sonora_host_telemetry_take() {
    return sonora::plugin_host::g_telemetry_offer.exchange(nullptr);
}

// Called by a Sonora native plugin from its constructor, on the thread that
// instantiates it (contracts/plugin response_hook.h). Exported like the
// telemetry take above.
extern "C" __attribute__((visibility("default"))) void sonora_host_response_register(
    void* context, sonora::plugin::ResponsePublishFn publish) {
    sonora::plugin_host::accept_response_hook(context, publish);
}

// Called by a Sonora native plugin from setState() when a file slot does
// not load, on the thread that restores it (the host's main thread).
// Exported like the telemetry take above.
extern "C" __attribute__((visibility("default"))) void sonora_host_file_refused(const char* reason) {
    sonora::plugin_host::accept_file_refusal(reason);
}

// Called by a Sonora native plugin at the start of each run(), on the
// processing thread (contracts/plugin printing_hook.h): one atomic load.
extern "C" __attribute__((visibility("default"))) std::int32_t sonora_host_printing() {
    return sonora::plugin_host::g_printing.load(std::memory_order_relaxed);
}
