// SPDX-License-Identifier: GPL-3.0-or-later
//
// LV2 scenario state for a file slot proven through the audio
// (bundle_driver.cpp): the Tonal Trim target, a JSON shape, and the Tone
// Match model, a .nam network named by its sha256.
#include "driver_lv2_state.h"

namespace bundle_driver {

// --- --scenario state with a file slot that is heard ------------------------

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
// the same. `f` names the two good files (already in the host's folder), one
// that is there and is not the slot's kind, and one that is not there.
struct Heard {
    std::string dir;  // made by the caller, removed here
    std::string a, b, bad, missing;
    int run_blocks;
};

int state_heard(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs, const char* uri,
                const Heard& f) {
    StateHost host;
    host.dir = f.dir;

    constexpr int32_t kMax = 256;
    const int kRun = f.run_blocks;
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
    saved.entries[key] = {"files/" + f.a, atom_path};
    CHECK(state_if->restore(a.h, StateStore::retrieve, &saved, 0, state_features) == LV2_STATE_SUCCESS);
    CHECK(render_noise(a, kRun, true, with_a));
    CHECK(largest_difference(with_a, none) > 1e-3);  // the shape is audible

    StateStore out;
    CHECK(state_if->save(a.h, StateStore::store, &out, 0, state_features) == LV2_STATE_SUCCESS);
    CHECK(out.entries.count(key) == 1);
    CHECK(out.entries[key].type == atom_path);
    CHECK(std::string(out.entries[key].value.c_str()) == "files/" + f.a);

    // patch:Set is only queued by run(); the file is read in work().
    const auto respond = [](LV2_Worker_Respond_Handle, uint32_t, const void*) { return LV2_WORKER_SUCCESS; };
    const auto patched = [&](Lv2Instance& in) {
        warm_up(in);
        forge_patch_set(in, key, host.dir + "/" + f.b);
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
    CHECK(std::string(out_b.entries[key].value.c_str()) == "files/" + f.b);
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
    for (const std::string& name : {"files/" + f.missing, "files/" + f.bad}) {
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

    for (const std::string& name : {f.a, f.b, f.bad}) std::remove((host.dir + "/" + name).c_str());
    rmdir(host.dir.c_str());
    return 0;
}

bool read_text(const std::string& path, std::string& out) {
    std::FILE* fp = std::fopen(path.c_str(), "rb");
    if (fp == nullptr) return false;
    char buf[4096];
    out.clear();
    for (std::size_t n; (n = std::fread(buf, 1, sizeof buf, fp)) > 0;) out.append(buf, n);
    return std::fclose(fp) == 0;
}

std::string base_name(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

// --data 1: what the processor learned travels in its state too, under DPF's
// private key: a state holding it gives it back at the next save, so a
// session reopened and saved again has not forgotten it (state_data.h).
int lv2_state_data(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs) {
    constexpr int32_t kBlock = 256;  // nothing is rendered here
    StateHost host;
    Lv2Instance a(path, bundle, inputs, outputs, 48000.0, kBlock, kBlock, &host);
    CHECK(a.h != nullptr);
    const auto* state_if = static_cast<const LV2_State_Interface*>(a.desc->extension_data(LV2_STATE__interface));
    CHECK(state_if != nullptr);
    const LV2_URID key = UridMap::map(&a.urids, "urn:distrho:data");
    const LV2_URID atom_string = UridMap::map(&a.urids, LV2_ATOM__String);
    const LV2_Feature* const features[] = {&host.f_map, &host.f_free, &host.f_work, nullptr};
    // Tonal Trim's text: 8 points, 100 frames (learned_text.h).
    const std::string learned = "match-learned 3 8 100 1000 -2000 0 0 0 0 0 500 0 0 0 0";
    StateStore in, out;
    in.entries[key] = {learned + '\0', atom_string};
    CHECK(state_if->restore(a.h, StateStore::retrieve, &in, 0, features) == LV2_STATE_SUCCESS);
    CHECK(state_if->save(a.h, StateStore::store, &out, 0, features) == LV2_STATE_SUCCESS);
    CHECK(out.entries.count(key) == 1);
    CHECK(std::string(out.entries[key].value.c_str()) == learned);
    return 0;
}

// The Tonal Trim target. The bundle is started with "depth 100, tonal 100,
// target File" (STATE_PARAMS), so a shape is audible.
int lv2_state_json(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs, const char* uri) {
    char tmpl[] = "/tmp/sonora_state_XXXXXX";
    CHECK(mkdtemp(tmpl) != nullptr);
    const std::string dir = tmpl;
    CHECK(write_text(dir + "/a.json", tilt_json(1.0)));
    CHECK(write_text(dir + "/b.json", tilt_json(-1.0)));
    CHECK(write_text(dir + "/bad.json", "this is not a shape"));
    // 4 s: the slow corrector's memory is 3 s.
    if (g_data && lv2_state_data(path, bundle, inputs, outputs) != 0) return 1;
    return state_heard(path, bundle, inputs, outputs, uri, {dir, "a.json", "b.json", "bad.json", "missing.json", 750});
}

// Two files the plug-in itself ships as test data (--slot-kind files): the
// sound must follow the file, and stay when the next one is no such file.
int lv2_state_files(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs, const char* uri) {
    CHECK(g_slot_files.size() == 2);
    char tmpl[] = "/tmp/sonora_state_XXXXXX";
    CHECK(mkdtemp(tmpl) != nullptr);
    const std::string dir = tmpl;
    std::string names[2];
    for (std::size_t i = 0; i < 2; ++i) {
        std::string bytes;
        names[i] = base_name(g_slot_files[i]);
        CHECK(read_text(g_slot_files[i], bytes) && !bytes.empty());
        CHECK(write_text(dir + "/" + names[i], bytes));
    }
    CHECK(names[0] != names[1]);
    CHECK(write_text(dir + "/bad.json", "this is not a profile"));
    // 4 s: the leveller's memory is 3 s.
    return state_heard(path, bundle, inputs, outputs, uri, {dir, names[0], names[1], "bad.json", "missing.json", 750});
}

// The Tone Match model (--slot-kind nam --slot-file A --slot-file B): two
// networks the build names by their sha256, as a session asset is, copied
// into the host's folder. The slot checks the bytes against the name, so the
// file that "is not the slot's kind" is one whose name is not its hash.
int lv2_state_nam(const char* path, const char* bundle, uint32_t inputs, uint32_t outputs, const char* uri) {
    CHECK(g_slot_files.size() == 2);
    char tmpl[] = "/tmp/sonora_state_XXXXXX";
    CHECK(mkdtemp(tmpl) != nullptr);
    const std::string dir = tmpl;
    std::string names[2];
    for (int i = 0; i < 2; ++i) {
        std::string bytes;
        names[i] = base_name(g_slot_files[static_cast<std::size_t>(i)]);
        CHECK(read_text(g_slot_files[static_cast<std::size_t>(i)], bytes) && !bytes.empty());
        CHECK(write_text(dir + "/" + names[i], bytes));
    }
    CHECK(names[0] != names[1]);
    const std::string bad = std::string(64, '0') + ".nam";
    CHECK(write_text(dir + "/" + bad, "this is not a network"));
    // 1 s: a network's memory is its receptive field, a few milliseconds.
    return state_heard(path, bundle, inputs, outputs, uri,
                       {dir, names[0], names[1], bad, std::string(64, 'f') + ".nam", 188});
}

}  // namespace bundle_driver
