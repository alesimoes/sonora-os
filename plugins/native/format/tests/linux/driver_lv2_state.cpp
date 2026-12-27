// SPDX-License-Identifier: GPL-3.0-or-later
//
// LV2 scenario state for a WAV file slot, the cabinet's response
// (bundle_driver.cpp).
#include "driver_lv2_state.h"

namespace bundle_driver {

// A mono PCM16 WAV with one nonzero sample: an impulse response whose
// response (index, gain) the test can read back.
bool write_ir(const std::string& path, uint32_t rate, int index, int16_t value, int frames) {
    std::vector<std::uint8_t> w;
    auto p32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) w.push_back(static_cast<std::uint8_t>(v >> (8 * i))); };
    auto p16 = [&](uint16_t v) { w.push_back(static_cast<std::uint8_t>(v)); w.push_back(static_cast<std::uint8_t>(v >> 8)); };
    auto tag = [&](const char* t) { w.insert(w.end(), t, t + 4); };
    tag("RIFF"); p32(36 + static_cast<uint32_t>(frames) * 2); tag("WAVE");
    tag("fmt "); p32(16); p16(1); p16(1); p32(rate); p32(rate * 2); p16(2); p16(16);
    tag("data"); p32(static_cast<uint32_t>(frames) * 2);
    for (int i = 0; i < frames; ++i) p16(static_cast<uint16_t>(i == index ? value : 0));
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (f == nullptr) return false;
    const bool ok = std::fwrite(w.data(), 1, w.size(), f) == w.size();
    return std::fclose(f) == 0 && ok;
}

constexpr int kIrLen = 48;

// The first kIrLen samples of channel 0 for a unit impulse, after enough
// silent blocks for a response loaded before them to have been taken over
// (the audio thread takes it at a block boundary, then dips for 2 x 4 ms +
// one partition). With `count` the allocations in run() are checked.
bool measure_ir(Lv2Instance& in, std::vector<float>& ir, bool count) {
    for (auto& ch : in.b.in) std::fill(ch.begin(), ch.end(), 0.0f);
    const uint32_t frames = static_cast<uint32_t>(in.max_block);
    if (count) {
        g_allocations.store(0);
        g_counting.store(true);
    }
    for (int k = 0; k < 8; ++k) in.desc->run(in.h, frames);
    for (auto& ch : in.b.in) ch[0] = 1.0f;
    in.desc->run(in.h, frames);
    if (count) g_counting.store(false);
    for (auto& ch : in.b.in) ch[0] = 0.0f;
    if (count && g_allocations.load() != 0) {
        std::fprintf(stderr, "%ld allocations inside run() after a file was loaded\n", g_allocations.load());
        return false;
    }
    ir.assign(in.b.out[0].begin(), in.b.out[0].begin() + kIrLen);
    return in.b.finite();
}

// What the bundle renders with no file in its slot: the cabinet's built-in
// response (plugins/native/cab, cab_builtin.cpp), a loudspeaker's, so the
// impulse comes out spread over the samples after the first and not as
// itself. (At 48 kHz its first samples are about 0, 0.04, 0.18, 0.31, 0.35.)
bool is_builtin_response(const std::vector<float>& ir, const char* what) {
    float after_first = 0.0f;
    for (int i = 1; i < kIrLen; ++i) after_first += std::fabs(ir[static_cast<std::size_t>(i)]);
    if (after_first > 0.5f && std::fabs(ir[0]) < 0.5f) return true;
    std::fprintf(stderr, "%s: sample 0 is %.6f and the %d after it sum to %.6f: not the built-in response\n", what,
                 static_cast<double>(ir[0]), kIrLen - 1, static_cast<double>(after_first));
    return false;
}

bool is_response(const std::vector<float>& ir, int index, float gain, const char* what) {
    for (int i = 0; i < kIrLen; ++i) {
        const float want = i == index ? gain : 0.0f;
        if (std::fabs(ir[static_cast<std::size_t>(i)] - want) > 1e-3f) {
            std::fprintf(stderr, "%s: sample %d is %.6f, want %.6f\n", what, i,
                         static_cast<double>(ir[static_cast<std::size_t>(i)]), static_cast<double>(want));
            return false;
        }
    }
    return true;
}


// The bundle's response is the file its state names: restore() puts it in
// (through state:mapPath, off the audio thread), save() writes the path back
// abstracted, a patch:Set reaches setState() through the Worker and never
// loads a file inside run(), and a file that cannot be read leaves the
// previous response. Mapped path and file are the host's (StateHost).
int lv2_state(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs, const char* uri) {
    CHECK(uri != nullptr && g_state_ports);
    if (g_slot_json) return lv2_state_json(path, bundle, inputs, outputs, uri);
    if (g_slot_plain) return lv2_state_files(path, bundle, inputs, outputs, uri);
    if (g_slot_nam) return lv2_state_nam(path, bundle, inputs, outputs, uri);
    char tmpl[] = "/tmp/sonora_state_XXXXXX";
    CHECK(mkdtemp(tmpl) != nullptr);
    StateHost host;
    host.dir = tmpl;
    CHECK(write_ir(host.dir + "/a.wav", 48000, 10, 16384, 40));    // 0.5 at 10
    CHECK(write_ir(host.dir + "/b.wav", 48000, 20, 8192, 40));     // 0.25 at 20

    constexpr int32_t kMax = 256;
    Lv2Instance a(path, bundle, inputs, outputs, 48000.0, kMax, kMax, &host);
    CHECK(a.h != nullptr && a.desc->extension_data != nullptr);
    const auto* state_if = static_cast<const LV2_State_Interface*>(a.desc->extension_data(LV2_STATE__interface));
    const auto* worker_if = static_cast<const LV2_Worker_Interface*>(a.desc->extension_data(LV2_WORKER__interface));
    CHECK(state_if != nullptr && state_if->save != nullptr && state_if->restore != nullptr);
    CHECK(worker_if != nullptr && worker_if->work != nullptr);
    const LV2_Feature* const state_features[] = {&host.f_map, &host.f_free, nullptr};
    const LV2_URID key = UridMap::map(&a.urids, (std::string(uri) + "#" + g_slot_id).c_str());
    const LV2_URID atom_path = UridMap::map(&a.urids, LV2_ATOM__Path);
    drive(a.b, 0.0f);

    std::vector<float> ir;
    // Nothing loaded: the built-in response, never the input itself.
    CHECK(measure_ir(a, ir, false));
    CHECK(is_builtin_response(ir, "no file"));

    // restore(): the host hands back the abstract path of a.wav.
    StateStore saved;
    saved.entries[key] = {"files/a.wav", atom_path};
    CHECK(state_if->restore(a.h, StateStore::retrieve, &saved, 0, state_features) == LV2_STATE_SUCCESS);
    CHECK(measure_ir(a, ir, true));
    CHECK(is_response(ir, 10, 0.5f, "restored a.wav"));

    // save(): the same abstract path, typed atom:Path, not the absolute one.
    StateStore out;
    CHECK(state_if->save(a.h, StateStore::store, &out, 0, state_features) == LV2_STATE_SUCCESS);
    CHECK(out.entries.count(key) == 1);
    CHECK(out.entries[key].type == atom_path);
    CHECK(std::string(out.entries[key].value.c_str()) == "files/a.wav");

    // A host that writes the property: patch:Set in the event input is only
    // queued to the Worker by run(), and the file is read in work().
    forge_patch_set(a, key, host.dir + "/b.wav");
    a.desc->run(a.h, static_cast<uint32_t>(kMax));
    empty_events(a);
    CHECK(host.queued.size() == 1);
    CHECK(measure_ir(a, ir, false));
    CHECK(is_response(ir, 10, 0.5f, "before the worker ran"));
    const auto respond = [](LV2_Worker_Respond_Handle, uint32_t, const void*) { return LV2_WORKER_SUCCESS; };
    CHECK(worker_if->work(a.h, respond, nullptr, static_cast<uint32_t>(host.queued[0].size()),
                          host.queued[0].data()) == LV2_WORKER_SUCCESS);
    CHECK(measure_ir(a, ir, true));
    CHECK(is_response(ir, 20, 0.25f, "patch:Set b.wav"));

    // The save after a patch:Set names the new file, abstracted.
    StateStore out2;
    CHECK(state_if->save(a.h, StateStore::store, &out2, 0, state_features) == LV2_STATE_SUCCESS);
    CHECK(std::string(out2.entries[key].value.c_str()) == "files/b.wav");

    // A file that is gone: the previous response stays.
    StateStore gone;
    gone.entries[key] = {"files/missing.wav", atom_path};
    CHECK(state_if->restore(a.h, StateStore::retrieve, &gone, 0, state_features) == LV2_STATE_SUCCESS);
    CHECK(measure_ir(a, ir, true));
    CHECK(is_response(ir, 20, 0.25f, "missing file"));

    // A second instance restored from the saved state sounds the same.
    Lv2Instance c(path, bundle, inputs, outputs, 48000.0, kMax, kMax, &host);
    CHECK(c.h != nullptr);
    drive(c.b, 0.0f);
    CHECK(state_if->restore(c.h, StateStore::retrieve, &out2, 0, state_features) == LV2_STATE_SUCCESS);
    std::vector<float> ir_c;
    CHECK(measure_ir(c, ir_c, true));
    CHECK(same_render(ir_c, ir, "second instance from saved state"));

    for (const char* f : {"/a.wav", "/b.wav"}) std::remove((host.dir + f).c_str());
    rmdir(host.dir.c_str());
    return 0;
}

}  // namespace bundle_driver
