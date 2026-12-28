// SPDX-License-Identifier: GPL-3.0-or-later
//
// Kits replaced while samples play, from another thread: the audio thread
// only takes pointers (RTSan), the hand-over is free of races (TSan) and a
// kit still sounding is not freed (ASan).
#include <atomic>
#include <thread>

#include "support.h"

using namespace dttest;

int main() {
    const double fs = 48000.0;
    const std::string a = kit_file("swap_a", {sample_of(kick(fs))});
    const std::string b = kit_file("swap_b", {sample_of(kick(fs, 0.5, 0.2))});
    Signal x(4800, 0.0f);
    add(x, kick(fs), 100);
    auto p = make(fs, 64, a, {});
    std::atomic<bool> done{false};
    std::thread loader([&] {
        std::string error;
        for (int k = 0; k < 200; ++k) {
            CHECK(p->files()->load(0, k % 3 == 0 ? std::string() : (k % 2 != 0 ? a : b), error));
        }
        done.store(true);
    });
    int passes = 0;
    while (!done.load() || passes < 20) {
        for (float v : render(*p, x).out) CHECK(std::isfinite(v));
        ++passes;
    }
    loader.join();
    std::printf("native_drumtrigger_rt: ok (%d passes)\n", passes);
    return 0;
}
