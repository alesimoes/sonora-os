// SPDX-License-Identifier: GPL-3.0-or-later
//
// LV2 scenario state for a file slot proven through the audio: the Tonal
// Trim target, a JSON shape (bundle_driver.cpp).
#include "driver_lv2_state.h"

namespace bundle_driver {

// --- --scenario state with a JSON file slot (the Tonal Trim target) ---------

bool write_text(const std::string& path, const std::string& text) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (f == nullptr) return false;
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    return std::fclose(f) == 0 && ok;
}

// Ten points, an octave apart from 31.25 Hz, as a tilt about 1 kHz, in the
// slot's format.
std::string tilt_json(double db_per_octave) {
    std::string hz = "[", db = "[";
    for (int i = 0; i < 10; ++i) {
        const double f = 31.25 * std::pow(2.0, i);
        const char* sep = i == 0 ? "" : ", ";
        char a[48], b[48];
        std::snprintf(a, sizeof a, "%s%.4f", sep, f);
        std::snprintf(b, sizeof b, "%s%.4f", sep, db_per_octave * std::log2(f / 1000.0));
        hz += a;
        db += b;
    }
    return "{\"bands_hz\": " + hz + "], \"db\": " + db + "]}";
}

// The first channel of `blocks` blocks of the same white noise whatever the
// instance, so two instances in the same state render the same values. With
// `count`, any allocation in run() fails the scenario.
bool render_noise(Lv2Instance& in, int blocks, bool count, std::vector<float>& out) {
    out.clear();
    // Sized before the count starts: the driver's own growth is not the plugin's.
    out.reserve(static_cast<std::size_t>(blocks) * static_cast<std::size_t>(in.max_block));
    std::uint32_t seed = 12345u;
    if (count) {
        g_allocations.store(0);
        g_counting.store(true);
    }
    for (int k = 0; k < blocks; ++k) {
        for (auto& ch : in.b.in) {
            for (float& v : ch) {
                seed = seed * 1664525u + 1013904223u;
                v = 0.25f * (static_cast<float>(seed >> 8) * (1.0f / 8388608.0f) - 1.0f);
            }
        }
        in.desc->run(in.h, static_cast<uint32_t>(in.max_block));
        out.insert(out.end(), in.b.out[0].begin(), in.b.out[0].end());
    }
    if (count) g_counting.store(false);
    if (count && g_allocations.load() != 0) {
        std::fprintf(stderr, "%ld allocations inside run() after a file was loaded\n", g_allocations.load());
        return false;
    }
    return in.b.finite();
}

// The first run() of an instance may prepare it (the lazy scenario): the
// allocation check starts after that, so it sees what a loaded file costs.
void warm_up(Lv2Instance& in) {
    for (auto& ch : in.b.in) std::fill(ch.begin(), ch.end(), 0.0f);
    for (int k = 0; k < 2; ++k) in.desc->run(in.h, static_cast<uint32_t>(in.max_block));
}

double largest_difference(const std::vector<float>& a, const std::vector<float>& b) {
    double w = 0.0;
    for (std::size_t i = 0; i < a.size() && i < b.size(); ++i)
        w = std::fmax(w, std::fabs(static_cast<double>(a[i]) - b[i]));
    return w;
}

// The same things as the cabinet's scenario, heard instead of read: the
// state's file is loaded off the audio thread and changes the sound, a
// patch:Set reaches it through the Worker, a file that is gone or not a shape
// keeps the previous one, and a second instance from the saved state sounds
// the same. The bundle is started with "depth 100, tonal 100, target File"
// (STATE_PARAMS), so a shape is audible.
int lv2_state_json(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs, const char* uri) {
    char tmpl[] = "/tmp/sonora_state_XXXXXX";
    CHECK(mkdtemp(tmpl) != nullptr);
    StateHost host;
    host.dir = tmpl;
    CHECK(write_text(host.dir + "/a.json", tilt_json(1.0)));
    CHECK(write_text(host.dir + "/b.json", tilt_json(-1.0)));
    CHECK(write_text(host.dir + "/bad.json", "this is not a shape"));

    constexpr int32_t kMax = 256;
    constexpr int kRun = 750;  // 4 s: the slow corrector's memory is 3 s
    Lv2Instance a(path, bundle, inputs, outputs, 48000.0, kMax, kMax, &host);
    CHECK(a.h != nullptr && a.desc->extension_data != nullptr);
    const auto* state_if = static_cast<const LV2_State_Interface*>(a.desc->extension_data(LV2_STATE__interface));
    const auto* worker_if = static_cast<const LV2_Worker_Interface*>(a.desc->extension_data(LV2_WORKER__interface));
    CHECK(state_if != nullptr && state_if->save != nullptr && state_if->restore != nullptr);
    CHECK(worker_if != nullptr && worker_if->work != nullptr);
    const LV2_Feature* const state_features[] = {&host.f_map, &host.f_free, nullptr};
    const LV2_URID key = UridMap::map(&a.urids, (std::string(uri) + "#" + g_slot_id).c_str());
    const LV2_URID atom_path = UridMap::map(&a.urids, LV2_ATOM__Path);

    std::vector<float> none, with_a, with_b, again;
    {
        Lv2Instance n(path, bundle, inputs, outputs, 48000.0, kMax, kMax, &host);
        CHECK(n.h != nullptr);
        CHECK(render_noise(n, kRun, false, none));
    }

    // restore(): the host hands back the abstract path of a.json.
    warm_up(a);
    StateStore saved;
    saved.entries[key] = {"files/a.json", atom_path};
    CHECK(state_if->restore(a.h, StateStore::retrieve, &saved, 0, state_features) == LV2_STATE_SUCCESS);
    CHECK(render_noise(a, kRun, true, with_a));
    CHECK(largest_difference(with_a, none) > 1e-3);  // the shape is audible

    StateStore out;
    CHECK(state_if->save(a.h, StateStore::store, &out, 0, state_features) == LV2_STATE_SUCCESS);
    CHECK(out.entries.count(key) == 1);
    CHECK(out.entries[key].type == atom_path);
    CHECK(std::string(out.entries[key].value.c_str()) == "files/a.json");

    // patch:Set is only queued by run(); the file is read in work().
    const auto respond = [](LV2_Worker_Respond_Handle, uint32_t, const void*) { return LV2_WORKER_SUCCESS; };
    const auto patched = [&](Lv2Instance& in) {
        warm_up(in);
        forge_patch_set(in, key, host.dir + "/b.json");
        in.desc->run(in.h, static_cast<uint32_t>(kMax));
        empty_events(in);
        return !host.queued.empty() &&
               worker_if->work(in.h, respond, nullptr, static_cast<uint32_t>(host.queued.back().size()),
                               host.queued.back().data()) == LV2_WORKER_SUCCESS;
    };
    Lv2Instance b(path, bundle, inputs, outputs, 48000.0, kMax, kMax, &host);
    CHECK(b.h != nullptr);
    CHECK(patched(b));
    StateStore out_b;
    CHECK(state_if->save(b.h, StateStore::store, &out_b, 0, state_features) == LV2_STATE_SUCCESS);
    CHECK(std::string(out_b.entries[key].value.c_str()) == "files/b.json");
    CHECK(render_noise(b, kRun, true, with_b));
    CHECK(largest_difference(with_b, with_a) > 1e-3);  // a different shape sounds different

    // A file that is gone, and one that is not a shape: the previous one
    // stays in the sound. (The bundle layer keeps the host's string as it was
    // given, so what is proven is the audio, against an instance that was
    // never offered them.)
    Lv2Instance ref(path, bundle, inputs, outputs, 48000.0, kMax, kMax, &host);
    CHECK(ref.h != nullptr);
    CHECK(patched(ref));
    std::vector<float> ref_first, ref_second;
    CHECK(render_noise(ref, kRun, false, ref_first));
    CHECK(same_render(ref_first, with_b, "reference instance"));
    for (const char* name : {"files/missing.json", "files/bad.json"}) {
        StateStore bad;
        bad.entries[key] = {name, atom_path};
        CHECK(state_if->restore(b.h, StateStore::retrieve, &bad, 0, state_features) == LV2_STATE_SUCCESS);
    }
    CHECK(render_noise(b, kRun, true, again));
    CHECK(render_noise(ref, kRun, false, ref_second));
    CHECK(same_render(again, ref_second, "after a missing and a bad file"));

    // A second instance restored from the saved state sounds like b did.
    Lv2Instance c(path, bundle, inputs, outputs, 48000.0, kMax, kMax, &host);
    CHECK(c.h != nullptr);
    warm_up(c);
    CHECK(state_if->restore(c.h, StateStore::retrieve, &out_b, 0, state_features) == LV2_STATE_SUCCESS);
    std::vector<float> from_state;
    CHECK(render_noise(c, kRun, true, from_state));
    CHECK(same_render(from_state, with_b, "second instance from saved state"));

    for (const char* f : {"/a.json", "/b.json", "/bad.json"}) std::remove((host.dir + f).c_str());
    rmdir(host.dir.c_str());
    return 0;
}

}  // namespace bundle_driver
