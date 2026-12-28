// SPDX-License-Identifier: GPL-3.0-or-later
//
// The factory kit: valid under the contract, the same every time, and
// weighted as asked (a kick on its sub with a click, a snare on its body).
#include <cmath>
#include <cstddef>
#include <vector>

#include "check.h"
#include "sonora/drumkit/factory.h"
#include "sonora/drumkit/kit_file.h"
#include "sonora/dsp/biquad.h"

using namespace sonora;
using namespace sonora::drumkit;

namespace {

// Energy of the first 100 ms between lo and hi (fourth order each side).
double band_energy(const std::vector<float>& x, double lo, double hi) {
    dsp::FilterSpec spec;
    spec.shape = dsp::Shape::HighPass;
    spec.freq_hz = lo;
    const auto hp = dsp::design_matched(spec, kKitRate);
    spec.shape = dsp::Shape::LowPass;
    spec.freq_hz = hi;
    const auto lp = dsp::design_matched(spec, kKitRate);
    dsp::BiquadState a, b, c, d;
    double sum = 0.0;
    for (std::size_t i = 0; i < kKitRate / 10 && i < x.size(); ++i) {
        const double y = d.tick(lp, c.tick(lp, b.tick(hp, a.tick(hp, x[i]))));
        sum += y * y;
    }
    return sum;
}

}  // namespace

int main() {
    const DrumKit kit = make_factory_kit();
    std::string error;
    CHECK(check_kit(kit, error));
    CHECK(kit.samples.size() == 2u * kFactoryLayers * kFactoryRoundRobins);

    const DrumKit again = make_factory_kit();
    for (std::size_t i = 0; i < kit.samples.size(); ++i) CHECK(kit.samples[i].audio == again.samples[i].audio);

    for (const Sample& s : kit.samples) {
        CHECK(s.anchor_frame > 0.0f && s.anchor_frame <= kMaxLeadFrames);
        CHECK(std::fabs(s.audio.back()) < 1e-4f);
        if (s.drum == Drum::Kick) {
            const double sub = band_energy(s.audio, 30.0, 110.0);
            CHECK(sub > band_energy(s.audio, 400.0, 2000.0));
            CHECK(sub > band_energy(s.audio, 2000.0, 8000.0));
            CHECK(band_energy(s.audio, 2000.0, 8000.0) > 0.0);
        } else {
            const double body = band_energy(s.audio, 130.0, 400.0);
            CHECK(body > 2.0 * band_energy(s.audio, 2000.0, 8000.0));
            CHECK(body > band_energy(s.audio, 30.0, 110.0));
        }
    }

    KitFolders folders;
    folders.user = test_folder("sonora_factory_kit_test") + "/drum-kits";
    std::string path;
    CHECK(ensure_factory_kit(folders, path, error));
    DrumKit read;
    CHECK(read_kit(path, read, error));
    CHECK(read.samples.size() == kit.samples.size());
    CHECK(ensure_factory_kit(folders, path, error));
    return 0;
}
