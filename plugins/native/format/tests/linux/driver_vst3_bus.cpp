// SPDX-License-Identifier: GPL-3.0-or-later
//
// VST3 scenarios nokey, wide and setup: the buses a host hands over and
// setupProcessing() between two process() calls (bundle_driver.cpp).
#include "driver_block.h"
#include "proof_file.h"

namespace bundle_driver {

struct Buses {
    std::vector<std::vector<std::vector<float>>> data[2];  // [dir][bus][channel]
    std::vector<std::vector<float*>> ptrs[2];
    std::vector<v3_audio_bus_buffers> bufs[2];

    Buses(int32_t frames, const std::vector<int32_t>& ins, const std::vector<int32_t>& outs) {
        const std::vector<int32_t>* widths[2] = {&ins, &outs};
        for (int d = 0; d < 2; ++d) {
            const std::size_t n = widths[d]->size();
            data[d].resize(n);
            ptrs[d].resize(n);
            bufs[d].resize(n);
            for (std::size_t b = 0; b < n; ++b) {
                const auto ch = static_cast<std::size_t>((*widths[d])[b]);
                data[d][b].assign(ch, std::vector<float>(static_cast<std::size_t>(frames), 0.0f));
                for (auto& c : data[d][b]) ptrs[d][b].push_back(c.data());
                bufs[d][b].num_channels = (*widths[d])[b];
                bufs[d][b].channel_buffers_32 = ptrs[d][b].data();
            }
        }
    }

    v3_result run(Vst3& p, int32_t frames, Changes* params, int32_t in_buses) {
        Changes out_changes{&kChangesVt, nullptr, 0};
        v3_process_data d{};
        d.process_mode = V3_REALTIME;
        d.symbolic_sample_size = V3_SAMPLE_32;
        d.nframes = frames;
        d.num_input_buses = in_buses;
        d.num_output_buses = static_cast<int32_t>(bufs[1].size());
        d.inputs = bufs[0].data();
        d.outputs = bufs[1].data();
        d.input_params = reinterpret_cast<v3_param_changes**>(params);
        d.output_params = reinterpret_cast<v3_param_changes**>(&out_changes);
        return v3_cpp_obj(p.proc)->process(p.proc, &d);
    }
};

bool title_is(const v3_param_info& pi, const char* want) {
    std::size_t i = 0;
    for (; want[i] != '\0'; ++i) {
        if (i >= 127 || pi.title[i] != static_cast<int16_t>(want[i])) return false;
    }
    return pi.title[i] == 0;
}

// How a host hands over the key, for vst3_nokey.
enum class KeyBus { Inactive, Absent, ActiveSilent, ActivePlaying };

constexpr v3_param_id kNoParam = ~0u;

// kBlocks blocks of 128 at 48 kHz through a fresh instance, with the proof
// file loaded and g_state_params set when the bundle names them, and the
// external key (`external`, a ParamID) switched to `on` in the first block
// unless it is kNoParam. Returns the main outputs, end to end; empty on
// any failure.
std::vector<float> vst3_render_keyed(const char* path, v3_param_id external, double on, KeyBus how) {
    Vst3 p;
    std::vector<float> all;
    v3_bus_info key{};
    if (!p.open(path) || (proof_file_wanted() && !vst3_load_proof_file(p)) || !p.setup(48000.0, 128) ||
        !p.state_param_queues() ||
        v3_cpp_obj(p.comp)->get_bus_info(p.comp, V3_AUDIO, V3_INPUT, 1, &key) != V3_OK) {
        p.close();
        return all;
    }
    const bool active = how == KeyBus::ActiveSilent || how == KeyBus::ActivePlaying;
    if (active) v3_cpp_obj(p.comp)->activate_bus(p.comp, V3_AUDIO, V3_INPUT, 1, true);
    if (v3_cpp_obj(p.comp)->set_active(p.comp, true) != V3_OK ||
        v3_cpp_obj(p.proc)->set_processing(p.proc, true) != V3_OK) {
        p.close();
        return all;
    }
    Buses b(128, {p.channels, key.channel_count}, {p.channels});
    std::vector<Queue> first_values = p.queues;
    if (external != kNoParam) first_values.push_back({&kQueueVt, external, 0, on});
    Changes params{&kChangesVt, first_values.data(), static_cast<int32_t>(first_values.size())};
    if (proof_file_wanted()) {
        // proof_file.h: silence, on every bus, until the file is handed over.
        for (int k = 0; k < kProofWarmUp; ++k) {
            if (b.run(p, 128, nullptr, how == KeyBus::Absent ? 1 : 2) != V3_OK) {
                p.close();
                return all;
            }
        }
    }
    for (int k = 0; k < kBlocks; ++k) {
        for (std::size_t c = 0; c < b.data[0][0].size(); ++c) {
            for (int i = 0; i < 128; ++i)
                // In phase, at two levels: a stereo-linked processor that
                // joins its channels' side chains (the opto) cancels
                // anti-phase channels and would not act on them at all.
                b.data[0][0][c][static_cast<std::size_t>(i)] =
                    (c & 1 ? 0.2f : 0.25f) * std::sin(0.01f * static_cast<float>(128 * k + i));
        }
        // An inactive bus still gets buffers from most hosts; whatever is in
        // them must not be heard. A silent active bus is zeros.
        for (auto& c : b.data[0][1]) std::fill(c.begin(), c.end(), how == KeyBus::ActiveSilent ? 0.0f : 0.5f);
        const bool first = k == 0 && !first_values.empty();
        if (b.run(p, 128, first ? &params : nullptr, how == KeyBus::Absent ? 1 : 2) != V3_OK) {
            all.clear();
            break;
        }
        for (const auto& o : b.data[1][0]) all.insert(all.end(), o.begin(), o.end());
    }
    p.close();
    return all;
}

int vst3_nokey(const char* path) {
    v3_param_id external = kNoParam;
    double on = 1.0;
    {
        Vst3 p;
        CHECK(p.open(path));
        CHECK(v3_cpp_obj(p.comp)->get_bus_count(p.comp, V3_AUDIO, V3_INPUT) == 2);
        for (int32_t i = 0, n = v3_cpp_obj(p.ctrl)->get_parameter_count(p.ctrl); i < n; ++i) {
            v3_param_info pi{};
            if (v3_cpp_obj(p.ctrl)->get_parameter_info(p.ctrl, i, &pi) != V3_OK) continue;
            // The latency output comes first, as in state_param_queues().
            if (g_key_param >= 0 ? i == g_key_param + 1 : title_is(pi, "External key")) {
                external = pi.param_id;
                if (g_key_param >= 0) on = v3_cpp_obj(p.ctrl)->plain_parameter_to_normalised(p.ctrl, external, g_key_value);
            }
        }
        p.close();
    }
    CHECK(external != kNoParam || g_key_always);
    std::vector<float> silent_or_playing;
    const std::vector<float> off = vst3_render_keyed(path, kNoParam, on, KeyBus::Inactive);
    const std::vector<float> inactive = vst3_render_keyed(path, external, on, KeyBus::Inactive);
    const std::vector<float> absent = vst3_render_keyed(path, external, on, KeyBus::Absent);
    const std::vector<float> silent = vst3_render_keyed(path, external, on, KeyBus::ActiveSilent);
    if (g_key_always) {
        // No key and a silent one are the same to it; one that plays is not.
        CHECK(!off.empty() && silent == off);
        silent_or_playing = vst3_render_keyed(path, external, on, KeyBus::ActivePlaying);
    } else {
        silent_or_playing = silent;
    }
    CHECK(!off.empty());
    CHECK(inactive.size() == off.size());
    CHECK(absent.size() == off.size());
    CHECK(silent_or_playing.size() == off.size());
    float apart = 0.0f;
    std::size_t differ_inactive = 0, differ_absent = 0;
    for (std::size_t i = 0; i < off.size(); ++i) {
        differ_inactive += inactive[i] != off[i];
        differ_absent += absent[i] != off[i];
        apart = std::fmax(apart, std::fabs(silent_or_playing[i] - off[i]));
    }
    std::printf("against the external key off: inactive key bus %zu sample(s) differ, no key bus %zu; "
                "an active %s key: max |difference| %g\n",
                differ_inactive, differ_absent, g_key_always ? "playing" : "silent", static_cast<double>(apart));
    CHECK(differ_inactive == 0);
    CHECK(differ_absent == 0);
    CHECK(apart > 1e-3f);
    return 0;
}

// Points fds 1 and 2 at a fresh temporary file until restore(), which says
// how many bytes were written there.
struct Capture {
    std::FILE* file = nullptr;
    int saved[2] = {-1, -1};

    bool start() {
        std::fflush(stdout);
        std::fflush(stderr);
        file = std::tmpfile();
        if (file == nullptr) return false;
        for (int fd = 1; fd <= 2; ++fd) {
            saved[fd - 1] = dup(fd);
            if (saved[fd - 1] < 0 || dup2(fileno(file), fd) < 0) return false;
        }
        return true;
    }
    long restore() {
        std::fflush(stdout);
        std::fflush(stderr);
        for (int fd = 1; fd <= 2; ++fd) {
            if (saved[fd - 1] >= 0) {
                dup2(saved[fd - 1], fd);
                ::close(saved[fd - 1]);
                saved[fd - 1] = -1;
            }
        }
        if (file == nullptr) return -1;
        const long n = static_cast<long>(lseek(fileno(file), 0, SEEK_END));
        std::fclose(file);
        file = nullptr;
        return n;
    }
};

int vst3_wide(const char* path) {
    // The capture itself must see a write, or "nothing printed" proves
    // nothing.
    {
        Capture probe;
        CHECK(probe.start());
        std::fprintf(stderr, "x");
        CHECK(probe.restore() == 1);
    }
    Vst3 p;
    CHECK(p.open(path));
    CHECK(p.setup(48000.0, 128));
    const int32_t declared = p.channels;
    const int32_t buses = v3_cpp_obj(p.comp)->get_bus_count(p.comp, V3_AUDIO, V3_INPUT);
    std::vector<int32_t> ins = {declared};
    if (buses > 1) {
        v3_bus_info key{};
        CHECK(v3_cpp_obj(p.comp)->get_bus_info(p.comp, V3_AUDIO, V3_INPUT, 1, &key) == V3_OK);
        v3_cpp_obj(p.comp)->activate_bus(p.comp, V3_AUDIO, V3_INPUT, 1, true);
        ins.push_back(key.channel_count + 1);
    } else {
        ins[0] += 1;
    }
    CHECK(v3_cpp_obj(p.comp)->set_active(p.comp, true) == V3_OK);
    CHECK(v3_cpp_obj(p.proc)->set_processing(p.proc, true) == V3_OK);
    Buses b(128, ins, {declared + 1});
    for (auto& bus : b.data[0]) {
        for (auto& c : bus) {
            for (std::size_t i = 0; i < c.size(); ++i) c[i] = 0.25f * std::sin(0.01f * static_cast<float>(i));
        }
    }
    Capture cap;
    CHECK(cap.start());
    bool ok = true;
    for (int k = 0; k < 4; ++k) ok = ok && b.run(p, 128, nullptr, static_cast<int32_t>(ins.size())) == V3_OK;
    const long printed = cap.restore();
    p.close();
    std::printf("input buses of %d%s channel(s) and an output of %d, the bundle declaring %d: "
                "%ld byte(s) printed\n",
                ins[0], ins.size() > 1 ? (" and " + std::to_string(ins[1])).c_str() : "", declared + 1,
                declared, printed);
    CHECK(ok);
    CHECK(printed == 0);
    for (const auto& c : b.data[1][0]) {
        for (float v : c) CHECK(std::isfinite(v));
    }
    return 0;
}

// How vst3_setup's instance reaches its second configuration.
enum class Change {
    None,
    // setupProcessing() on an active, processing component. The VST3 spec
    // asks for an inactive one; DPF deactivates and re-activates around it
    // (DistrhoPluginVST3.cpp, setupProcessing), and hosts do call it so.
    SetupActive,
    // What the spec asks: processing off, inactive, setup, active again.
    SetupInactive,
    // setActive(false) and setActive(true) with nothing changed.
    Reactivate,
};

struct Vst3Render {
    std::vector<float> out;  // every main output, block by block
    uint32_t latency = 0;
    long allocations = 0;  // operator new inside process() after the change
};

// A fresh instance set up at (rate0, max0), active and processing: `burst`
// loud blocks of max0, the change `how` to (rate1, max1), then kAfterChange
// quiet blocks of max1. `out` is empty on any failure.
Vst3Render vst3_render_changed(const char* path, double rate0, int32_t max0, int burst, Change how,
                               double rate1, int32_t max1) {
    Vst3Render r;
    Vst3 p;
    const auto active = [&](bool on) {
        if (!on && v3_cpp_obj(p.proc)->set_processing(p.proc, false) != V3_OK) return false;
        if (v3_cpp_obj(p.comp)->set_active(p.comp, on) != V3_OK) return false;
        return !on || v3_cpp_obj(p.proc)->set_processing(p.proc, true) == V3_OK;
    };
    if (!p.open(path) || (proof_file_wanted() && !vst3_load_proof_file(p)) || !p.setup(rate0, max0) ||
        !p.state_param_queues() || !active(true)) {
        p.close();
        return r;
    }
    Block b(max0 > max1 ? max0 : max1, p);
    bool ok = true;
    if (proof_file_wanted()) {
        // proof_file.h: silence until the file is handed over; the reference
        // render (no burst, no change) is reset as the others are.
        drive(b, 0.0f);
        for (int k = 0; k < kProofWarmUp; ++k) ok = ok && b.run(p, max0, nullptr) == V3_OK;
        if (burst == 0 && how == Change::None) ok = ok && active(false) && active(true);
    }
    if (!p.queues.empty()) {
        // g_state_params, handed over in the first block of silence, then
        // silence enough (20 ms smoothing) that every instance, fresh or
        // after a burst, has them settled before the signal starts; silence
        // leaves the processor's state at zero.
        Changes state{&kChangesVt, p.queues.data(), static_cast<int32_t>(p.queues.size())};
        drive(b, 0.0f);
        for (int k = 0; k < 16; ++k) ok = ok && b.run(p, max0, k == 0 ? &state : nullptr) == V3_OK;
    }
    if (g_reset_reference && burst == 0 && how == Change::None) ok = ok && active(false) && active(true);
    drive(b, kLoud);
    for (int k = 0; k < burst; ++k) ok = ok && b.run(p, max0, nullptr) == V3_OK;
    switch (how) {
    case Change::None: break;
    case Change::SetupActive: ok = ok && p.setup(rate1, max1); break;
    case Change::SetupInactive: ok = ok && active(false) && p.setup(rate1, max1) && active(true); break;
    case Change::Reactivate: ok = ok && active(false) && active(true); break;
    }
    drive(b, kQuiet);
    r.out.reserve(static_cast<std::size_t>(kAfterChange) * b.out.size() * static_cast<std::size_t>(max1));
    g_allocations.store(0);
    g_counting.store(true);
    for (int k = 0; ok && k < kAfterChange; ++k) {
        ok = b.run(p, max1, nullptr) == V3_OK;
        for (const auto& o : b.out) r.out.insert(r.out.end(), o.begin(), o.begin() + max1);
    }
    g_counting.store(false);
    r.allocations = g_allocations.load();
    r.latency = v3_cpp_obj(p.proc)->get_latency_samples(p.proc);
    p.close();
    if (!ok) r.out.clear();
    return r;
}

// --scenario setup (VST3): the counterpart of --scenario options. A host
// moves the rate and the block size with setupProcessing() between two
// process() calls. DPF re-prepares inside it, on the host's main thread
// (sampleRateChanged and bufferSizeChanged in plugin.cpp), so process()
// after it allocates nothing, and the instance sounds exactly like one set
// up with the new values from the start, the burst before the change
// forgotten. The same with the values unchanged, which reaches
// Bridge::activate's no-prepare path, where reset() alone clears the burst.
int vst3_setup(const char* path) {
    struct Case {
        const char* what;
        Change how;
        double rate;
        int32_t max;
    };
    const Case moved[] = {
        {"setupProcessing(44100, 128) while active", Change::SetupActive, 44100.0, 128},
        {"setupProcessing(44100, 128) while inactive", Change::SetupInactive, 44100.0, 128},
        {"setupProcessing(48000, 256) again while active", Change::SetupActive, 48000.0, 256},
        {"setActive(false), setActive(true)", Change::Reactivate, 48000.0, 256},
    };
    // One fresh render per configuration: creating an instance is most of
    // this test's time (about 0.25 s for the tube).
    const Vst3Render fresh44 = vst3_render_changed(path, 44100.0, 128, 0, Change::None, 44100.0, 128);
    const Vst3Render fresh = vst3_render_changed(path, 48000.0, 256, 0, Change::None, 48000.0, 256);
    for (const Case& c : moved) {
        const Vst3Render& want = c.rate == 48000.0 ? fresh : fresh44;
        const Vst3Render got = vst3_render_changed(path, 48000.0, 256, kBurst, c.how, c.rate, c.max);
        CHECK(!want.out.empty());
        if (got.allocations != 0)
            std::fprintf(stderr, "%s: %ld allocations inside process() after it\n", c.what, got.allocations);
        CHECK(got.allocations == 0);
        CHECK(same_render(got.out, want.out, c.what));
        CHECK(got.latency == want.latency);
        std::printf("%s: the sound and latency (%u) of a fresh instance\n", c.what, got.latency);
    }
    const Vst3Render kept = vst3_render_changed(path, 48000.0, 256, kBurst, Change::None, 48000.0, 256);
    CHECK(carries_state(kept.out, fresh.out, "the burst, not reset"));
    return 0;
}

}  // namespace bundle_driver
