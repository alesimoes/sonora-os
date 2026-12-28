// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Neural Tube: the capture inside the plugin is the manifest's
// file, it loads, and what is heard is that network (the same samples the
// Amp processor gives with the file loaded, less the constant the network
// idles at), distorted as a drive is. Silence in is silence out, and a stereo
// input stays stereo, each side through its own network (the audit of
// 2026-12-27 measured -58.6 dBFS of DC on silence and L - R at -240 dBFS). A
// capture the machine cannot run in class E is refused: the input passes
// untouched, the status says why, and the next prepare() tries again.
//
//   test_native_tubeneural_capture <captures dir>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

#include "sonora/ampcab/nam_file.h"
#include "sonora/native/amp.h"
#include "sonora/sha256.h"
#include "support.h"

namespace {

using namespace sonora;
using namespace tubeneural_test;
namespace tn = native::tubeneural;

std::string read_all(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

int test_embedded_is_the_manifest_file(const std::string& dir) {
    const std::string file = read_all(dir + "/sonora-tube-drive.nam");
    const std::string manifest = read_all(dir + "/manifest.json");
    CHECK(!file.empty() && !manifest.empty());
    const std::string_view embedded = tn::capture_bytes();
    CHECK(embedded.size() == file.size());
    CHECK(embedded == std::string_view(file));
    // The card and the manifest pin the file by sha256 (ADR-0321): a capture
    // retrained without its manifest entry fails here, not in a session.
    CHECK(manifest.find("\"" + sha256_hex(embedded) + "\"") != std::string::npos);
    CHECK(manifest.find("\"size\": " + std::to_string(embedded.size())) != std::string::npos);
    return 0;
}

// The amplitude of `hz` in the last `frames` samples (a whole number of periods).
double tone_amplitude(const std::vector<float>& x, double hz, double rate, std::size_t frames) {
    double re = 0.0, im = 0.0;
    const std::size_t from = x.size() - frames;
    for (std::size_t i = from; i < x.size(); ++i) {
        const double ph = 2.0 * kPi * hz * static_cast<double>(i) / rate;
        re += x[i] * std::cos(ph);
        im += x[i] * std::sin(ph);
    }
    return 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(frames);
}

int test_it_is_a_drive() {
    auto p = make_loaded(48000.0, 2);
    CHECK(p != nullptr);
    CHECK(p->status().text == "model");
    CHECK(p->latency() == 0);  // a 48 kHz capture in a 48 kHz session
    const std::vector<float> in = sine(1000.0, 48000.0, 0.5, 48000);
    const std::vector<float> out = run(*p, in, 2);
    const double level = rms(out, 24000);
    CHECK(std::isfinite(level) && level > 0.01);  // audio, not silence
    const double fund = tone_amplitude(out, 1000.0, 48000.0, 4800);
    double harm = 0.0;
    for (int k = 2; k <= 8; ++k) {
        const double a = tone_amplitude(out, 1000.0 * k, 48000.0, 4800);
        harm += a * a;
    }
    const double thd = std::sqrt(harm) / fund;
    std::printf("tubeneural: 1 kHz at -6 dBFS: output %.2f dBFS rms, THD %.2f %%\n", 20.0 * std::log10(level),
                100.0 * thd);
    CHECK(fund > 0.05);
    CHECK(thd > 0.005 && thd < 1.0);  // the stage's harmonics are there
    return 0;
}

// The plugin's wet path against the Amp processor with the file loaded: the
// same network, resampler pair and latency, sample for sample. The amp is
// given the capture as the plugin gives it, its idle output taken off.
int test_matches_the_amp(const std::string& dir, double rate) {
    auto model = std::make_shared<ampcab::NamModel>();
    std::string error;
    CHECK(ampcab::read_nam_file(dir + "/sonora-tube-drive.nam", model.get(), &error));
    auto amp = native::make_amp();
    amp->set_budget(native::amp::Budget{1e12, 1e12});
    amp->set_param(native::amp::kNormalise, 0.0f);
    native::amp::CaptureSource src;
    const std::shared_ptr<const ampcab::NamModel> shared = model;
    src.make = [shared](std::string* why) { return native::amp::make_neural_model(*shared, why); };
    src.rate = model->sample_rate;
    src.remove_idle = true;
    CHECK(amp->load_capture(src, error) == native::Amp::LoadResult::Ok);
    CHECK(amp->prepare(rate, kBlock, 1));
    // What is taken off is the constant the audit measured, -0.001176.
    CHECK(std::fabs(amp->status().idle + 0.001176) < 2e-5);
    auto p = make_loaded(rate, 1);
    CHECK(p != nullptr);
    CHECK(p->latency() == amp->latency());
    const std::vector<float> in = sine(220.0, rate, 0.4, 24000);
    const std::vector<float> ours = run(*p, in, 1);
    const std::vector<float> theirs = run(*amp, in, 1);
    const double diff = largest_difference(ours, theirs);
    const tn::Status st = p->status();
    std::printf("tubeneural: %.0f Hz session, latency %u samples, largest difference from the amp %.2e; load-time "
                "timing of a 128-sample block here: p99.9 %.0f us, max %.0f us (class E: 250, 500)\n",
                rate, p->latency(), diff, st.p999_us, st.max_us);
    CHECK(diff <= 1e-6);
    CHECK(largest_difference(ours, in) > 1e-3);  // and it is not the input
    return 0;
}

// Silence in, silence out, from the first sample: on a silent track the
// network alone gave a constant -0.001176 (-58.6 dBFS).
int test_silence_stays_silent(double rate) {
    for (const std::uint32_t channels : {1u, 2u}) {
        auto p = make_loaded(rate, channels);
        CHECK(p != nullptr);
        const std::vector<float> out = run(*p, std::vector<float>(48 * kBlock, 0.0f), channels);
        double peak = 0.0;
        for (float v : out) peak = std::max(peak, std::fabs(static_cast<double>(v)));
        std::printf("tubeneural: %.0f Hz, %u channel(s): silence in, peak out %.3g\n", rate, channels, peak);
        // Exactly, at every rate: a residue of one rounding step left after
        // the resampler made a reused instance differ from a fresh one.
        CHECK(peak == 0.0);
    }
    return 0;
}

// A stereo input stays stereo: each side is what a mono instance makes of
// that side alone, sample for sample, so the two outputs differ as the two
// inputs do. Summed to mono, as it was, both outputs were one signal.
int test_stereo_stays_stereo(double rate) {
    const std::size_t frames = 96 * kBlock;
    const std::vector<float> l_in = sine(330.0, rate, 0.3, frames), r_in = sine(550.0, rate, 0.2, frames);
    auto stereo = make_loaded(rate, 2);
    auto left = make_loaded(rate, 1), right = make_loaded(rate, 1);
    CHECK(stereo != nullptr && left != nullptr && right != nullptr);
    std::vector<float> l = l_in, r = r_in;
    run_stereo(*stereo, l, r);
    const std::vector<float> l_alone = run(*left, l_in, 1), r_alone = run(*right, r_in, 1);
    const double dl = largest_difference(l, l_alone), dr = largest_difference(r, r_alone);
    std::vector<float> side(frames);
    for (std::size_t i = 0; i < frames; ++i) side[i] = l[i] - r[i];
    const double side_rms = rms(side, frames / 2), left_rms = rms(l, frames / 2);
    std::printf("tubeneural: %.0f Hz stereo: left vs a mono instance %.2e, right %.2e; L - R %.1f dBFS rms "
                "(left %.1f)\n",
                rate, dl, dr, 20.0 * std::log10(side_rms), 20.0 * std::log10(left_rms));
    CHECK(dl == 0.0 && dr == 0.0);
    CHECK(side_rms > 0.01);  // over -40 dBFS: not one signal on both sides
    return 0;
}

int test_refused_passes_the_input_and_says_why() {
    auto p = native::make_tubeneural();
    p->set_budget(tn::Budget{1e-6, 1e-6});  // nothing fits this
    CHECK(p->prepare(48000.0, kBlock, 2));
    const tn::Status s = p->status();
    CHECK(!s.loaded);
    CHECK(s.text.find("model not loaded, the input passes") == 0);
    CHECK(s.text.find("class E budget") != std::string::npos);

    // Stereo, different on each side: each channel's own input comes back.
    std::vector<float> l = sine(330.0, 48000.0, 0.3, kBlock), r = sine(550.0, 48000.0, 0.2, kBlock);
    const std::vector<float> l0 = l, r0 = r;
    const float* in[2] = {l.data(), r.data()};
    float* out[2] = {l.data(), r.data()};
    p->process(native::AudioBuffers{in, out, nullptr, 2, 0, kBlock}, nullptr, 0, native::Transport{});
    CHECK(largest_difference(l, l0) <= 1e-7 && largest_difference(r, r0) <= 1e-7);

    // The refusal is not for ever: with room, the next prepare() loads it.
    p->set_budget(tn::Budget{1e12, 1e12});
    CHECK(p->prepare(48000.0, kBlock, 2));
    CHECK(p->status().loaded && p->status().text == "model");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: test_native_tubeneural_capture <captures dir>\n");
        return 2;
    }
    const std::string dir = argv[1];
    if (test_embedded_is_the_manifest_file(dir) != 0) return 1;
    if (test_it_is_a_drive() != 0) return 1;
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        if (test_matches_the_amp(dir, rate) != 0) return 1;
        if (test_silence_stays_silent(rate) != 0) return 1;
        if (test_stereo_stays_stereo(rate) != 0) return 1;
    }
    if (test_refused_passes_the_input_and_says_why() != 0) return 1;
    std::puts("native_tubeneural_capture: ok");
    return 0;
}
