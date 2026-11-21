// SPDX-License-Identifier: GPL-3.0-or-later
#include "mb_extractor.h"

#include <algorithm>
#include <cmath>

#include "mb_measure.h"
#include "sonora/dsp/loudness.h"

namespace sonora::analyze::mixbalance {
namespace {

bool all_finite(const std::vector<float>& x) {
    for (float v : x)
        if (!std::isfinite(v)) return false;
    return true;
}

double integrated_lufs(const MonoBuffer& b) {
    dsp::LoudnessMeter meter;
    if (!meter.prepare(b.sample_rate, 1, nullptr, false)) return dsp::LoudnessMeter::kFloorLufs;
    constexpr std::size_t kBlock = 4800;
    for (std::size_t off = 0; off < b.samples.size(); off += kBlock) {
        const float* ch[1] = {b.samples.data() + off};
        meter.process(ch, static_cast<std::uint32_t>(std::min(kBlock, b.samples.size() - off)));
    }
    return meter.integrated_lufs();
}

void shape_of(const Spectrogram& s, MixBandSet& spectrum, MixBandSet& dynamics) {
    const BandWindows w = band_windows(s);
    const std::vector<char> use = gate_windows(w.total);
    spectrum = spectrum_of(w.e, use);
    dynamics = dynamics_of(w.e, use);
}

}  // namespace

bool extract_bus_features(const MonoBuffer& bus, MixFeatures& out, Spectrogram& spec, std::string& error) {
    if (bus.samples.empty() || !all_finite(bus.samples)) {
        error = "mixbalance: the mix is empty or holds a non-finite sample";
        return false;
    }
    out = MixFeatures{};
    out.integrated_lufs = integrated_lufs(bus);
    if (out.integrated_lufs <= -150.0) {
        error = "mixbalance: the mix is silent";
        return false;
    }
    if (!compute_spectrogram(bus.samples, bus.sample_rate, spec)) {
        error = "mixbalance: the mix cannot be analysed at this sample rate";
        return false;
    }
    shape_of(spec, out.bus_spectrum, out.bus_dynamics);
    out.bus_band_crest = band_crest_of(spec);
    double peak = 0.0, sq = 0.0;
    for (float v : bus.samples) {
        peak = std::max(peak, std::fabs(double(v)));
        sq += double(v) * double(v);
    }
    const double rms = std::sqrt(sq / double(bus.samples.size()));
    out.crest_valid = rms > 0.0 && peak > 0.0;
    out.crest_db = out.crest_valid ? 20.0 * std::log10(peak / rms) : 0.0;
    return true;
}

bool NativeMixFeatureExtractor::extract(const std::vector<MixTrackInput>& inputs, const std::vector<MonoBuffer>& tracks,
                                        const MonoBuffer& bus, MixFeatures& out, std::string& error) {
    if (inputs.size() != tracks.size()) {
        error = "mixbalance: tracks and inputs disagree";
        return false;
    }
    Spectrogram bus_spec;
    if (!extract_bus_features(bus, out, bus_spec, error)) return false;
    std::vector<Spectrogram> specs(tracks.size());
    std::vector<std::string> ids;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        TrackFeatures t;
        t.track_id = inputs[i].track_id;
        ids.push_back(t.track_id);
        // A silent or unmeasurable track keeps invalid sets: never 0.
        if (all_finite(tracks[i].samples) && compute_spectrogram(tracks[i].samples, tracks[i].sample_rate, specs[i]))
            shape_of(specs[i], t.spectrum, t.dynamics);
        out.tracks.push_back(std::move(t));
    }
    masking_cells(ids, specs, bus_spec, out.masking);
    return true;
}

}  // namespace sonora::analyze::mixbalance
