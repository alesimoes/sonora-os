// SPDX-License-Identifier: GPL-3.0-or-later
//
// A kit from WAV hits (ADR-0400 section 6): the hit the user approved comes
// in as it is, both channels, with its attack found; a long silence before it
// and a long tail are cut and reported; what is not one hit is refused.
// Synthetic audio only.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "sonora/drumkit/hit_import.h"
#include "sonora/drumkit/kit_file.h"
#include "sonora/wav_writer.h"

using namespace sonora::drumkit;

namespace {

// A snare-like hit `lead` seconds into the file.
std::vector<float> hit(double rate, double lead, double seconds, std::uint32_t channels) {
    const auto frames = static_cast<std::size_t>(std::llround(seconds * rate));
    std::vector<float> x(frames * channels, 0.0f);
    for (std::size_t i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / rate - lead;
        if (t < 0.0) continue;
        const double v = 0.6 * std::exp(-t / 0.05) * std::sin(6.283185307179586 * 190.0 * t) +
                         0.3 * std::exp(-t / 0.003) * std::sin(6.283185307179586 * 1500.0 * t);
        for (std::uint32_t c = 0; c < channels; ++c) x[i * channels + c] = static_cast<float>(c == 0 ? v : 0.5 * v);
    }
    return x;
}

std::string wav(const std::string& path, const std::vector<float>& x, std::uint32_t rate, std::uint32_t channels) {
    sonora::WavWriter w;
    CHECK(w.open(path, rate, static_cast<std::uint16_t>(channels), sonora::WavWriter::Format::Float32, 0));
    CHECK(w.write(x.data(), x.size() / channels));
    w.close();
    return path;
}

}  // namespace

int main() {
    const std::string dir = test_folder("sonora_drumkit_import");
    std::string error;
    DrumKit kit;
    std::vector<HitImportReport> reports;

    // An approved stereo hit, already tight: not one sample changes.
    const std::vector<float> tight = hit(48000, 0.002, 0.4, 2);
    const std::string snare = wav(dir + "/snare.wav", tight, 48000, 2);
    CHECK(import_hits("Approved snare", "kept by ear", {{snare, Drum::Snare}}, kit, reports, error));
    CHECK(kit.channels == 2 && kit.samples.size() == 1);
    CHECK(kit.samples[0].audio == tight);
    CHECK(!kit.samples[0].composite && kit.samples[0].hits_averaged == 1 && kit.samples[0].gain_db == 0.0f);
    CHECK(kit.samples[0].anchor_frame >= 96.0f && kit.samples[0].anchor_frame < 96.0f + 48.0f);
    CHECK(!reports[0].resampled && reports[0].lead_cut_ms == 0.0 && reports[0].tail_cut_ms == 0.0);
    const float anchor = kit.samples[0].anchor_frame;

    // It is a kit like any other.
    DrumKit back;
    CHECK(write_kit(dir + "/one.askit", kit, error) && read_kit(dir + "/one.askit", back, error));
    CHECK(back.samples[0].audio == tight && back.samples[0].anchor_frame == anchor);

    // The same hit after 300 ms of silence: the attack is the same distance
    // from the hit's own start, whatever was cut.
    const std::string late = wav(dir + "/late.wav", hit(48000, 0.3, 0.7, 2), 48000, 2);
    CHECK(import_hits("Late", "", {{late, Drum::Snare}}, kit, reports, error));
    CHECK(reports[0].lead_cut_ms > 290.0 && kit.samples[0].anchor_frame <= kMaxLeadFrames);
    const double file_anchor = kit.samples[0].anchor_frame + reports[0].lead_cut_ms * 48.0;
    CHECK(std::fabs(file_anchor - 0.3 * 48000 - (anchor - 96.0)) < 0.05);

    // Another rate, and a mono kick beside a stereo snare, with a second take.
    const std::string kick = wav(dir + "/kick.wav", hit(44100, 0.002, 0.3, 1), 44100, 1);
    CHECK(import_hits("Both", "", {{kick, Drum::Kick}, {snare, Drum::Snare}, {late, Drum::Snare}}, kit, reports, error));
    CHECK(kit.channels == 2 && kit.samples.size() == 3 && reports[0].resampled);
    CHECK(kit.samples[0].frames(2) == 14400 && kit.samples[2].round_robin == 1);
    for (std::size_t i = 0; i < kit.samples[0].frames(2); ++i) {
        CHECK(kit.samples[0].audio[2 * i] == kit.samples[0].audio[2 * i + 1]);
    }
    CHECK(std::fabs(kit.samples[0].anchor_frame - anchor) < 1.5f);

    // Toms are drums like the others, each with takes of its own.
    CHECK(import_hits("Toms", "", {{snare, Drum::HighTom}, {snare, Drum::FloorTom}, {late, Drum::FloorTom}}, kit, reports,
                      error));
    CHECK(kit.samples[0].drum == Drum::HighTom && kit.samples[1].round_robin == 0 && kit.samples[2].round_robin == 1);
    CHECK(kit_info(kit).floor_tom.samples == 2 && kit_info(kit).mid_tom.samples == 0);

    // Longer than a sample may be: cut to a second, silent at the end.
    std::vector<float> ringing = hit(48000, 0.002, 2.0, 1);
    for (std::size_t i = 96; i < ringing.size(); ++i) ringing[i] += 0.05f * static_cast<float>(std::sin(0.02 * static_cast<double>(i)));
    const std::string longer = wav(dir + "/long.wav", ringing, 48000, 1);
    CHECK(import_hits("Long", "", {{longer, Drum::Kick}}, kit, reports, error));
    CHECK(kit.samples[0].frames(1) == kMaxSampleFrames && reports[0].tail_cut_ms > 900.0);
    CHECK(std::fabs(kit.samples[0].audio.back()) < 1e-4f);

    const std::string silent = wav(dir + "/silent.wav", std::vector<float>(4800, 0.0f), 48000, 1);
    const std::string track = wav(dir + "/track.wav", std::vector<float>(48000 * 11, 0.1f), 48000, 1);
    const std::string wide = wav(dir + "/wide.wav", std::vector<float>(4800 * 4, 0.1f), 48000, 4);
    const DrumKit before = kit;
    for (const std::string& bad : {silent, track, wide, dir + "/none.wav", dir + "/one.txt"}) {
        error.clear();
        CHECK(!import_hits("Bad", "", {{bad, Drum::Kick}}, kit, reports, error) && !error.empty());
        CHECK(kit.name == before.name);
    }
    CHECK(!import_hits("Nothing", "", {}, kit, reports, error));
    CHECK(!import_hits("", "", {{snare, Drum::Snare}}, kit, reports, error));
    std::filesystem::remove_all(dir);
    std::printf("dsp_drumkit_import: ok\n");
    return 0;
}
