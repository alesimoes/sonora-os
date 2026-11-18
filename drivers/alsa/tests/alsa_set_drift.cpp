// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-alsa-set-drift: measurement R1 of plan drivers.multi_interface
// (ADR-0289 §6) on real hardware. Opens every USB interface present through
// AlsaDeviceSet (the backend the engine's --backend multi runs), the lowest
// unit key as master, and for --seconds logs once a second, per device, its
// frame count against CLOCK_MONOTONIC. At the end it prints, per follower,
// the drift against the master in ppm (and its spread over the run), each
// device's callback interval histogram, its xruns, and every unit's key.
//
//   sonora-alsa-set-drift [--seconds N] [--period F] [--rate HZ] [--log FILE]
//
// It needs the cards to itself (stop PipeWire first) and writes nothing to
// them but silence. Not a ctest: it needs two real interfaces.
#include <time.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sonora/alsa_device_set.h"

namespace {

using sonora::backend::AudioBlock;

uint64_t mono_ns() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000000000ull + static_cast<uint64_t>(ts.tv_nsec);
}

// Callback intervals in 0.25 ms bins up to 20 ms; the last bin is "more".
constexpr std::size_t kBins = 81;

struct Intervals {
    std::array<std::atomic<uint64_t>, kBins> bins{};
    std::atomic<uint64_t> last{0};
    std::atomic<uint64_t> worst{0};
    void note() noexcept {
        const uint64_t now = mono_ns();
        const uint64_t prev = last.exchange(now);
        if (prev == 0) return;
        const uint64_t d = now - prev;
        bins[std::min<uint64_t>(d / 250000, kBins - 1)].fetch_add(1);
        uint64_t w = worst.load();
        while (d > w && !worst.compare_exchange_weak(w, d)) {
        }
    }
};

class Master final : public sonora::backend::ProcessCallback {
public:
    void process(const AudioBlock& b) noexcept override {
        times.note();
        for (uint32_t c = 0; c < b.output_count; ++c) std::memset(b.outputs[c], 0, sizeof(float) * b.nframes);
    }
    Intervals times;
};

class Follower final : public sonora::backend::DeviceStream {
public:
    void transfer(const AudioBlock& b) noexcept override {
        times.note();
        for (uint32_t c = 0; c < b.output_count; ++c) std::memset(b.outputs[c], 0, sizeof(float) * b.nframes);
    }
    Intervals times;
};

void print_histogram(const char* who, const Intervals& t) {
    std::printf("%s callback interval (ms: count), worst %.3f ms\n", who, t.worst.load() / 1e6);
    for (std::size_t i = 0; i < kBins; ++i) {
        const uint64_t n = t.bins[i].load();
        if (n == 0) continue;
        if (i + 1 == kBins) {
            std::printf("  >=%.2f: %llu\n", i * 0.25, static_cast<unsigned long long>(n));
        } else {
            std::printf("  %.2f-%.2f: %llu\n", i * 0.25, (i + 1) * 0.25, static_cast<unsigned long long>(n));
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    double seconds = 3600;
    sonora::AlsaDeviceSet::Options o;
    std::string log_path = "alsa-set-drift.tsv";
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const bool more = i + 1 < argc;
        if (a == "--seconds" && more) {
            seconds = std::atof(argv[++i]);
        } else if (a == "--period" && more) {
            o.period_frames = static_cast<uint32_t>(std::atoi(argv[++i]));
        } else if (a == "--rate" && more) {
            o.rate = static_cast<uint32_t>(std::atoi(argv[++i]));
        } else if (a == "--log" && more) {
            log_path = argv[++i];
        } else {
            std::fprintf(stderr, "usage: %s [--seconds N] [--period F] [--rate HZ] [--log FILE]\n", argv[0]);
            return 2;
        }
    }
    sonora::AlsaDeviceSet set(o);
    const auto devices = set.enumerate();
    for (const auto& d : devices) {
        std::printf("Interface %u: key \"%s\", %u in / %u out, %u Hz\n", d.display_index,
                    d.id.unit_key.c_str(), d.in_channels, d.out_channels, d.sample_rate);
    }
    if (devices.size() < 2) {
        std::fprintf(stderr, "alsa-set-drift: %zu USB interface(s) found; two are needed\n", devices.size());
        return 2;
    }
    sonora::backend::DeviceSetConfig config;
    config.client_name = "sonora-alsa-set-drift";
    config.required_rate = o.rate;
    config.master = devices[0].id;
    std::vector<std::unique_ptr<Follower>> followers;
    std::vector<sonora::backend::DeviceStream*> streams;
    for (std::size_t i = 1; i < devices.size(); ++i) {
        config.followers.push_back(devices[i].id);
        followers.push_back(std::make_unique<Follower>());
        streams.push_back(followers.back().get());
    }
    Master master;
    std::string why;
    if (!set.open(config, master, streams, why) || !set.activate(why)) {
        std::fprintf(stderr, "alsa-set-drift: %s\n", why.c_str());
        return 1;
    }
    std::FILE* log = std::fopen(log_path.c_str(), "w");
    if (log == nullptr) {
        std::fprintf(stderr, "alsa-set-drift: cannot write %s\n", log_path.c_str());
        set.deactivate();
        return 1;
    }
    std::fprintf(log, "t_ns");
    for (uint32_t d = 0; d < set.device_count(); ++d) std::fprintf(log, "\tframes_%u\txruns_%u", d + 1, d + 1);
    std::fprintf(log, "\n");
    const uint32_t n = set.device_count();
    // Drift per follower over each minute, for the spread.
    std::vector<std::vector<double>> minute_ppm(n);
    std::vector<uint64_t> last_frames(n, 0);
    uint64_t last_minute_ns = 0;
    const uint64_t start = mono_ns();
    std::vector<uint64_t> first(n, 0);
    for (uint32_t d = 0; d < n; ++d) first[d] = set.frames(d);
    while (mono_ns() - start < static_cast<uint64_t>(seconds * 1e9) && !set.fatal()) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        const uint64_t t = mono_ns();
        std::fprintf(log, "%llu", static_cast<unsigned long long>(t));
        for (uint32_t d = 0; d < n; ++d) {
            std::fprintf(log, "\t%llu\t%u", static_cast<unsigned long long>(set.frames(d)), set.xruns(d));
        }
        std::fprintf(log, "\n");
        if (t - (last_minute_ns ? last_minute_ns : start) >= 60000000000ull) {
            const uint64_t m = set.frames(0) - last_frames[0];
            for (uint32_t d = 1; d < n && last_minute_ns != 0 && m > 0; ++d) {
                const double f = static_cast<double>(set.frames(d) - last_frames[d]);
                minute_ppm[d].push_back((f / static_cast<double>(m) - 1.0) * 1e6);
            }
            for (uint32_t d = 0; d < n; ++d) last_frames[d] = set.frames(d);
            last_minute_ns = t;
        }
    }
    std::fclose(log);
    const bool fatal = set.fatal();
    const std::string reason = set.fatal_reason();
    const uint64_t master_frames = set.frames(0) - first[0];
    std::vector<uint64_t> got(n);
    for (uint32_t d = 0; d < n; ++d) got[d] = set.frames(d) - first[d];
    std::vector<uint32_t> xr(n);
    for (uint32_t d = 0; d < n; ++d) xr[d] = set.xruns(d);
    set.deactivate();

    std::printf("alsa-set-drift: %.0f s, period %u, %s\n", (mono_ns() - start) / 1e9, o.period_frames,
                fatal ? reason.c_str() : "no device lost");
    print_histogram("Interface 1 (master)", master.times);
    std::printf("Interface 1: %u xruns\n", xr[0]);
    for (uint32_t d = 1; d < n; ++d) {
        const double ppm = master_frames ? (static_cast<double>(got[d]) / master_frames - 1.0) * 1e6 : 0.0;
        double lo = 0, hi = 0;
        if (!minute_ppm[d].empty()) {
            lo = *std::min_element(minute_ppm[d].begin(), minute_ppm[d].end());
            hi = *std::max_element(minute_ppm[d].begin(), minute_ppm[d].end());
        }
        std::printf("Interface %u: drift %+.3f ppm against the master (per minute %+.3f .. %+.3f), %u xruns\n",
                    d + 1, ppm, lo, hi, xr[d]);
        const std::string who = "Interface " + std::to_string(d + 1);
        print_histogram(who.c_str(), followers[d - 1]->times);
    }
    std::printf("per-second log: %s\n", log_path.c_str());
    return fatal ? 1 : 0;
}
