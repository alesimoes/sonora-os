// SPDX-License-Identifier: GPL-3.0-or-later
#include "suite_parts.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <string>
#include <vector>

#include "../src/cab_model.h"
#include "sonora/dsp/math.h"
#include "sonora/native/cab.h"

namespace sonora::native::suites::cab_parts {

namespace {

using cab::CabSetup;
using measure::Suite;

std::vector<float> grid(double from, double to, double octave_step) {
    std::vector<float> hz;
    for (double f = from; f <= to; f *= std::exp2(octave_step)) hz.push_back(static_cast<float>(f));
    return hz;
}

std::string setup_name(const CabSetup& c) {
    return "cabinet " + std::to_string(c.cabinet) + ", speaker " + std::to_string(c.speaker) + ", mic " +
           std::to_string(c.mic) + ", place " + std::to_string(c.position);
}

// Mean power over a band, dB; NaN where the model gives no curve.
double band_db(const CabSetup& c, double from, double to) {
    const std::vector<float> hz = grid(from, to, 1.0 / 24.0);
    std::vector<float> db(hz.size());
    if (!cab::miked_magnitude_db(c, hz.data(), db.data(), static_cast<std::uint32_t>(hz.size()))) return std::nan("");
    double p = 0.0;
    for (float v : db) p += std::pow(10.0, v / 10.0);
    return 10.0 * std::log10(p / static_cast<double>(db.size()));
}

}  // namespace

void every_setup(Suite& s) {
    int missing = 0, strays = 0;
    double level = 0.0;
    std::string worst;
    for (std::uint32_t c = cabinets::kFirstShape; c <= cabinets::kCabinetCount; ++c)
        for (std::uint32_t sp = 0; sp <= cabinets::kSpeakerCount; ++sp)
            for (std::uint32_t mic = 0; mic < cabinets::kMicCount; ++mic)
                for (std::uint32_t pos = 0; pos < cabinets::kSpotCount; ++pos)
                    for (double cm : {cabinets::kMinDistanceCm, cabinets::kMaxDistanceCm}) {
                        const CabSetup setup{c, sp, mic, pos, cm};
                        const double db = band_db(setup, 100.0, 5000.0);
                        if (!std::isfinite(db)) {
                            ++missing;
                            continue;
                        }
                        if (std::fabs(db) > level) {
                            level = std::fabs(db);
                            worst = setup_name(setup);
                        }
                    }
    s.check("shapes with no finite curve", missing, 0, missing == 0, "setups");
    s.check_le("a shape's mean power, 100 Hz to 5 kHz: |dB|", level, 0.1, "dB", worst);
    const float hz[1] = {1000.0f};
    float db[1] = {0.0f};
    for (std::uint32_t c = 0; c < cabinets::kFirstShape; ++c) strays += cab::miked_magnitude_db({c}, hz, db, 1);
    s.check("choices that are no shape but give a curve", strays, 0, strays == 0, "");
}

void moving_the_microphone(Suite& s) {
    // The places by radius (the choices are in the order they were added).
    std::vector<std::uint32_t> places(cabinets::kSpotCount);
    for (std::uint32_t i = 0; i < cabinets::kSpotCount; ++i) places[i] = i;
    std::sort(places.begin(), places.end(),
              [](std::uint32_t a, std::uint32_t b) { return cabinets::kSpots[a].radius < cabinets::kSpots[b].radius; });
    for (std::uint32_t c = cabinets::kFirstShape; c <= cabinets::kCabinetCount; ++c)
        for (std::uint32_t mic = 0; mic < cabinets::kMicCount; ++mic) {
            double rise = -1e9, last = 1e9;
            for (std::uint32_t pos : places) {
                const CabSetup setup{c, 0, mic, pos, cabinets::kDefaultDistanceCm};
                const double top = band_db(setup, 2500.0, 5000.0) - band_db(setup, 300.0, 800.0);
                if (last < 1e9) rise = std::max(rise, top - last);
                last = top;
            }
            s.check_le("top over mid rising from cap to surround, " + setup_name({c, 0, mic, 0}), rise, 0.0, "dB");
            const auto model = cab::kMicModels[mic]();
            if (model.gradient.v <= 0.0) continue;  // no proximity effect to lose
            rise = -1e9;
            last = 1e9;
            for (double cm : {0.0, 2.5, 5.0, 10.0, 20.0, 30.0}) {
                const CabSetup setup{c, 0, mic, 1, cm};
                const double bass = band_db(setup, 80.0, 160.0) - band_db(setup, 500.0, 1000.0);
                if (last < 1e9) rise = std::max(rise, bass - last);
                last = bass;
            }
            s.check_le("bass over mid rising with distance, " + setup_name({c, 0, mic, 1}), rise, 0.0, "dB");
        }
}

void curve_is_the_response(Suite& s) {
    const std::vector<float> hz = grid(100.0, 8000.0, 1.0 / 6.0);
    std::vector<float> db(hz.size());
    for (std::uint32_t c = cabinets::kFirstShape; c <= cabinets::kCabinetCount; ++c)
        for (std::uint32_t mic = 0; mic < cabinets::kMicCount; ++mic) {
            const CabSetup setup{c, 0, mic, 1, cabinets::kDefaultDistanceCm};
            const std::vector<float> h = cab::miked_response(setup);
            if (h.empty() || !cab::miked_magnitude_db(setup, hz.data(), db.data(),
                                                      static_cast<std::uint32_t>(hz.size()))) {
                s.fail("no response or curve, " + setup_name(setup));
                continue;
            }
            double error = 0.0;
            for (std::size_t i = 0; i < hz.size(); ++i) {
                // The floor of a deep notch is the 60 ms cut's, not the curve's.
                if (db[i] < -30.0f) continue;
                const double w = dsp::kTwoPi * hz[i] / cab::kBuiltinRate;
                std::complex<double> sum = 0.0;
                for (std::size_t n = 0; n < h.size(); ++n)
                    sum += static_cast<double>(h[n]) * std::polar(1.0, -w * static_cast<double>(n));
                error = std::max(error, std::fabs(measure::to_db(std::abs(sum)) - db[i]));
            }
            s.check_le("response against curve, " + setup_name(setup), error, 0.5, "dB");
        }
}

}  // namespace sonora::native::suites::cab_parts
