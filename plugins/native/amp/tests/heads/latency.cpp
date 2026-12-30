// SPDX-License-Identifier: GPL-3.0-or-later
//
// Quality changes what a head's oversampler does (Forge runs a higher factor
// in Standard), never what it reports: delay compensation must not move with
// it. Every head AS Amp plays, at each session rate.
#include <cstdint>
#include <cstdio>

#include "../../src/heads/head_engine.h"
#include "../../src/heads/head_rig.h"

int main() {
    using namespace sonora;
    using namespace sonora::native::amp;
    int failures = 0;
    for (std::uint32_t head = 0; head < kHeadCount; ++head) {
        const std::uint32_t voice = kFirstHead + head;
        const char* why = "";
        const HeadSpec spec = loaded_head(voice, HeadSwitches{}, cabinets::rig(voice, {}), &why, kHeads);
        for (double fs : {44100.0, 48000.0, 96000.0, 192000.0}) {
            HeadEngine eco, standard;
            if (!eco.prepare(spec, HeadQuality::Eco, fs, 1) || !standard.prepare(spec, HeadQuality::Standard, fs, 1)) {
                std::printf("FAIL head %u at %g: prepare: %s %s %s\n", head, fs, why, eco.error(), standard.error());
                ++failures;
                continue;
            }
            const bool ok = eco.latency() > 0 && eco.latency() == standard.latency();
            std::printf("%s head %u at %6g: latency eco %u, standard %u\n", ok ? "ok  " : "FAIL", head, fs,
                        static_cast<unsigned>(eco.latency()), static_cast<unsigned>(standard.latency()));
            failures += !ok;
        }
    }
    return failures == 0 ? 0 : 1;
}
